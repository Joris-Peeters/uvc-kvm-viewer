#include "grab.h"

void grab_init(grab *g, const settings *s) {
    *g = (grab){.s = s, .focused = true};
}

grab_level grab_active(const grab *g) {
    int mode = g->s->exclusive_capture;
    bool exclusive = mode == EXCLUSIVE_ALWAYS || (mode == EXCLUSIVE_FULLSCREEN && g->fullscreen);
    return exclusive != g->flipped ? GRAB_EXCLUSIVE : GRAB_CAPTURED;
}

grab_level grab_get(const grab *g) {
    if (!g->session || g->overlay || g->released || (!g->focused && g->relative))
        return GRAB_RELEASED;
    return grab_active(g);
}

void grab_start(grab *g) {
    g->session = true;
    g->overlay = false;
    g->flipped = false;
    g->released = false;
}

void grab_end(grab *g) {
    g->session = false;
    g->overlay = false;
}

void grab_set_focus(grab *g, bool focused) {
    g->focused = focused;
    if (focused && g->s->capture_on_focus)
        g->released = false;
}

void grab_set_overlay(grab *g, bool open) {
    g->overlay = open;
}

void grab_set_relative(grab *g, bool relative) {
    g->relative = relative;
}

void grab_set_fullscreen(grab *g, bool fullscreen) {
    if (fullscreen != g->fullscreen)
        g->flipped = false;
    g->fullscreen = fullscreen;
}

void grab_flip(grab *g) {
    g->flipped = !g->flipped;
    g->released = false;
}

void grab_unflip(grab *g) {
    g->flipped = false;
}

void grab_host(grab *g) {
    if (grab_get(g) != GRAB_RELEASED)
        g->released = true;
}

bool grab_click(grab *g) {
    bool captured = grab_get(g) != GRAB_RELEASED;
    g->released = false;
    return captured;
}
