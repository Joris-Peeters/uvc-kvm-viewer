#include "app.h"

#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "build_config.h"
#include "input.h"
#include "keymap.h"
#include "paste.h"
#include "util.h"
#include "views.h"

#define TOOLBAR_REVEAL_PX 3          // the pointer this close to the top edge shows the toolbar
#define TOOLBAR_ANIM (120 * MS_NS)
#define INFO_REFRESH (500 * MS_NS)   // live values in the info overlay
#define PASTE_POLL (20 * MS_NS)      // backup for the CH9329's queue-drained wakeup
#define DEFAULT_W 1280
#define DEFAULT_H 720

struct app {
    SDL_Window *window;
    SDL_Renderer *renderer;
    ui *u;
    config cfg;
    app_state st;
    devscan_result devs;
    devscan_watch *watch;
    bool running, dirty;

    Uint32 ev_frame, ev_link, ev_hotplug;
    atomic_bool frame_pending, link_pending, hotplug_pending;

    // Connect panel: the chosen port, opened to find the chip.
    ch9329 *probe;
    char probe_path[CONFIG_PATH_LEN];

    // Session.
    char video[CONFIG_PATH_LEN], serial[CONFIG_PATH_LEN];
    format_choice fmt;
    capture *cap;
    capture_state cap_state; // as last seen, to notice changes
    ch9329 *link;
    ch9329_link link_state;
    bool link_was_ok;
    int usb_switch;
    audio *aud;
    SDL_Texture *tex;
    frame_format tex_format;
    frame_colorspace tex_colorspace;
    int tex_w, tex_h;
    input_state in;
    ch9329_button ui_buttons; // mouse buttons pressed on the UI: their release goes there too
    float mouse_x, mouse_y;   // render coordinates; negative while the pointer is outside
    bool cursor_hidden;
    bool toolbar_toggled;     // Host+T flipped the configured toolbar state
    bool toolbar_revealed;    // auto mode: the pointer is at the top edge or on the toolbar
    float toolbar_from, toolbar_to;
    int64_t toolbar_anim_start;
    paste *paste;
    char *pending_paste;
    int64_t paste_next_poll;
    int64_t info_next;
    notify_queue notes;
    window_state ws;
};

// --- Helpers -----------------------------------------------------------------------------

static bool exists(const char *path) {
    return access(path, F_OK) == 0;
}

[[gnu::format(printf, 4, 5)]] static void say(app *a, note_level level, note_key key, const char *fmt, ...);

static void say(app *a, note_level level, note_key key, const char *fmt, ...) {
    if (level == NOTE_INFO && !a->cfg.settings.notifications)
        return;
    char text[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    notify_push(&a->notes, level, key, now_ns(), level == NOTE_ERROR ? NOTIFY_ERROR_TTL : NOTIFY_TTL, "%s", text);
    a->dirty = true;
}

static void push_once(atomic_bool *flag, Uint32 type) {
    if (!atomic_exchange(flag, true)) {
        SDL_Event e = {.type = type};
        SDL_PushEvent(&e);
    }
}

// Called from device threads: wake the main loop.
static void on_frame_notify(void *ctx) {
    app *a = ctx;
    push_once(&a->frame_pending, a->ev_frame);
}

static void on_link_notify(void *ctx) {
    app *a = ctx;
    push_once(&a->link_pending, a->ev_link);
}

static void on_hotplug_notify(void *ctx) {
    app *a = ctx;
    push_once(&a->hotplug_pending, a->ev_hotplug);
}

static SDL_Scancode host_scancode(int key) {
    switch (key) {
    case HOST_KEY_RALT: return SDL_SCANCODE_RALT;
    case HOST_KEY_RGUI: return SDL_SCANCODE_RGUI;
    case HOST_KEY_MENU: return SDL_SCANCODE_APPLICATION;
    default: return SDL_SCANCODE_RCTRL;
    }
}

static const char *host_name(int key) {
    switch (key) {
    case HOST_KEY_RALT: return "RAlt";
    case HOST_KEY_RGUI: return "RSuper";
    case HOST_KEY_MENU: return "Menu";
    default: return "RCtrl";
    }
}

// "UltraSemi USB3 Video 20210623" from /dev/v4l/by-id/usb-UltraSemi_USB3_Video_20210623-video-index0.
static void path_label(const char *path, char *out, size_t n) {
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (!strncmp(base, "usb-", 4) || !strncmp(base, "pci-", 4))
        base += 4;
    copy_str(out, n, base);
    char *cut = strstr(out, "-video-index");
    if (!cut)
        cut = strstr(out, "-if0");
    if (cut)
        *cut = '\0';
    for (char *p = out; *p; p++)
        if (*p == '_')
            *p = ' ';
}

static void device_label(const app *a, const char *video, const char *serial, char *out, size_t n) {
    char v[128], s[128];
    int ci = devscan_find_card(&a->devs, video), pi = devscan_find_port(&a->devs, serial);
    if (ci >= 0)
        copy_str(v, sizeof v, a->devs.cards[ci].name);
    else
        path_label(video, v, sizeof v);
    if (pi >= 0)
        copy_str(s, sizeof s, a->devs.ports[pi].name);
    else
        path_label(serial, s, sizeof s);
    if (!strcmp(v, s))
        copy_str(out, n, v);
    else
        snprintf(out, n, "%s + %s", v, s);
}

static void save_config(app *a) {
    if (!config_save(&a->cfg)) {
        char path[CONFIG_PATH_LEN * 2] = "config.ini";
        config_path(path, sizeof path);
        say(a, NOTE_ERROR, NOTE_KEY_NONE, "Cannot save %s: %s", path, strerror(errno));
    }
}

static const char *open_error(int err) {
    switch (err) {
    case EACCES:
    case EPERM: return "permission denied (see Device permissions in the README)";
    case EBUSY: return "the port is in use by another program";
    case ENOENT:
    case ENODEV: return "the serial port is not plugged in";
    default: return strerror(err);
    }
}

static ch9329 *open_ch9329(app *a, const char *path, const setup *st, char *err, size_t n) {
    ch9329_config cfg = {
        .path = path,
        .baud = st ? st->baud : 0,
        .preferred_baud = st ? st->detected_baud : 0,
        .variant = CH9329_VARIANT_AUTO,
        .notify = on_link_notify,
        .notify_ctx = a,
    };
    ch9329 *dev = ch9329_open(&cfg);
    if (!dev)
        snprintf(err, n, "Cannot open %s: %s", path, open_error(errno));
    return dev;
}

// The known setup that last used this serial port, for its baud rate.
static const setup *setup_for_port(app *a, const char *video, const char *serial) {
    setup *st = config_find_setup(&a->cfg, video, serial);
    for (int i = 0; !st && i < a->cfg.nsetups; i++)
        if (!strcmp(a->cfg.setups[i].serial, serial))
            st = &a->cfg.setups[i];
    return st;
}

// --- Window, cursor, keyboard grab -------------------------------------------------------

static void update_grab(app *a) {
    int mode = a->cfg.settings.system_shortcuts;
    bool want = a->st.mode == APP_SESSION &&
                (mode == GRAB_ALWAYS || (mode == GRAB_FULLSCREEN && a->st.fullscreen));
    SDL_SetWindowKeyboardGrab(a->window, want);
}

static input_rect video_rect(const app *a) {
    return input_video_rect((float)a->st.win_w, (float)a->st.win_h, a->tex_w, a->tex_h);
}

static bool pointer_over_ui(app *a) {
    return a->st.mode == APP_CONNECT || a->st.overlay != OVERLAY_NONE || ui_hit(a->u, a->mouse_x, a->mouse_y);
}

static void update_cursor(app *a) {
    bool hide = false;
    if (a->st.mode == APP_SESSION && !a->st.mouse_captured && a->st.mouse_mode == MOUSE_ABSOLUTE &&
        a->cfg.settings.hide_cursor && !pointer_over_ui(a) && a->tex) {
        int x, y;
        hide = input_map_abs(video_rect(a), a->mouse_x, a->mouse_y, &x, &y);
    }
    if (hide != a->cursor_hidden) {
        a->cursor_hidden = hide;
        if (hide)
            SDL_HideCursor();
        else
            SDL_ShowCursor();
    }
}

static void set_title(app *a) {
    char title[256];
    if (a->st.mode == APP_SESSION)
        snprintf(title, sizeof title, "%s – %s", APP_NAME, a->st.setup_label);
    else
        snprintf(title, sizeof title, "%s", APP_NAME);
    SDL_SetWindowTitle(a->window, title);
}

// --- Releasing ---------------------------------------------------------------------------

static void release_capture(app *a) {
    if (!a->st.mouse_captured)
        return;
    a->st.mouse_captured = false;
    SDL_SetWindowRelativeMouseMode(a->window, false);
    a->dirty = true;
}

// Releases every key, media key and mouse button on the target.
static void release_all(app *a) {
    if (a->link)
        ch9329_release_all(a->link);
    SDL_Scancode host = a->in.host;
    input_init(&a->in, host);
}

// --- Paste -------------------------------------------------------------------------------

static void paste_progress(app *a) {
    a->st.paste_done = paste_done(a->paste);
    a->st.paste_total = paste_total(a->paste);
    notify_push(&a->notes, NOTE_INFO, NOTE_KEY_PASTE, now_ns(), NOTIFY_FOREVER, "Pasting %d/%d. Press any key to cancel.",
                paste_done(a->paste), paste_total(a->paste));
    a->dirty = true;
}

static void paste_finish(app *a, const char *why) {
    if (!a->paste)
        return;
    int done = paste_done(a->paste), total = paste_total(a->paste), skipped = paste_skipped(a->paste);
    notify_remove(&a->notes, NOTE_KEY_PASTE);
    char extra[96] = "";
    if (skipped)
        snprintf(extra, sizeof extra, " %d character%s skipped: not on the %s layout.", skipped,
                 skipped == 1 ? "" : "s", keymap_label(a->cfg.settings.target_layout));
    if (why)
        say(a, NOTE_INFO, NOTE_KEY_PASTE, "%s at %d/%d.%s", why, done, total, extra);
    else
        say(a, NOTE_INFO, NOTE_KEY_PASTE, "Pasted %d character%s.%s", total - skipped,
             total - skipped == 1 ? "" : "s", extra);
    paste_free(a->paste);
    a->paste = nullptr;
    a->st.pasting = false;
    if (a->link)
        ch9329_release_all(a->link); // keys still held by the paste
}

static void paste_begin(app *a, const char *text) {
    release_all(a);
    a->paste = paste_create(text, a->cfg.settings.target_layout);
    a->st.pasting = true;
    a->paste_next_poll = 0;
    paste_progress(a);
}

// --- Overlays ----------------------------------------------------------------------------

static void open_overlay(app *a, overlay ov) {
    if (a->st.overlay == ov)
        return;
    release_all(a);
    release_capture(a);
    a->st.overlay = ov;
    if (ov == OVERLAY_SETTINGS)
        SDL_StartTextInput(a->window); // for the number field
    else
        SDL_StopTextInput(a->window);
    a->info_next = 0;
    a->dirty = true;
}

void app_close_overlay(app *a) {
    if (a->st.overlay == OVERLAY_CONFIRM_PASTE) {
        free(a->pending_paste);
        a->pending_paste = nullptr;
    }
    a->st.overlay = OVERLAY_NONE;
    SDL_StopTextInput(a->window);
    a->dirty = true;
}

static void toggle_overlay(app *a, overlay ov) {
    if (a->st.overlay == ov)
        app_close_overlay(a);
    else
        open_overlay(a, ov);
}

// --- Toolbar -----------------------------------------------------------------------------

static bool toolbar_wanted(const app *a) {
    if (a->st.mode != APP_SESSION)
        return false;
    switch (a->cfg.settings.toolbar) {
    case TOOLBAR_SHOWN: return !a->toolbar_toggled;
    case TOOLBAR_OFF: return a->toolbar_toggled;
    default: return a->st.toolbar_pinned || a->toolbar_revealed;
    }
}

static float toolbar_target(const app *a) {
    return toolbar_wanted(a) ? 0.0f : 1.0f;
}

static void update_toolbar(app *a) {
    float target = toolbar_target(a);
    if (target == a->toolbar_to)
        return;
    a->toolbar_from = a->st.toolbar_offset;
    a->toolbar_to = target;
    a->toolbar_anim_start = now_ns();
    a->dirty = true;
}

// --- Connect panel -----------------------------------------------------------------------

static void close_probe(app *a) {
    ch9329_close(a->probe);
    a->probe = nullptr;
    a->probe_path[0] = '\0';
    a->st.connect.probing = false;
}

static void start_probe(app *a) {
    connect_state *c = &a->st.connect;
    if (c->port < 0 || c->card < 0) {
        close_probe(a);
        return;
    }
    const char *path = a->devs.ports[c->port].path;
    if (a->probe && !strcmp(a->probe_path, path))
        return;
    close_probe(a);
    char err[256];
    a->probe = open_ch9329(a, path, setup_for_port(a, a->devs.cards[c->card].path, path), err, sizeof err);
    if (!a->probe) {
        copy_str(c->error, sizeof c->error, err);
        return;
    }
    copy_str(a->probe_path, sizeof a->probe_path, path);
    c->probing = true;
    ch9329_get_status(a->probe, &c->probe);
}

static void update_choice(app *a) {
    connect_state *c = &a->st.connect;
    c->choice_ok = false;
    if (c->card < 0 || c->size < 0 || c->rate < 0 || c->size >= c->nsizes || c->rate >= c->nrates)
        return;
    c->choice_ok = format_choose(a->devs.cards[c->card].caps, c->sizes[c->size].width, c->sizes[c->size].height,
                                 c->rates[c->rate], &c->choice);
}

static void fill_rates(app *a, int prefer_fps) {
    connect_state *c = &a->st.connect;
    const format_size *sz = &c->sizes[c->size];
    c->nrates = format_rates(a->devs.cards[c->card].caps, sz->width, sz->height, c->rates, APP_MAX_RATES);
    c->rate = -1;
    for (int i = 0; i < c->nrates && c->rate < 0; i++)
        if (c->rates[i] == prefer_fps)
            c->rate = i;
    for (int i = 0; i < c->nrates && c->rate < 0; i++)
        if (c->rates[i] <= 60)
            c->rate = i;
    if (c->rate < 0 && c->nrates)
        c->rate = c->nrates - 1;
}

void app_select_card(app *a, int card) {
    connect_state *c = &a->st.connect;
    c->card = card;
    c->nsizes = c->nrates = 0;
    c->size = c->rate = -1;
    c->error[0] = '\0';
    if (card < 0 || card >= a->devs.ncards) {
        c->card = -1;
        c->choice_ok = false;
        close_probe(a);
        return;
    }
    const devscan_card *dc = &a->devs.cards[card];
    c->nsizes = format_sizes(dc->caps, c->sizes, APP_MAX_SIZES);

    // The last size, rate and port used with this card, if it was used before.
    const setup *prev = nullptr;
    for (int i = 0; i < a->cfg.nsetups && !prev; i++)
        if (!strcmp(a->cfg.setups[i].video, dc->path))
            prev = &a->cfg.setups[i];
    int w = 0, h = 0, fps = 0;
    if (prev && prev->width) {
        w = prev->width;
        h = prev->height;
        fps = prev->fps;
    } else {
        format_default(dc->caps, &w, &h, &fps);
    }
    for (int i = 0; i < c->nsizes && c->size < 0; i++)
        if (c->sizes[i].width == w && c->sizes[i].height == h)
            c->size = i;
    if (c->size < 0 && c->nsizes) {
        format_default(dc->caps, &w, &h, &fps);
        for (int i = 0; i < c->nsizes && c->size < 0; i++)
            if (c->sizes[i].width == w && c->sizes[i].height == h)
                c->size = i;
    }
    if (c->size >= 0)
        fill_rates(a, fps);
    update_choice(a);

    int port = prev ? devscan_find_port(&a->devs, prev->serial) : -1;
    if (port < 0)
        port = devscan_pair(&a->devs, card);
    if (port < 0 && a->devs.nports)
        port = 0;
    c->port = port;
    start_probe(a);
    a->dirty = true;
}

void app_select_port(app *a, int port) {
    a->st.connect.port = port >= 0 && port < a->devs.nports ? port : -1;
    a->st.connect.error[0] = '\0';
    start_probe(a);
    a->dirty = true;
}

void app_select_size(app *a, int size) {
    connect_state *c = &a->st.connect;
    if (size < 0 || size >= c->nsizes)
        return;
    int fps = c->rate >= 0 ? c->rates[c->rate] : 0;
    c->size = size;
    fill_rates(a, fps);
    update_choice(a);
    a->dirty = true;
}

void app_select_rate(app *a, int rate) {
    connect_state *c = &a->st.connect;
    if (rate < 0 || rate >= c->nrates)
        return;
    c->rate = rate;
    update_choice(a);
    a->dirty = true;
}

// Shows the connect panel, with the most recently used card that is present chosen.
static void enter_connect(app *a) {
    a->st.mode = APP_CONNECT;
    int card = -1;
    for (int i = 0; i < a->cfg.nsetups && card < 0; i++)
        card = devscan_find_card(&a->devs, a->cfg.setups[i].video);
    if (card < 0 && a->devs.ncards)
        card = 0;
    app_select_card(a, card);
    set_title(a);
    update_grab(a);
    update_cursor(a);
}

// --- Session -----------------------------------------------------------------------------

static void open_link(app *a) {
    a->st.link_error[0] = '\0';
    a->link_state = CH9329_LINK_NO_REPLY;
    a->usb_switch = -1;
    if (a->probe && !strcmp(a->probe_path, a->serial)) {
        a->link = a->probe; // already open, and maybe already talking to the chip
        a->probe = nullptr;
        a->probe_path[0] = '\0';
    } else {
        close_probe(a);
        a->link = open_ch9329(a, a->serial, config_find_setup(&a->cfg, a->video, a->serial), a->st.link_error,
                              sizeof a->st.link_error);
        if (!a->link)
            say(a, NOTE_ERROR, NOTE_KEY_LINK, "%s", a->st.link_error);
    }
    if (a->link) {
        ch9329_set_mouse_mode(a->link, a->st.mouse_mode == MOUSE_RELATIVE ? CH9329_MOUSE_REL : CH9329_MOUSE_ABS);
        ch9329_get_status(a->link, &a->st.link);
        a->link_state = a->st.link.link;
        a->link_was_ok = a->link_state == CH9329_LINK_OK;
        a->st.link_was_ok = a->link_was_ok;
    }
    a->st.have_link = a->link != nullptr;
}

static void close_link(app *a) {
    ch9329_close(a->link);
    a->link = nullptr;
    a->st.have_link = false;
}

static bool open_capture(app *a, char *err, size_t n) {
    a->cap = capture_open(a->video, &a->fmt, on_frame_notify, a, err, n);
    a->st.have_capture = a->cap != nullptr;
    if (a->cap) {
        capture_get_status(a->cap, &a->st.capture);
        a->cap_state = a->st.capture.state;
    }
    return a->cap != nullptr;
}

static void open_audio(app *a) {
    a->st.audio_error[0] = '\0';
    a->st.have_audio = false;
    if (!a->cfg.settings.audio || !a->st.card)
        return;
    a->aud = audio_open(a->st.card->alsa_id, a->st.card->name, a->st.audio_error, sizeof a->st.audio_error);
    if (a->aud) {
        audio_get_status(a->aud, &a->st.audio);
        a->st.have_audio = true;
    } else {
        say(a, NOTE_ERROR, NOTE_KEY_NONE, "%s. The session runs without audio.", a->st.audio_error);
    }
}

static void close_audio(app *a) {
    audio_close(a->aud);
    a->aud = nullptr;
    a->st.have_audio = false;
}

static void refresh_session_pointers(app *a) {
    int ci = devscan_find_card(&a->devs, a->video), pi = devscan_find_port(&a->devs, a->serial);
    a->st.card = ci >= 0 ? &a->devs.cards[ci] : nullptr;
    a->st.port = pi >= 0 ? &a->devs.ports[pi] : nullptr;
    a->st.setup = config_find_setup(&a->cfg, a->video, a->serial);
}

// Starts a session. Returns false, with the reason in the connect panel, if the capture card
// cannot be used. A serial port that cannot be opened is not a reason to stop.
static bool start_session(app *a, const char *video, const char *serial, int w, int h, int fps) {
    connect_state *c = &a->st.connect;
    int ci = devscan_find_card(&a->devs, video);
    if (ci < 0) {
        snprintf(c->error, sizeof c->error, "The capture card is not plugged in: %s", video);
        return false;
    }
    if (!format_choose(a->devs.cards[ci].caps, w, h, fps, &a->fmt)) {
        snprintf(c->error, sizeof c->error, "The capture card offers no format this app can show.");
        return false;
    }
    copy_str(a->video, sizeof a->video, video);
    copy_str(a->serial, sizeof a->serial, serial);
    if (!open_capture(a, c->error, sizeof c->error))
        return false;
    c->error[0] = '\0';

    setup *st = config_touch_setup(&a->cfg, video, serial, (int64_t)time(nullptr));
    st->width = a->fmt.width;
    st->height = a->fmt.height;
    st->fps = a->fmt.fps;
    save_config(a);

    a->st.mode = APP_SESSION;
    a->st.overlay = OVERLAY_NONE;
    a->st.mouse_mode = a->cfg.settings.mouse_mode;
    a->st.mouse_captured = false;
    a->toolbar_toggled = false;
    a->toolbar_revealed = false;
    a->st.toolbar_offset = a->toolbar_from = a->toolbar_to = toolbar_target(a);
    refresh_session_pointers(a);
    device_label(a, video, serial, a->st.setup_label, sizeof a->st.setup_label);
    input_init(&a->in, host_scancode(a->cfg.settings.host_key));
    open_link(a);
    open_audio(a);
    if (a->cfg.settings.start_fullscreen)
        SDL_SetWindowFullscreen(a->window, true);
    set_title(a);
    update_grab(a);
    update_toolbar(a);
    a->dirty = true;
    return true;
}

static void end_session(app *a) {
    if (a->st.mode != APP_SESSION)
        return;
    paste_finish(a, "Paste stopped");
    free(a->pending_paste);
    a->pending_paste = nullptr;
    release_capture(a);
    close_link(a); // releases everything on the target first
    close_audio(a);
    capture_close(a->cap);
    a->cap = nullptr;
    a->st.have_capture = false;
    if (a->tex)
        SDL_DestroyTexture(a->tex);
    a->tex = nullptr;
    a->tex_w = a->tex_h = 0;
    a->st.overlay = OVERLAY_NONE;
    a->st.card = nullptr;
    a->st.port = nullptr;
    a->st.setup = nullptr;
    notify_remove(&a->notes, NOTE_KEY_PASTE);
}

void app_connect_selected(app *a) {
    connect_state *c = &a->st.connect;
    if (c->card < 0 || !c->choice_ok) {
        copy_str(c->error, sizeof c->error, "Choose a capture card first.");
        return;
    }
    if (c->port < 0) {
        copy_str(c->error, sizeof c->error, "Choose a serial port first.");
        return;
    }
    start_session(a, a->devs.cards[c->card].path, a->devs.ports[c->port].path, c->choice.width, c->choice.height,
                  c->choice.fps);
    a->dirty = true;
}

void app_connect_setup(app *a, int index) {
    if (index < 0 || index >= a->cfg.nsetups)
        return;
    setup st = a->cfg.setups[index]; // start_session reorders the list
    start_session(a, st.video, st.serial, st.width, st.height, st.fps);
    a->dirty = true;
}

void app_delete_setup(app *a, int index) {
    if (index < 0 || index >= a->cfg.nsetups)
        return;
    config_remove_setup(&a->cfg, index);
    save_config(a);
    a->dirty = true;
}

bool app_setup_present(const app *a, int index) {
    return index >= 0 && index < a->cfg.nsetups && exists(a->cfg.setups[index].video) &&
           exists(a->cfg.setups[index].serial);
}

void app_setup_label(const app *a, int index, char *buf, size_t n) {
    device_label(a, a->cfg.setups[index].video, a->cfg.setups[index].serial, buf, n);
}

// --- Device events -----------------------------------------------------------------------

static void on_link_event(app *a) {
    if (a->probe) {
        ch9329_get_status(a->probe, &a->st.connect.probe);
        a->dirty = true;
    }
    if (!a->link)
        return;
    ch9329_status s;
    ch9329_get_status(a->link, &s);
    a->st.link = s;
    a->dirty = true;
    if (s.link != a->link_state) {
        char chip[96];
        view_chip(&s, chip, sizeof chip);
        if (s.link == CH9329_LINK_OK) {
            notify_remove(&a->notes, NOTE_KEY_LINK);
            say(a, NOTE_INFO, NOTE_KEY_LINK, "Keyboard/mouse link: %s%s", chip,
                 s.target_usb ? ", target connected" : ", target not connected");
            a->link_was_ok = a->st.link_was_ok = true;
            // The chip comes back with everything released; the app forgets its held keys too.
            SDL_Scancode host = a->in.host;
            bool host_down = a->in.host_down;
            input_init(&a->in, host);
            a->in.host_down = host_down;
            // Remember the rate, so the next connect tries it first.
            setup *st = config_find_setup(&a->cfg, a->video, a->serial);
            if (st && !s.baud_fixed && st->detected_baud != s.baud) {
                st->detected_baud = s.baud;
                save_config(a);
            }
        } else if (a->link_state == CH9329_LINK_OK) {
            say(a, NOTE_ERROR, NOTE_KEY_LINK, "Keyboard/mouse link lost");
            paste_finish(a, "Paste stopped: the keyboard/mouse link was lost");
        }
        a->link_state = s.link;
    }
    if (s.usb_switch != a->usb_switch) {
        if (a->usb_switch >= 0 && s.usb_switch >= 0)
            say(a, NOTE_INFO, NOTE_KEY_USB, "USB-A port switched to the %s", s.usb_switch ? "target" : "host");
        a->usb_switch = s.usb_switch;
    }
}

static void on_capture_change(app *a) {
    capture_state s = a->st.capture.state;
    if (s == a->cap_state)
        return;
    if (s == CAPTURE_LOST)
        say(a, NOTE_ERROR, NOTE_KEY_CAPTURE, "Capture card disconnected");
    else if (s == CAPTURE_NO_SIGNAL)
        say(a, NOTE_ERROR, NOTE_KEY_CAPTURE, "No signal");
    else if (s == CAPTURE_STREAMING && a->cap_state != CAPTURE_STARTING)
        notify_remove(&a->notes, NOTE_KEY_CAPTURE);
    a->cap_state = s;
}

static void on_hotplug(app *a) {
    // Keep the connect panel's choices by path across the rescan.
    char card[DEVSCAN_PATH_LEN] = "", port[DEVSCAN_PATH_LEN] = "";
    connect_state *c = &a->st.connect;
    if (c->card >= 0)
        copy_str(card, sizeof card, a->devs.cards[c->card].path);
    if (c->port >= 0)
        copy_str(port, sizeof port, a->devs.ports[c->port].path);
    devscan_free(&a->devs);
    devscan_scan(&a->devs);
    a->st.devs = &a->devs;
    a->dirty = true;

    if (a->st.mode == APP_CONNECT) {
        int ci = devscan_find_card(&a->devs, card);
        if (ci < 0) {
            // The chosen card is gone, or there was none: start over with what is there now.
            app_select_card(a, a->devs.ncards ? 0 : -1);
            return;
        }
        c->card = ci; // the same card, maybe at another index
        update_choice(a);
        int pi = devscan_find_port(&a->devs, port);
        if (pi >= 0) {
            c->port = pi;
        } else {
            pi = devscan_pair(&a->devs, ci);
            app_select_port(a, pi >= 0 ? pi : (a->devs.nports ? 0 : -1));
        }
        return;
    }

    refresh_session_pointers(a);
    // Devices that come back under the same by-id path are reopened.
    if (a->cap && a->st.capture.state == CAPTURE_LOST && a->st.card) {
        capture_close(a->cap);
        a->cap = nullptr;
        char err[256];
        if (open_capture(a, err, sizeof err))
            notify_remove(&a->notes, NOTE_KEY_CAPTURE);
        else
            say(a, NOTE_ERROR, NOTE_KEY_CAPTURE, "%s", err);
        if (a->aud == nullptr && a->cfg.settings.audio)
            open_audio(a);
    }
    bool link_gone = !a->link || a->st.link.link == CH9329_LINK_DOWN;
    if (link_gone && a->st.port) {
        close_link(a);
        open_link(a);
    }
}

// --- Actions -----------------------------------------------------------------------------

bool app_can(const app *a, action_id id) {
    return id >= 0 && id < ACTION_COUNT && actions[id].available(&a->st);
}

static void set_mouse_mode(app *a, int mode) {
    release_capture(a);
    release_all(a);
    a->st.mouse_mode = mode;
    if (a->link)
        ch9329_set_mouse_mode(a->link, mode == MOUSE_RELATIVE ? CH9329_MOUSE_REL : CH9329_MOUSE_ABS);
    if (mode == MOUSE_RELATIVE)
        say(a, NOTE_INFO, NOTE_KEY_MOUSE, "Relative mouse. Click the video to capture the pointer.");
    else
        say(a, NOTE_INFO, NOTE_KEY_MOUSE, "Absolute mouse.");
    update_cursor(a);
}

static void start_paste(app *a) {
    char *text = SDL_GetClipboardText();
    if (!text || !*text) {
        say(a, NOTE_INFO, NOTE_KEY_PASTE, "The clipboard has no text.");
        SDL_free(text);
        return;
    }
    int n = paste_count(text);
    if (n > a->cfg.settings.paste_confirm_above) {
        a->pending_paste = xstrdup(text);
        a->st.paste_pending_chars = n;
        open_overlay(a, OVERLAY_CONFIRM_PASTE);
    } else {
        paste_begin(a, text);
    }
    SDL_free(text);
}

void app_do(app *a, action_id id) {
    if (!app_can(a, id))
        return;
    if (a->paste && id != ACTION_PASTE)
        paste_finish(a, "Paste cancelled");
    a->dirty = true;
    switch (id) {
    case ACTION_FULLSCREEN: SDL_SetWindowFullscreen(a->window, !a->st.fullscreen); break;
    case ACTION_PASTE:
        if (a->paste)
            paste_finish(a, "Paste cancelled");
        else
            start_paste(a);
        break;
    case ACTION_MOUSE_MODE:
        set_mouse_mode(a, a->st.mouse_mode == MOUSE_ABSOLUTE ? MOUSE_RELATIVE : MOUSE_ABSOLUTE);
        break;
    case ACTION_CTRL_ALT_DEL:
        app_send_tap(a, CH9329_MOD_LEFT_CTRL | CH9329_MOD_LEFT_ALT, (uint8_t)SDL_SCANCODE_DELETE);
        break;
    case ACTION_EXTRA_KEYS: toggle_overlay(a, OVERLAY_EXTRA_KEYS); break;
    case ACTION_USB_SWITCH:
        if (a->link) {
            bool to_target = a->st.link.usb_switch != 1;
            ch9329_usb_switch(a->link, to_target);
            say(a, NOTE_INFO, NOTE_KEY_USB, "Switching the USB-A port to the %s…", to_target ? "target" : "host");
        }
        break;
    case ACTION_TOOLBAR:
        a->toolbar_toggled = !a->toolbar_toggled;
        if (a->cfg.settings.toolbar == TOOLBAR_AUTO) {
            a->toolbar_toggled = false;
            a->st.toolbar_pinned = !a->st.toolbar_pinned;
        }
        update_toolbar(a);
        break;
    case ACTION_SETTINGS: toggle_overlay(a, OVERLAY_SETTINGS); break;
    case ACTION_INFO: toggle_overlay(a, OVERLAY_INFO); break;
    case ACTION_SHORTCUTS: toggle_overlay(a, OVERLAY_SHORTCUTS); break;
    case ACTION_DISCONNECT:
        end_session(a);
        enter_connect(a);
        break;
    case ACTION_QUIT: a->running = false; break;
    case ACTION_COUNT: break;
    }
}

void app_send_tap(app *a, ch9329_mod mods, uint8_t usage) {
    if (a->link)
        ch9329_tap(a->link, mods, usage);
}

void app_send_consumer(app *a, ch9329_consumer key) {
    if (!a->link)
        return;
    ch9329_consumer_key(a->link, key, true);
    ch9329_consumer_key(a->link, key, false);
}

void app_send_system(app *a, ch9329_system key) {
    if (!a->link)
        return;
    ch9329_system_key(a->link, key, true);
    ch9329_system_key(a->link, key, false);
}

void app_confirm(app *a, bool yes) {
    overlay ov = a->st.overlay;
    char *text = a->pending_paste;
    a->pending_paste = nullptr;
    app_close_overlay(a);
    if (yes && ov == OVERLAY_CONFIRM_PASTE && text)
        paste_begin(a, text);
    else if (yes && ov == OVERLAY_CONFIRM_POWER)
        app_send_system(a, CH9329_SYSTEM_POWER);
    free(text);
}

void app_ask_power(app *a) {
    open_overlay(a, OVERLAY_CONFIRM_POWER);
}

void app_toggle_pin(app *a) {
    a->st.toolbar_pinned = !a->st.toolbar_pinned;
    update_toolbar(a);
}

void app_set_clipboard(app *a, const char *text) {
    SDL_SetClipboardText(text);
    say(a, NOTE_INFO, NOTE_KEY_NONE, "Copied to the clipboard.");
}

// Applies a changed setting at once.
static void setting_changed(app *a, const config_option *opt) {
    settings *s = &a->cfg.settings;
    if (!strcmp(opt->key, "host_key")) {
        a->in.host = host_scancode(s->host_key);
        copy_str(a->st.host_name, sizeof a->st.host_name, host_name(s->host_key));
    } else if (!strcmp(opt->key, "system_shortcuts")) {
        update_grab(a);
    } else if (!strcmp(opt->key, "toolbar")) {
        a->toolbar_toggled = false;
        update_toolbar(a);
    } else if (!strcmp(opt->key, "audio") && a->st.mode == APP_SESSION) {
        close_audio(a);
        open_audio(a);
    } else if (!strcmp(opt->key, "notifications") && !s->notifications) {
        for (int i = a->notes.count - 1; i >= 0; i--)
            if (a->notes.items[i].level == NOTE_INFO && a->notes.items[i].key != NOTE_KEY_PASTE)
                notify_remove(&a->notes, a->notes.items[i].key);
    }
    save_config(a);
    a->dirty = true;
}

void app_set_bool(app *a, const config_option *opt, bool value) {
    *config_bool(&a->cfg.settings, opt) = value;
    setting_changed(a, opt);
}

void app_set_int(app *a, const config_option *opt, int value) {
    *config_int(&a->cfg.settings, opt) = value;
    setting_changed(a, opt);
}

// --- Input -------------------------------------------------------------------------------

static void run_shortcut(app *a, SDL_Scancode sc) {
    const action *ac = actions_find_key(SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false));
    if (ac)
        app_do(a, ac->id);
}

static void on_key(app *a, const SDL_Event *e) {
    SDL_Scancode sc = e->key.scancode;
    bool down = e->key.down, repeat = e->key.repeat;
    bool ui_keyboard = a->st.mode == APP_CONNECT || a->st.overlay != OVERLAY_NONE;

    if (down && !repeat && sc == SDL_SCANCODE_ESCAPE && a->st.overlay != OVERLAY_NONE && !a->in.host_down) {
        app_close_overlay(a);
        input_swallow(&a->in, sc);
        return;
    }
    key_route r = input_route_key(&a->in, sc, down, repeat, ui_keyboard);
    // Any key press cancels a paste, and is not sent. A shortcut cancels it and runs.
    if (a->paste && down && (r == KEY_TO_TARGET || r == KEY_TO_UI)) {
        paste_finish(a, "Paste cancelled");
        input_swallow(&a->in, sc);
        return;
    }
    switch (r) {
    case KEY_TO_TARGET: input_send_key(a->link, sc, down); break;
    case KEY_TO_UI:
        ui_handle_event(a->u, e);
        a->dirty = true;
        break;
    case KEY_SHORTCUT: run_shortcut(a, sc); break;
    case KEY_HOST_ALONE: release_capture(a); break;
    case KEY_SWALLOW: break;
    }
}

static void on_mouse(app *a, const SDL_Event *ev) {
    SDL_Event e = *ev;
    SDL_ConvertEventToRenderCoordinates(a->renderer, &e);
    bool session = a->st.mode == APP_SESSION && a->st.overlay == OVERLAY_NONE;

    if (session && a->st.mouse_captured) {
        // Relative mode: everything goes to the target, in the raw deltas SDL gives.
        switch (ev->type) {
        case SDL_EVENT_MOUSE_MOTION: input_send_motion(&a->in, a->link, ev->motion.xrel, ev->motion.yrel); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: input_send_button(&a->in, a->link, ev->button.button, ev->button.down); break;
        case SDL_EVENT_MOUSE_WHEEL:
            input_send_wheel(&a->in, a->link,
                             ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev->wheel.y : ev->wheel.y);
            break;
        default: break;
        }
        return;
    }

    if (e.type == SDL_EVENT_MOUSE_MOTION) {
        a->mouse_x = e.motion.x;
        a->mouse_y = e.motion.y;
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        a->mouse_x = e.button.x;
        a->mouse_y = e.button.y;
    }

    // The toolbar slides in at the top edge and stays while the pointer is on it.
    if (a->st.mode == APP_SESSION && a->cfg.settings.toolbar == TOOLBAR_AUTO) {
        bool on_bar = a->st.toolbar_visible && ui_hit(a->u, a->mouse_x, a->mouse_y) &&
                      a->mouse_y < (float)view_toolbar_height(ui_context(a->u)) * 2;
        bool revealed = (a->mouse_y >= 0 && a->mouse_y <= TOOLBAR_REVEAL_PX) || on_bar;
        if (revealed != a->toolbar_revealed) {
            a->toolbar_revealed = revealed;
            update_toolbar(a);
        }
    }

    bool button = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP;
    ch9329_button bit = button ? input_button(e.button.button) : 0;
    // While a button pressed on the UI is held, everything goes to the UI, and a release
    // goes where its press went.
    bool to_ui = !session || a->ui_buttons || ui_hit(a->u, a->mouse_x, a->mouse_y);
    if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && bit)
        to_ui = !session || (a->ui_buttons & bit);
    if (to_ui) {
        ui_handle_event(a->u, ev);
        a->dirty = true;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
            a->ui_buttons |= bit;
        else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP)
            a->ui_buttons &= ~bit;
        update_cursor(a);
        return;
    }
    if (a->st.toolbar_visible)
        a->dirty = true; // hover effects

    input_rect vr = video_rect(a);
    int x, y;
    bool inside = a->tex && input_map_abs(vr, a->mouse_x, a->mouse_y, &x, &y);
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION:
        if (a->st.mouse_mode != MOUSE_ABSOLUTE || !a->link || !a->tex)
            break;
        if (!inside && a->in.buttons) {
            // Dragging out of the video: keep the target's pointer on the edge.
            float px = SDL_clamp(a->mouse_x, vr.x, vr.x + vr.w - 1), py = SDL_clamp(a->mouse_y, vr.y, vr.y + vr.h - 1);
            inside = input_map_abs(vr, px, py, &x, &y);
        }
        if (inside)
            ch9329_mouse_move_abs(a->link, x, y);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (!inside)
            break;
        if (a->st.mouse_mode == MOUSE_RELATIVE) {
            // The first click captures the pointer, and is not sent.
            a->st.mouse_captured = SDL_SetWindowRelativeMouseMode(a->window, true);
            if (a->st.mouse_captured)
                say(a, NOTE_INFO, NOTE_KEY_MOUSE, "Mouse captured. %s to release, %s+/ for shortcuts.",
                     a->st.host_name, a->st.host_name);
            break;
        }
        if (a->link)
            ch9329_mouse_move_abs(a->link, x, y);
        input_send_button(&a->in, a->link, e.button.button, true);
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (a->in.buttons & bit)
            input_send_button(&a->in, a->link, e.button.button, false);
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (inside && a->st.mouse_mode == MOUSE_ABSOLUTE)
            input_send_wheel(&a->in, a->link, e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y);
        break;
    default: break;
    }
    update_cursor(a);
}

// --- Main loop ---------------------------------------------------------------------------

void app_handle_event(app *a, const SDL_Event *e) {
    a->st.now = now_ns();
    if (e->type == a->ev_frame) {
        atomic_store(&a->frame_pending, false);
        a->dirty = true;
        return;
    }
    if (e->type == a->ev_link) {
        atomic_store(&a->link_pending, false);
        on_link_event(a);
        return;
    }
    if (e->type == a->ev_hotplug) {
        atomic_store(&a->hotplug_pending, false);
        on_hotplug(a);
        return;
    }
    switch (e->type) {
    case SDL_EVENT_QUIT: a->running = false; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        release_all(a);
        release_capture(a);
        a->ui_buttons = 0;
        break;
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        a->st.fullscreen = e->type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
        update_grab(a);
        a->dirty = true;
        break;
    case SDL_EVENT_WINDOW_RESIZED:
        if (!(SDL_GetWindowFlags(a->window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED)))
            SDL_GetWindowSize(a->window, &a->ws.width, &a->ws.height);
        a->dirty = true;
        break;
    case SDL_EVENT_WINDOW_MOVED:
        if (!(SDL_GetWindowFlags(a->window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED)))
            a->ws.has_position = SDL_GetWindowPosition(a->window, &a->ws.x, &a->ws.y);
        break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        ui_set_scale(a->u, SDL_GetWindowDisplayScale(a->window));
        a->dirty = true;
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        a->mouse_x = a->mouse_y = -1;
        if (a->toolbar_revealed) {
            a->toolbar_revealed = false;
            update_toolbar(a);
        }
        a->dirty = true;
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_EXPOSED: a->dirty = true; break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: on_key(a, e); break;
    case SDL_EVENT_TEXT_INPUT:
        if (a->st.overlay != OVERLAY_NONE) {
            ui_handle_event(a->u, e);
            a->dirty = true;
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL: on_mouse(a, e); break;
    default: break;
    }
}

void app_tick(app *a) {
    int64_t now = now_ns();
    a->st.now = now;
    if (notify_expire(&a->notes, now))
        a->dirty = true;

    if (a->paste) {
        if (!a->link || a->st.link.link != CH9329_LINK_OK) {
            paste_finish(a, "Paste stopped: the keyboard/mouse link is not connected");
        } else if (!paste_step(a->paste, a->link)) {
            paste_finish(a, nullptr);
        } else {
            a->paste_next_poll = now + PASTE_POLL;
            paste_progress(a);
        }
    }

    if (a->st.toolbar_offset != a->toolbar_to) {
        float t = (float)(now - a->toolbar_anim_start) / (float)TOOLBAR_ANIM;
        a->st.toolbar_offset = t >= 1 ? a->toolbar_to : a->toolbar_from + (a->toolbar_to - a->toolbar_from) * t;
        a->dirty = true;
    }
    a->st.toolbar_visible = a->st.mode == APP_SESSION && a->st.toolbar_offset < 1.0f;

    if (a->st.overlay == OVERLAY_INFO && now >= a->info_next) {
        a->info_next = now + INFO_REFRESH;
        a->dirty = true;
    }
}

int app_timeout_ms(const app *a) {
    int64_t now = now_ns(), next = notify_next_expiry(&a->notes);
    if (a->paste && a->paste_next_poll < next)
        next = a->paste_next_poll;
    if (a->st.toolbar_offset != a->toolbar_to)
        next = now + 8 * MS_NS;
    if (a->st.overlay == OVERLAY_INFO && a->info_next < next)
        next = a->info_next;
    if (next == INT64_MAX)
        return -1;
    return next <= now ? 0 : (int)((next - now + MS_NS - 1) / MS_NS);
}

bool app_running(const app *a) {
    return a->running;
}

static SDL_PixelFormat pixel_format(frame_format f) {
    switch (f) {
    case FRAME_YUY2: return SDL_PIXELFORMAT_YUY2;
    case FRAME_UYVY: return SDL_PIXELFORMAT_UYVY;
    case FRAME_NV12: return SDL_PIXELFORMAT_NV12;
    case FRAME_IYUV: return SDL_PIXELFORMAT_IYUV;
    default: return SDL_PIXELFORMAT_XRGB8888;
    }
}

static SDL_Colorspace colorspace(const frame *f) {
    if (f->format == FRAME_XRGB8888)
        return SDL_COLORSPACE_SRGB;
    switch (f->colorspace) {
    case FRAME_BT601_FULL: return SDL_COLORSPACE_BT601_FULL;
    case FRAME_BT709_LIMITED: return SDL_COLORSPACE_BT709_LIMITED;
    case FRAME_BT709_FULL: return SDL_COLORSPACE_BT709_FULL;
    default: return SDL_COLORSPACE_BT601_LIMITED;
    }
}

static void upload(app *a, const frame *f) {
    if (!a->tex || a->tex_format != f->format || a->tex_colorspace != f->colorspace || a->tex_w != f->width ||
        a->tex_h != f->height) {
        if (a->tex)
            SDL_DestroyTexture(a->tex);
        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, pixel_format(f->format));
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER, colorspace(f));
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STREAMING);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, f->width);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, f->height);
        a->tex = SDL_CreateTextureWithProperties(a->renderer, props);
        SDL_DestroyProperties(props);
        if (!a->tex) {
            say(a, NOTE_ERROR, NOTE_KEY_CAPTURE, "Cannot show the video: %s", SDL_GetError());
            a->tex_w = a->tex_h = 0;
            return;
        }
        a->tex_format = f->format;
        a->tex_colorspace = f->colorspace;
        a->tex_w = f->width;
        a->tex_h = f->height;
    }
    const uint8_t *y = f->data;
    switch (f->format) {
    case FRAME_NV12:
        SDL_UpdateNVTexture(a->tex, nullptr, y, f->pitch, y + (size_t)f->pitch * (size_t)f->height, f->pitch);
        break;
    case FRAME_IYUV: {
        const uint8_t *u = y + (size_t)f->pitch * (size_t)f->height;
        const uint8_t *v = u + (size_t)(f->pitch / 2) * (size_t)(f->height / 2);
        SDL_UpdateYUVTexture(a->tex, nullptr, y, f->pitch, u, f->pitch / 2, v, f->pitch / 2);
        break;
    }
    default: SDL_UpdateTexture(a->tex, nullptr, f->data, f->pitch); break;
    }
}

static void build_ui(app *a) {
    mu_Context *ctx = ui_context(a->u);
    mu_begin(ctx);
    if (a->st.mode == APP_CONNECT) {
        view_connect(a, ctx);
    } else {
        view_banners(a, ctx);
        if (a->st.toolbar_visible)
            view_toolbar(a, ctx);
    }
    switch (a->st.overlay) {
    case OVERLAY_SETTINGS: view_settings(a, ctx); break;
    case OVERLAY_EXTRA_KEYS: view_extra_keys(a, ctx); break;
    case OVERLAY_INFO: view_info(a, ctx); break;
    case OVERLAY_SHORTCUTS: view_shortcuts(a, ctx); break;
    case OVERLAY_CONFIRM_PASTE:
    case OVERLAY_CONFIRM_POWER: view_confirm(a, ctx); break;
    case OVERLAY_NONE: break;
    }
    notify_draw(ctx, &a->notes, a->st.win_w, a->st.win_h);
    mu_end(ctx);
}

void app_render(app *a) {
    if (!a->dirty)
        return;
    a->dirty = false;
    a->st.now = now_ns();
    SDL_GetRenderOutputSize(a->renderer, &a->st.win_w, &a->st.win_h);

    if (a->cap) {
        const frame *f = capture_take(a->cap);
        if (f)
            upload(a, f);
        capture_get_status(a->cap, &a->st.capture);
        on_capture_change(a);
    }
    if (a->link)
        ch9329_get_status(a->link, &a->st.link);
    if (a->aud)
        audio_get_status(a->aud, &a->st.audio);

    // Views act on clicks while they are built, so the UI is built before anything is drawn.
    build_ui(a);

    if (a->st.mode == APP_CONNECT)
        SDL_SetRenderDrawColor(a->renderer, 20, 20, 20, 255);
    else
        SDL_SetRenderDrawColor(a->renderer, 0, 0, 0, 255);
    SDL_RenderClear(a->renderer);
    if (a->st.mode == APP_SESSION && a->tex) {
        input_rect r = video_rect(a);
        SDL_FRect dst = {r.x, r.y, r.w, r.h};
        SDL_RenderTexture(a->renderer, a->tex, nullptr, &dst);
        if (a->st.capture.state == CAPTURE_LOST || a->st.capture.state == CAPTURE_NO_SIGNAL || !a->cap) {
            SDL_SetRenderDrawBlendMode(a->renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(a->renderer, 0, 0, 0, 160);
            SDL_RenderFillRect(a->renderer, &dst);
        }
    }
    ui_draw(a->u);
    SDL_RenderPresent(a->renderer);
    update_cursor(a);
}

// --- Lifecycle ---------------------------------------------------------------------------

app *app_create(SDL_Window *window, SDL_Renderer *renderer, ui *u, const window_state *ws) {
    app *a = xcalloc(1, sizeof *a);
    a->window = window;
    a->renderer = renderer;
    a->u = u;
    a->running = true;
    a->dirty = true;
    a->ws = *ws;
    a->st.toolbar_pinned = ws->toolbar_pinned;
    a->st.toolbar_offset = a->toolbar_from = a->toolbar_to = 1.0f;
    a->st.connect.card = a->st.connect.port = -1;
    a->usb_switch = -1;
    a->mouse_x = a->mouse_y = -1;

    if (!config_load(&a->cfg)) {
        char path[CONFIG_PATH_LEN * 2] = "config.ini";
        config_path(path, sizeof path);
        say(a, NOTE_ERROR, NOTE_KEY_NONE, "Cannot read %s: %s. Using the defaults.", path, strerror(errno));
    }
    a->st.cfg = &a->cfg;
    a->st.devs = &a->devs;
    a->st.notes = &a->notes;
    copy_str(a->st.host_name, sizeof a->st.host_name, host_name(a->cfg.settings.host_key));
    input_init(&a->in, host_scancode(a->cfg.settings.host_key));
    a->st.fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
    a->st.renderer_name = SDL_GetRendererName(renderer);

    Uint32 base = SDL_RegisterEvents(3);
    a->ev_frame = base;
    a->ev_link = base + 1;
    a->ev_hotplug = base + 2;

    devscan_scan(&a->devs);
    a->watch = devscan_watch_start(on_hotplug_notify, a);
    if (!a->watch)
        say(a, NOTE_ERROR, NOTE_KEY_NONE, "Cannot watch for devices being plugged in: %s", strerror(errno));
    return a;
}

void app_start(app *a) {
    if (a->cfg.settings.auto_start)
        for (int i = 0; i < a->cfg.nsetups; i++)
            if (app_setup_present(a, i)) {
                setup st = a->cfg.setups[i];
                if (start_session(a, st.video, st.serial, st.width, st.height, st.fps))
                    return;
                char err[sizeof a->st.connect.error];
                copy_str(err, sizeof err, a->st.connect.error);
                enter_connect(a);
                copy_str(a->st.connect.error, sizeof a->st.connect.error, err);
                return;
            }
    enter_connect(a);
}

void app_window_state(const app *a, window_state *out) {
    *out = a->ws;
    if (!out->width || !out->height) {
        out->width = DEFAULT_W;
        out->height = DEFAULT_H;
    }
    // Wayland does not let clients know or choose their position.
    out->has_position = strcmp(SDL_GetCurrentVideoDriver(), "wayland") != 0 && a->ws.has_position;
    out->toolbar_pinned = a->st.toolbar_pinned;
}

const app_state *app_get_state(const app *a) {
    return &a->st;
}

void app_destroy(app *a) {
    if (!a)
        return;
    end_session(a);
    close_probe(a);
    devscan_watch_stop(a->watch);
    devscan_free(&a->devs);
    if (a->cursor_hidden)
        SDL_ShowCursor();
    config_free(&a->cfg);
    free(a->pending_paste);
    free(a);
}
