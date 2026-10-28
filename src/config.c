#define _DEFAULT_SOURCE // timegm
#include "config.h"

#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "keymap.h"
#include "util.h"

#define APP_DIR "uvc-kvm-viewer"

static const char *const bool_names[] = {"false", "true"};
static const char *const toolbar_names[] = {"shown", "auto", "off"};
static const char *const toolbar_labels[] = {"Always shown", "At the top edge", "Off"};
static const char *const host_names[] = {"rctrl", "ralt", "rgui", "menu"};
static const char *const host_labels[] = {"Right Ctrl", "Right Alt", "Right Super", "Menu"};
static const char *const mouse_names[] = {"absolute", "relative"};
static const char *const mouse_labels[] = {"Absolute", "Relative"};
static const char *const grab_names[] = {"never", "fullscreen", "always"};
static const char *const grab_labels[] = {"Never", "In fullscreen", "Always"};

#define BOOL(g, k, l) {g, #k, l, OPT_BOOL, offsetof(settings, k), bool_names, nullptr, 2, 0, 0}
#define CHOICE(g, k, l, n, ls) {g, #k, l, OPT_CHOICE, offsetof(settings, k), n, ls, COUNT(n), 0, 0}

const config_option config_options[] = {
    BOOL("General", auto_start, "Connect to the last setup at startup"),
    BOOL("General", start_fullscreen, "Go fullscreen when a session starts"),
    CHOICE("General", toolbar, "Toolbar", toolbar_names, toolbar_labels),
    BOOL("General", notifications, "Show notifications"),
    CHOICE("Input", host_key, "Host key", host_names, host_labels),
    CHOICE("Input", mouse_mode, "Mouse mode", mouse_names, mouse_labels),
    BOOL("Input", hide_cursor, "Hide the cursor over the video (absolute mode)"),
    CHOICE("Input", system_shortcuts, "Send Super, Alt+Tab and similar", grab_names, grab_labels),
    {"Input", "target_layout", "Target keyboard layout", OPT_CHOICE, offsetof(settings, target_layout), nullptr,
     nullptr, 0, 0, 0},
    {"Paste", "paste_confirm_above", "Confirm pastes longer than", OPT_INT, offsetof(settings, paste_confirm_above),
     nullptr, nullptr, 0, 0, 10000000},
    BOOL("Audio", audio, "Play the capture card's audio"),
};
const int config_noptions = COUNT(config_options);

int config_choice_count(const config_option *opt) {
    return opt->names ? opt->count : keymap_count();
}

const char *config_choice_name(const config_option *opt, int i) {
    if (!opt->names)
        return keymap_name(i);
    return i >= 0 && i < opt->count ? opt->names[i] : "";
}

const char *config_choice_label(const config_option *opt, int i) {
    if (!opt->names)
        return keymap_label(i);
    if (!opt->labels)
        return config_choice_name(opt, i);
    return i >= 0 && i < opt->count ? opt->labels[i] : "";
}

bool *config_bool(settings *s, const config_option *opt) {
    return (bool *)((char *)s + opt->offset);
}

int *config_int(settings *s, const config_option *opt) {
    return (int *)((char *)s + opt->offset);
}

void settings_defaults(settings *s) {
    *s = (settings){
        .auto_start = false,
        .start_fullscreen = false,
        .toolbar = TOOLBAR_AUTO,
        .notifications = true,
        .host_key = HOST_KEY_RCTRL,
        .mouse_mode = MOUSE_ABSOLUTE,
        .hide_cursor = true,
        .system_shortcuts = GRAB_FULLSCREEN,
        .target_layout = keymap_find("us"),
        .paste_confirm_above = 1000,
        .audio = true,
    };
}

// --- Values ------------------------------------------------------------------------------

static bool parse_int(const char *s, int min, int max, int *out) {
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno || end == s || *end || v < min || v > max)
        return false;
    *out = (int)v;
    return true;
}

static bool parse_bool(const char *s, bool *out) {
    if (!strcmp(s, "true") || !strcmp(s, "yes") || !strcmp(s, "on") || !strcmp(s, "1"))
        *out = true;
    else if (!strcmp(s, "false") || !strcmp(s, "no") || !strcmp(s, "off") || !strcmp(s, "0"))
        *out = false;
    else
        return false;
    return true;
}

static bool parse_time(const char *s, int64_t *out) {
    struct tm tm = {0};
    char z = 0;
    if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%c", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min,
               &tm.tm_sec, &z) != 7 ||
        z != 'Z')
        return false;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    *out = (int64_t)timegm(&tm);
    return true;
}

static void format_time(int64_t t, char *buf, size_t n) {
    time_t tt = (time_t)t;
    struct tm tm;
    gmtime_r(&tt, &tm);
    strftime(buf, n, "%Y-%m-%dT%H:%M:%SZ", &tm);
}

static void settings_from_section(settings *s, const inidoc_section *sec) {
    for (int i = 0; i < config_noptions; i++) {
        const config_option *opt = &config_options[i];
        const char *v = inidoc_get(sec, opt->key);
        if (!v)
            continue;
        switch (opt->type) {
        case OPT_BOOL: parse_bool(v, config_bool(s, opt)); break;
        case OPT_INT: parse_int(v, opt->min, opt->max, config_int(s, opt)); break;
        case OPT_CHOICE:
            for (int c = 0; c < config_choice_count(opt); c++)
                if (!strcmp(v, config_choice_name(opt, c)))
                    *config_int(s, opt) = c;
            break;
        }
    }
}

static void settings_to_section(settings *s, inidoc_section *sec) {
    char buf[32];
    for (int i = 0; i < config_noptions; i++) {
        const config_option *opt = &config_options[i];
        switch (opt->type) {
        case OPT_BOOL: inidoc_set(sec, opt->key, *config_bool(s, opt) ? "true" : "false"); break;
        case OPT_INT:
            snprintf(buf, sizeof buf, "%d", *config_int(s, opt));
            inidoc_set(sec, opt->key, buf);
            break;
        case OPT_CHOICE: inidoc_set(sec, opt->key, config_choice_name(opt, *config_int(s, opt))); break;
        }
    }
}

// --- Setups ------------------------------------------------------------------------------

static const char *const setup_keys[] = {"video", "serial", "width", "height", "fps", "baud", "detected_baud",
                                         "last_used"};

static bool is_setup_section(const char *name) {
    return !strcmp(name, "setup") || !strncmp(name, "setup.", 6);
}

static bool setup_from_section(setup *st, const inidoc_section *sec) {
    *st = (setup){0};
    const char *v;
    if (!(v = inidoc_get(sec, "video")) || !copy_str(st->video, sizeof st->video, v))
        return false;
    if (!(v = inidoc_get(sec, "serial")) || !copy_str(st->serial, sizeof st->serial, v))
        return false;
    if ((v = inidoc_get(sec, "width")))
        parse_int(v, 1, 16384, &st->width);
    if ((v = inidoc_get(sec, "height")))
        parse_int(v, 1, 16384, &st->height);
    if ((v = inidoc_get(sec, "fps")))
        parse_int(v, 1, 1000, &st->fps);
    if ((v = inidoc_get(sec, "baud")) && strcmp(v, "auto") != 0)
        parse_int(v, 1200, 115200, &st->baud);
    if ((v = inidoc_get(sec, "detected_baud")))
        parse_int(v, 1200, 115200, &st->detected_baud);
    if ((v = inidoc_get(sec, "last_used")))
        parse_time(v, &st->last_used);

    st->extra.name = xstrdup("");
    for (int i = 0; i < sec->count; i++) {
        bool known = false;
        for (int k = 0; k < COUNT(setup_keys) && !known; k++)
            known = !strcmp(sec->entries[i].key, setup_keys[k]);
        if (!known)
            inidoc_set(&st->extra, sec->entries[i].key, sec->entries[i].value);
    }
    return true;
}

static void setup_to_section(const setup *st, inidoc_section *sec) {
    char buf[32];
    inidoc_set(sec, "video", st->video);
    inidoc_set(sec, "serial", st->serial);
    if (st->width && st->height && st->fps) {
        snprintf(buf, sizeof buf, "%d", st->width);
        inidoc_set(sec, "width", buf);
        snprintf(buf, sizeof buf, "%d", st->height);
        inidoc_set(sec, "height", buf);
        snprintf(buf, sizeof buf, "%d", st->fps);
        inidoc_set(sec, "fps", buf);
    }
    if (st->baud)
        snprintf(buf, sizeof buf, "%d", st->baud);
    else
        copy_str(buf, sizeof buf, "auto");
    inidoc_set(sec, "baud", buf);
    if (st->detected_baud) {
        snprintf(buf, sizeof buf, "%d", st->detected_baud);
        inidoc_set(sec, "detected_baud", buf);
    }
    if (st->last_used) {
        format_time(st->last_used, buf, sizeof buf);
        inidoc_set(sec, "last_used", buf);
    }
    for (int i = 0; i < st->extra.count; i++)
        inidoc_set(sec, st->extra.entries[i].key, st->extra.entries[i].value);
}

static void sort_setups(config *c) {
    // Insertion sort, stable: most recent first.
    for (int i = 1; i < c->nsetups; i++) {
        setup tmp = c->setups[i];
        int j = i;
        while (j > 0 && c->setups[j - 1].last_used < tmp.last_used) {
            c->setups[j] = c->setups[j - 1];
            j--;
        }
        c->setups[j] = tmp;
    }
}

// --- Config ------------------------------------------------------------------------------

void config_from_text(config *c, const char *text) {
    *c = (config){0};
    settings_defaults(&c->settings);
    inidoc_parse(&c->doc, text);
    inidoc_section *s = inidoc_find(&c->doc, "settings");
    if (s)
        settings_from_section(&c->settings, s);
    for (int i = 0; i < c->doc.count; i++) {
        if (!is_setup_section(c->doc.sections[i].name))
            continue;
        setup st;
        if (!setup_from_section(&st, &c->doc.sections[i]) || config_find_setup(c, st.video, st.serial)) {
            inidoc_section_free(&st.extra);
            continue;
        }
        c->setups = xrealloc(c->setups, (size_t)(c->nsetups + 1) * sizeof *c->setups);
        c->setups[c->nsetups++] = st;
    }
    sort_setups(c);
}

char *config_to_text(config *c) {
    inidoc *doc = &c->doc;
    if (!inidoc_find(doc, "settings")) {
        // New sections go at the end; move this one to the front, where people look first.
        inidoc_add(doc, "settings");
        inidoc_section s = doc->sections[doc->count - 1];
        memmove(&doc->sections[1], &doc->sections[0], (size_t)(doc->count - 1) * sizeof s);
        doc->sections[0] = s;
    }
    settings_to_section(&c->settings, inidoc_find(doc, "settings"));

    for (int i = doc->count - 1; i >= 0; i--)
        if (is_setup_section(doc->sections[i].name))
            inidoc_remove(doc, i);
    for (int i = 0; i < c->nsetups; i++) {
        char name[32];
        snprintf(name, sizeof name, "setup.%d", i + 1);
        setup_to_section(&c->setups[i], inidoc_add(doc, name));
    }
    return inidoc_serialize(doc);
}

void config_free(config *c) {
    for (int i = 0; i < c->nsetups; i++)
        inidoc_section_free(&c->setups[i].extra);
    free(c->setups);
    inidoc_free(&c->doc);
    *c = (config){0};
}

setup *config_find_setup(config *c, const char *video, const char *serial) {
    for (int i = 0; i < c->nsetups; i++)
        if (!strcmp(c->setups[i].video, video) && !strcmp(c->setups[i].serial, serial))
            return &c->setups[i];
    return nullptr;
}

setup *config_touch_setup(config *c, const char *video, const char *serial, int64_t now) {
    setup *st = config_find_setup(c, video, serial);
    if (!st) {
        c->setups = xrealloc(c->setups, (size_t)(c->nsetups + 1) * sizeof *c->setups);
        st = &c->setups[c->nsetups++];
        *st = (setup){.extra.name = xstrdup("")};
        copy_str(st->video, sizeof st->video, video);
        copy_str(st->serial, sizeof st->serial, serial);
    }
    st->last_used = now;
    sort_setups(c);
    return config_find_setup(c, video, serial);
}

void config_remove_setup(config *c, int index) {
    inidoc_section_free(&c->setups[index].extra);
    memmove(&c->setups[index], &c->setups[index + 1], (size_t)(c->nsetups - index - 1) * sizeof *c->setups);
    c->nsetups--;
}

// --- Files -------------------------------------------------------------------------------

// $<env>/uvc-kvm-viewer, or ~/<fallback>/uvc-kvm-viewer. Relative XDG paths are ignored, as
// the spec says.
static bool xdg_dir(const char *env, const char *fallback, char *buf, size_t n) {
    const char *base = getenv(env);
    if (base && base[0] == '/')
        return snprintf(buf, n, "%s/" APP_DIR, base) < (int)n;
    const char *home = getenv("HOME");
    if (!home || !*home) {
        struct passwd *pw = getpwuid(getuid());
        home = pw ? pw->pw_dir : nullptr;
    }
    if (!home) {
        errno = ENOENT;
        return false;
    }
    return snprintf(buf, n, "%s/%s/" APP_DIR, home, fallback) < (int)n;
}

static bool mkdir_p(const char *dir) {
    char path[CONFIG_PATH_LEN * 2];
    if (!copy_str(path, sizeof path, dir)) {
        errno = ENAMETOOLONG;
        return false;
    }
    for (char *p = path + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(path, 0755) < 0 && errno != EEXIST)
            return false;
        *p = '/';
    }
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

// Reads a whole file. Returns nullptr with errno set; ENOENT if it does not exist.
static char *read_file(const char *path) {
    FILE *f = fopen(path, "re");
    if (!f)
        return nullptr;
    size_t len = 0, cap = 4096;
    char *buf = xmalloc(cap);
    size_t r;
    while ((r = fread(buf + len, 1, cap - len - 1, f)) > 0) {
        len += r;
        if (cap - len - 1 == 0)
            buf = xrealloc(buf, cap *= 2);
    }
    int err = ferror(f) ? EIO : 0;
    fclose(f);
    if (err) {
        free(buf);
        errno = err;
        return nullptr;
    }
    buf[len] = '\0';
    return buf;
}

// Writes path.tmp, then renames it over path, so a crash never leaves half a file.
static bool write_file(const char *dir, const char *name, const char *text) {
    char path[CONFIG_PATH_LEN * 2], tmp[CONFIG_PATH_LEN * 2 + 8];
    if (snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path) {
        errno = ENAMETOOLONG;
        return false;
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (!mkdir_p(dir))
        return false;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0)
        return false;
    size_t len = strlen(text), done = 0;
    while (done < len) {
        ssize_t w = write(fd, text + done, len - done);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            int err = errno;
            close(fd);
            unlink(tmp);
            errno = err;
            return false;
        }
        done += (size_t)w;
    }
    if (fsync(fd) < 0 || close(fd) < 0 || rename(tmp, path) < 0) {
        int err = errno;
        unlink(tmp);
        errno = err;
        return false;
    }
    return true;
}

static char *load(const char *env, const char *fallback, const char *name, bool *ok) {
    char dir[CONFIG_PATH_LEN], path[CONFIG_PATH_LEN * 2];
    *ok = false;
    if (!xdg_dir(env, fallback, dir, sizeof dir))
        return nullptr;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    char *text = read_file(path);
    *ok = text || errno == ENOENT;
    return text;
}

bool config_path(char *buf, size_t n) {
    char dir[CONFIG_PATH_LEN];
    return xdg_dir("XDG_CONFIG_HOME", ".config", dir, sizeof dir) && snprintf(buf, n, "%s/config.ini", dir) < (int)n;
}

bool config_load(config *c) {
    bool ok;
    char *text = load("XDG_CONFIG_HOME", ".config", "config.ini", &ok);
    config_from_text(c, text ? text : "");
    free(text);
    return ok;
}

bool config_save(config *c) {
    char dir[CONFIG_PATH_LEN];
    if (!xdg_dir("XDG_CONFIG_HOME", ".config", dir, sizeof dir))
        return false;
    char *text = config_to_text(c);
    bool ok = write_file(dir, "config.ini", text);
    free(text);
    return ok;
}

// --- Window state ------------------------------------------------------------------------

void state_from_text(window_state *st, const char *text) {
    *st = (window_state){0};
    inidoc doc = {0};
    inidoc_parse(&doc, text);
    inidoc_section *s = inidoc_find(&doc, "window");
    const char *v;
    if (s) {
        if ((v = inidoc_get(s, "width")))
            parse_int(v, 1, 65535, &st->width);
        if ((v = inidoc_get(s, "height")))
            parse_int(v, 1, 65535, &st->height);
        const char *x = inidoc_get(s, "x"), *y = inidoc_get(s, "y");
        st->has_position = x && y && parse_int(x, -65535, 65535, &st->x) && parse_int(y, -65535, 65535, &st->y);
    }
    if ((s = inidoc_find(&doc, "toolbar")) && (v = inidoc_get(s, "pinned")))
        parse_bool(v, &st->toolbar_pinned);
    inidoc_free(&doc);
}

char *state_to_text(const window_state *st) {
    inidoc doc = {0};
    char buf[32];
    inidoc_section *s = inidoc_add(&doc, "window");
    if (st->width && st->height) {
        snprintf(buf, sizeof buf, "%d", st->width);
        inidoc_set(s, "width", buf);
        snprintf(buf, sizeof buf, "%d", st->height);
        inidoc_set(s, "height", buf);
    }
    if (st->has_position) {
        snprintf(buf, sizeof buf, "%d", st->x);
        inidoc_set(s, "x", buf);
        snprintf(buf, sizeof buf, "%d", st->y);
        inidoc_set(s, "y", buf);
    }
    s = inidoc_add(&doc, "toolbar");
    inidoc_set(s, "pinned", st->toolbar_pinned ? "true" : "false");
    char *text = inidoc_serialize(&doc);
    inidoc_free(&doc);
    return text;
}

bool state_load(window_state *st) {
    bool ok;
    char *text = load("XDG_STATE_HOME", ".local/state", "state.ini", &ok);
    state_from_text(st, text ? text : "");
    free(text);
    return ok;
}

bool state_save(const window_state *st) {
    char dir[CONFIG_PATH_LEN];
    if (!xdg_dir("XDG_STATE_HOME", ".local/state", dir, sizeof dir))
        return false;
    char *text = state_to_text(st);
    bool ok = write_file(dir, "state.ini", text);
    free(text);
    return ok;
}
