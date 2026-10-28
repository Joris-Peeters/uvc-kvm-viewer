// The app state machine. Owns the devices, the settings and the session state, and carries
// out actions. Views read app_state and call the functions below; they never touch devices.
#ifndef APP_H
#define APP_H

#include <SDL3/SDL.h>

#include "actions.h"
#include "audio.h"
#include "capture.h"
#include "ch9329.h"
#include "config.h"
#include "devscan.h"
#include "notify.h"
#include "ui.h"

typedef enum { APP_CONNECT, APP_SESSION } app_mode;

typedef enum {
    OVERLAY_NONE,
    OVERLAY_SETTINGS,
    OVERLAY_EXTRA_KEYS,
    OVERLAY_INFO,
    OVERLAY_SHORTCUTS,
    OVERLAY_CONFIRM_PASTE,
    OVERLAY_CONFIRM_POWER,
} overlay;

#define APP_MAX_SIZES 64
#define APP_MAX_RATES 32

// The connect panel's choices.
typedef struct {
    int card, port; // indexes into devs, -1 for none
    format_size sizes[APP_MAX_SIZES];
    int nsizes, size;
    int rates[APP_MAX_RATES];
    int nrates, rate;
    format_choice choice;
    bool choice_ok;
    // What the probe of the chosen port found, for the line under its dropdown.
    bool probing;
    ch9329_status probe;
    char error[256]; // why the last connect failed
} connect_state;

typedef struct app_state {
    app_mode mode;
    overlay overlay;
    const config *cfg;
    const devscan_result *devs;
    connect_state connect;
    char host_name[16]; // "RCtrl"
    const char *renderer_name;

    // Session.
    const setup *setup;
    char setup_label[160];
    const devscan_card *card; // nullptr while it is unplugged
    const devscan_port *port;
    bool have_capture;
    capture_status capture;
    bool have_link;
    ch9329_status link;
    bool link_was_ok;     // the link worked once this session: silence now means it was lost
    char link_error[160]; // why the serial port could not be opened
    bool have_audio;
    audio_status audio;
    char audio_error[160];
    int mouse_mode;          // MOUSE_ABSOLUTE or MOUSE_RELATIVE
    bool mouse_captured;     // relative mode, pointer captured
    bool fullscreen;
    bool toolbar_visible;    // the toolbar is on, and on screen or sliding in
    float toolbar_offset;    // 0 shown, 1 hidden above the window
    bool toolbar_pinned;
    bool pasting;
    int paste_done, paste_total;
    int paste_pending_chars; // the text waiting for confirmation
    const notify_queue *notes;
    int64_t now;
    int win_w, win_h; // render output size in pixels
} app_state;

typedef struct app app;

// Loads the config and starts watching for devices. ws is the state the window was created
// with.
app *app_create(SDL_Window *window, SDL_Renderer *renderer, ui *u, const window_state *ws);
void app_destroy(app *a);

// Auto-starts the last setup if it is present, or shows the connect panel.
void app_start(app *a);

void app_handle_event(app *a, const SDL_Event *e);

// Timers: animations, notifications, paste. Call after handling events.
void app_tick(app *a);

bool app_running(const app *a);

// Milliseconds until app_tick has work again, -1 for none.
int app_timeout_ms(const app *a);

// Builds the UI and draws the frame, if anything changed.
void app_render(app *a);

// Window state to save.
void app_window_state(const app *a, window_state *out);

const app_state *app_get_state(const app *a);

// --- Called by views ---------------------------------------------------------------------

void app_do(app *a, action_id id);
bool app_can(const app *a, action_id id);

void app_close_overlay(app *a);

void app_select_card(app *a, int card);
void app_select_port(app *a, int port);
void app_select_size(app *a, int size);
void app_select_rate(app *a, int rate);
void app_connect_selected(app *a);
void app_connect_setup(app *a, int index);
void app_delete_setup(app *a, int index);

// Known setups: whether both devices are plugged in, and the label from their product names.
bool app_setup_present(const app *a, int index);
void app_setup_label(const app *a, int index, char *buf, size_t n);

// A setting in a->cfg changed through the settings overlay: apply it and save.
void app_set_bool(app *a, const config_option *opt, bool value);
void app_set_int(app *a, const config_option *opt, int value);

void app_send_tap(app *a, ch9329_mod mods, uint8_t usage);
void app_send_consumer(app *a, ch9329_consumer key);
void app_send_system(app *a, ch9329_system key);

// Asks before sending Power to the target.
void app_ask_power(app *a);

// Answers the open confirmation overlay.
void app_confirm(app *a, bool yes);
void app_toggle_pin(app *a);
void app_set_clipboard(app *a, const char *text);

#endif
