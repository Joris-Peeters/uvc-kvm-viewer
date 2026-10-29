// The capture policy: whether keyboard and mouse go to the target, and whether desktop
// shortcuts go with them. Pure: app.c feeds it events and applies the level with SDL.
#ifndef GRAB_H
#define GRAB_H

#include "config.h"

typedef enum {
    GRAB_RELEASED,  // nothing goes to the target
    GRAB_CAPTURED,  // keyboard and mouse go to the target, desktop shortcuts stay with the host
    GRAB_EXCLUSIVE, // desktop shortcuts go to the target too (keyboard grab)
} grab_level;

typedef struct {
    const settings *s; // read at each call, so setting changes apply at once
    bool session, overlay, focused, relative, fullscreen;
    bool flipped;  // Host+G chose the other level, until fullscreen changes
    bool released; // by the host key
} grab;

void grab_init(grab *g, const settings *s);

// The level the session captures at: from exclusive_capture and the window mode, or the other
// one after Host+G.
grab_level grab_active(const grab *g);

// The level now: the active level, or Released after the host key, without a session, with an
// overlay open, and without focus in relative mode. Without focus no keys arrive anyway, and
// the absolute mouse keeps working from another window.
grab_level grab_get(const grab *g);

// A session starts captured at the active level. Both close the overlay.
void grab_start(grab *g);
void grab_end(grab *g);

// Gaining focus captures again with capture_on_focus on.
void grab_set_focus(grab *g, bool focused);
void grab_set_overlay(grab *g, bool open);
void grab_set_relative(grab *g, bool relative);

// Entering or leaving fullscreen undoes Host+G.
void grab_set_fullscreen(grab *g, bool fullscreen);

// Host+G: switches between Captured and Exclusive, and captures.
void grab_flip(grab *g);

// exclusive_capture changed: undoes Host+G.
void grab_unflip(grab *g);

// The host key pressed and released on its own: releases.
void grab_host(grab *g);

// A button pressed on the video, outside the UI: captures. Returns whether the click goes to
// the target, which it does not when it was the click that captured.
bool grab_click(grab *g);

#endif
