#include "input.h"

#include <math.h>
#include <string.h>

input_rect input_video_rect(float win_w, float win_h, int video_w, int video_h) {
    if (video_w <= 0 || video_h <= 0 || win_w <= 0 || win_h <= 0)
        return (input_rect){0, 0, win_w, win_h};
    float scale = fminf(win_w / (float)video_w, win_h / (float)video_h);
    // Whole pixels, so the edges of the video are sharp and the mapping below is exact.
    float w = roundf((float)video_w * scale), h = roundf((float)video_h * scale);
    return (input_rect){floorf((win_w - w) / 2), floorf((win_h - h) / 2), w, h};
}

bool input_map_abs(input_rect r, float px, float py, int *x, int *y) {
    if (r.w < 1 || r.h < 1 || px < r.x || py < r.y || px >= r.x + r.w || py >= r.y + r.h)
        return false;
    // Pixel centres: the first pixel maps to 0 and the last to 4095.
    float fx = r.w > 1 ? (px - r.x) / (r.w - 1) : 0, fy = r.h > 1 ? (py - r.y) / (r.h - 1) : 0;
    *x = (int)lroundf(fminf(fx, 1.0f) * 4095);
    *y = (int)lroundf(fminf(fy, 1.0f) * 4095);
    return true;
}

void input_init(input_state *s, SDL_Scancode host) {
    *s = (input_state){.host = host};
}

void input_reset(input_state *s) {
    input_init(s, s->host);
}

static bool is_swallowed(const input_state *s, SDL_Scancode sc) {
    return sc < 512 && s->swallowed[sc / 8] & 1 << sc % 8;
}

void input_swallow(input_state *s, SDL_Scancode sc) {
    if (sc < 512)
        s->swallowed[sc / 8] |= (uint8_t)(1 << sc % 8);
}

static void unswallow(input_state *s, SDL_Scancode sc) {
    if (sc < 512)
        s->swallowed[sc / 8] &= (uint8_t)~(1 << sc % 8);
}

key_route input_route_key(input_state *s, SDL_Scancode sc, bool down, bool repeat, bool ui_keyboard) {
    if (sc == s->host) {
        if (down) {
            if (!repeat) {
                s->host_down = true;
                s->host_used = false;
            }
            return KEY_SWALLOW;
        }
        bool alone = s->host_down && !s->host_used;
        s->host_down = false;
        return alone ? KEY_HOST_ALONE : KEY_SWALLOW;
    }
    if (!down && is_swallowed(s, sc)) {
        unswallow(s, sc);
        return KEY_SWALLOW;
    }
    if (down && s->host_down) {
        s->host_used = true;
        input_swallow(s, sc);
        return repeat ? KEY_SWALLOW : KEY_SHORTCUT;
    }
    if (ui_keyboard)
        return KEY_TO_UI;
    if (repeat)
        return KEY_SWALLOW;
    return KEY_TO_TARGET;
}

void input_send_key(ch9329 *dev, SDL_Scancode sc, bool down) {
    if (dev && sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_RGUI)
        ch9329_key(dev, (uint8_t)sc, down);
}

ch9329_button input_button(Uint8 b) {
    switch (b) {
    case SDL_BUTTON_LEFT: return CH9329_BUTTON_LEFT;
    case SDL_BUTTON_RIGHT: return CH9329_BUTTON_RIGHT;
    case SDL_BUTTON_MIDDLE: return CH9329_BUTTON_MIDDLE;
    case SDL_BUTTON_X1: return CH9329_BUTTON_BACK;
    case SDL_BUTTON_X2: return CH9329_BUTTON_FORWARD;
    default: return 0;
    }
}

void input_send_button(input_state *s, ch9329 *dev, Uint8 sdl_button, bool down) {
    ch9329_button bit = input_button(sdl_button);
    if (!bit)
        return;
    s->buttons = down ? s->buttons | bit : s->buttons & ~bit;
    if (dev)
        ch9329_mouse_buttons(dev, s->buttons);
}

// Takes the whole steps out of an accumulator.
static int whole(float *acc, float add) {
    *acc += add;
    float steps = truncf(*acc);
    *acc -= steps;
    return (int)steps;
}

void input_send_motion(input_state *s, ch9329 *dev, float dx, float dy) {
    int x = whole(&s->rel_x_acc, dx), y = whole(&s->rel_y_acc, dy);
    if (dev && (x || y))
        ch9329_mouse_move_rel(dev, x, y);
}

void input_send_wheel(input_state *s, ch9329 *dev, float y) {
    int steps = whole(&s->wheel_acc, y);
    if (dev && steps)
        ch9329_mouse_wheel(dev, steps);
}
