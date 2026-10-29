// Settings and known setups (config.ini), and window state (state.ini), in the XDG
// directories. Text conversion is pure; the load and save functions do the file I/O.
#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>
#include <stdint.h>

#include "inidoc.h"

#define CONFIG_PATH_LEN 256

enum { TOOLBAR_NEVER, TOOLBAR_WINDOWED, TOOLBAR_ALWAYS };
enum { HOST_KEY_RCTRL, HOST_KEY_RALT, HOST_KEY_RGUI, HOST_KEY_MENU };
enum { MOUSE_ABSOLUTE, MOUSE_RELATIVE };
enum { EXCLUSIVE_NEVER, EXCLUSIVE_FULLSCREEN, EXCLUSIVE_ALWAYS };

// Choices are ints holding the enum values above, so the option table can describe them all.
typedef struct {
    bool auto_start;
    bool start_fullscreen;
    int toolbar; // above the video in a window, sliding in at the top edge in fullscreen
    bool notifications;
    int host_key;
    int mouse_mode;
    bool hide_cursor;
    int exclusive_capture; // when desktop shortcuts go to the target too
    bool capture_on_focus;
    int target_layout; // keymap index
    bool audio;
} settings;

typedef enum { OPT_BOOL, OPT_CHOICE } config_option_type;

// One row of the settings table in design.md. The settings overlay is built from these.
typedef struct {
    const char *group;
    const char *key;
    const char *label;
    config_option_type type;
    size_t offset;              // into settings
    const char *const *names;   // OPT_CHOICE: values in the file; nullptr for the keymap list
    const char *const *labels;  // OPT_CHOICE: shown in the overlay
    int count;                  // OPT_CHOICE
} config_option;

extern const config_option config_options[];
extern const int config_noptions;

int config_choice_count(const config_option *opt);
const char *config_choice_name(const config_option *opt, int i);
const char *config_choice_label(const config_option *opt, int i);

bool *config_bool(settings *s, const config_option *opt);
int *config_int(settings *s, const config_option *opt);

// A capture card and serial port pair, with what was used and found last time.
typedef struct {
    char video[CONFIG_PATH_LEN];  // /dev/v4l/by-id/…
    char serial[CONFIG_PATH_LEN]; // /dev/serial/by-id/…
    int width, height, fps;       // 0 if not known
    int detected_baud;            // 0 = not found yet
    int64_t last_used;            // seconds since the epoch
    inidoc_section extra;         // keys the app does not know, kept on save
} setup;

typedef struct {
    settings settings;
    setup *setups; // most recently used first
    int nsetups;
    inidoc doc;    // the file as read: other sections and keys are written back from here
} config;

void settings_defaults(settings *s);

// Parses config.ini text. Bad values keep their defaults.
void config_from_text(config *c, const char *text);

// Returns config.ini text; the caller frees it.
char *config_to_text(config *c);

void config_free(config *c);

setup *config_find_setup(config *c, const char *video, const char *serial);

// Finds or adds the setup for this pair, sets its last_used and moves it to the front.
setup *config_touch_setup(config *c, const char *video, const char *serial, int64_t now);

void config_remove_setup(config *c, int index);

// Loads $XDG_CONFIG_HOME/uvc-kvm-viewer/config.ini. A missing file gives the defaults and is
// not an error. Returns false with errno set if the file cannot be read.
bool config_load(config *c);

// Writes config.ini atomically. Returns false with errno set.
bool config_save(config *c);

// Path of config.ini, for messages.
bool config_path(char *buf, size_t n);

typedef struct {
    int width, height; // 0 if not known
    int x, y;
    bool has_position; // x and y are only known on X11
} window_state;

void state_from_text(window_state *st, const char *text);
char *state_to_text(const window_state *st);

// $XDG_STATE_HOME/uvc-kvm-viewer/state.ini.
bool state_load(window_state *st);
bool state_save(const window_state *st);

#endif
