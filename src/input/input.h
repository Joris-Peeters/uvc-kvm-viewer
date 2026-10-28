// SDL keyboard and mouse events to the target: host key handling, HID usages, and absolute or
// relative mouse inside the video rectangle. The routing and mapping functions are pure.
#ifndef INPUT_H
#define INPUT_H

#include <SDL3/SDL.h>

#include "ch9329.h"

typedef struct {
    float x, y, w, h;
} input_rect;

// The video scaled to fit the window with its aspect ratio kept, centred.
input_rect input_video_rect(float win_w, float win_h, int video_w, int video_h);

// Maps a point inside the video to the target's 0..4095 range on each axis. Returns false
// outside the video, where nothing is sent.
bool input_map_abs(input_rect video, float px, float py, int *x, int *y);

typedef enum {
    KEY_TO_TARGET,  // send it
    KEY_TO_UI,      // an overlay has the keyboard
    KEY_SHORTCUT,   // a key pressed with the host key held: look up the action
    KEY_HOST_ALONE, // the host key was pressed and released on its own
    KEY_SWALLOW,    // drop it
} key_route;

typedef struct {
    SDL_Scancode host;
    bool host_down;
    bool host_used;       // another key was pressed while the host key was down
    uint8_t swallowed[64]; // keys whose press was not sent, so their release is not sent either
    float wheel_acc;
    float rel_x_acc, rel_y_acc;
    ch9329_button buttons;
} input_state;

void input_init(input_state *s, SDL_Scancode host);

// Forgets held keys and the host key, for focus loss and mode changes.
void input_reset(input_state *s);

// Decides where a key event goes. Repeats never reach the target, which repeats on its own.
key_route input_route_key(input_state *s, SDL_Scancode sc, bool down, bool repeat, bool ui_keyboard);

// Makes the release of this key be dropped, after its press was used for something else.
void input_swallow(input_state *s, SDL_Scancode sc);

// Sends a key routed to the target. SDL scancodes are HID keyboard usages.
void input_send_key(ch9329 *dev, SDL_Scancode sc, bool down);

// The CH9329 button bit of an SDL mouse button, 0 if it has none.
ch9329_button input_button(Uint8 sdl_button);

void input_send_button(input_state *s, ch9329 *dev, Uint8 sdl_button, bool down);

// Sends relative motion, keeping the fractions of high-resolution mice for the next event.
void input_send_motion(input_state *s, ch9329 *dev, float dx, float dy);

// Sends wheel steps; fractional steps from smooth-scrolling devices add up.
void input_send_wheel(input_state *s, ch9329 *dev, float y);

#endif
