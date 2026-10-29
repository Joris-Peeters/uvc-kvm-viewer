// The action table: every user command, with its label, shortcut and availability. Shortcut
// handling, the toolbar and the shortcut list all read it, so they cannot disagree.
#ifndef ACTIONS_H
#define ACTIONS_H

#include <SDL3/SDL.h>

struct app_state;

typedef enum {
    ACTION_FULLSCREEN,
    ACTION_PASTE,
    ACTION_MOUSE_MODE,
    ACTION_GRAB,
    ACTION_CTRL_ALT_DEL,
    ACTION_EXTRA_KEYS,
    ACTION_USB_SWITCH,
    ACTION_TOOLBAR,
    ACTION_SETTINGS,
    ACTION_INFO,
    ACTION_SHORTCUTS,
    ACTION_DISCONNECT,
    ACTION_QUIT,
    ACTION_COUNT
} action_id;

typedef struct {
    action_id id;
    const char *label;       // short, for buttons
    const char *description; // for the shortcut list and tooltips
    SDL_Keycode key;         // pressed together with the host key
    bool (*available)(const struct app_state *s);
} action;

// In action_id order, which is also the order of the shortcut list.
extern const action actions[ACTION_COUNT];

// Rows of the shortcut list that are not actions. "%s" in keys is the host key's name.
typedef struct {
    const char *keys;
    const char *description;
} action_note;

extern const action_note action_notes[];
extern const int action_nnotes;

// The action for a key pressed with the host key, or nullptr.
const action *actions_find_key(SDL_Keycode key);

// "RCtrl+F".
void actions_shortcut(const action *a, const char *host_name, char *buf, size_t n);

#endif
