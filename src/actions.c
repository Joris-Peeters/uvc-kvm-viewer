#include "actions.h"

#include "app.h"
#include "util.h"

static bool always(const app_state *s) {
    (void)s;
    return true;
}

static bool in_session(const app_state *s) {
    return s->mode == APP_SESSION;
}

// The target must be able to receive keys.
static bool link_ok(const app_state *s) {
    return in_session(s) && s->link.link == CH9329_LINK_OK;
}

static bool usb_switch(const app_state *s) {
    return link_ok(s) && s->link.variant == CH9329_VARIANT_CH32V208;
}

const action actions[ACTION_COUNT] = {
    {ACTION_FULLSCREEN, "Fullscreen", "Toggle fullscreen", SDLK_F, always},
    {ACTION_PASTE, "Paste", "Paste the clipboard as keystrokes", SDLK_V, link_ok},
    {ACTION_MOUSE_MODE, "Mouse", "Switch between absolute and relative mouse", SDLK_M, in_session},
    {ACTION_GRAB, "Exclusive", "Switch between captured and exclusive capture", SDLK_G, in_session},
    {ACTION_CTRL_ALT_DEL, "Ctrl+Alt+Del", "Send Ctrl+Alt+Del", SDLK_DELETE, link_ok},
    {ACTION_EXTRA_KEYS, "Keys", "Extra keys", SDLK_K, in_session},
    {ACTION_USB_SWITCH, "USB", "USB-A switch (CH32V208 devices only)", SDLK_U, usb_switch},
    {ACTION_TOOLBAR, "Toolbar", "Toggle the toolbar", SDLK_T, in_session},
    {ACTION_SETTINGS, "Settings", "Settings", SDLK_COMMA, always},
    {ACTION_INFO, "Info", "Info", SDLK_I, in_session},
    {ACTION_SHORTCUTS, "Shortcuts", "List all shortcuts", SDLK_SLASH, always},
    {ACTION_DISCONNECT, "Disconnect", "Disconnect, back to the connect panel", SDLK_D, in_session},
    {ACTION_QUIT, "Quit", "Quit", SDLK_Q, always},
};

const action_note action_notes[] = {
    {"%s (alone)", "Release capture"},
    {"Esc", "Close the open overlay"},
    {"Any key during paste", "Cancel the paste"},
};
const int action_nnotes = COUNT(action_notes);

const action *actions_find_key(SDL_Keycode key) {
    for (int i = 0; i < ACTION_COUNT; i++)
        if (actions[i].key == key)
            return &actions[i];
    return nullptr;
}

void actions_shortcut(const action *a, const char *host_name, char *buf, size_t n) {
    SDL_snprintf(buf, n, "%s+%s", host_name, SDL_GetKeyName(a->key));
}
