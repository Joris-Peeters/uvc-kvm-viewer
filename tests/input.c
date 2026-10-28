#include "input.h"

#include "test.h"

static void test_mapping(void) {
    // 16:9 video in a 4:3 window: bars at the top and bottom.
    input_rect r = input_video_rect(1600, 1200, 1920, 1080);
    CHECK(r.x == 0 && r.w == 1600 && r.h == 900 && r.y == 150);
    // 4:3 video in a wide window: bars at the sides.
    r = input_video_rect(1920, 1080, 1024, 768);
    CHECK(r.y == 0 && r.h == 1080 && r.w == 1440 && r.x == 240);
    // No video yet: the whole window.
    r = input_video_rect(800, 600, 0, 0);
    CHECK(r.w == 800 && r.h == 600);

    int x, y;
    r = (input_rect){100, 50, 1920, 1080};
    CHECK(input_map_abs(r, 100, 50, &x, &y) && x == 0 && y == 0);
    CHECK(input_map_abs(r, 100 + 1919, 50 + 1079, &x, &y) && x == 4095 && y == 4095);
    CHECK(input_map_abs(r, 100 + 959.5f, 50 + 539.5f, &x, &y) && x == 2048 && y == 2048);
    CHECK(!input_map_abs(r, 99, 60, &x, &y));          // on the left bar
    CHECK(!input_map_abs(r, 100 + 1920, 60, &x, &y));  // just past the right edge
    CHECK(!input_map_abs(r, 200, 50 + 1080, &x, &y));  // below
}

static void test_routing(void) {
    input_state s;
    input_init(&s, SDL_SCANCODE_RCTRL);
    CHECK(input_route_key(&s, SDL_SCANCODE_A, true, false, false) == KEY_TO_TARGET);
    CHECK(input_route_key(&s, SDL_SCANCODE_A, true, true, false) == KEY_SWALLOW); // repeat
    CHECK(input_route_key(&s, SDL_SCANCODE_A, false, false, false) == KEY_TO_TARGET);

    // The host key on its own.
    CHECK(input_route_key(&s, SDL_SCANCODE_RCTRL, true, false, false) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_RCTRL, true, true, false) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_RCTRL, false, false, false) == KEY_HOST_ALONE);

    // Host+F: a shortcut, and neither F nor the host key reaches the target, even when the
    // host key is let go first.
    CHECK(input_route_key(&s, SDL_SCANCODE_RCTRL, true, false, false) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_F, true, false, false) == KEY_SHORTCUT);
    CHECK(input_route_key(&s, SDL_SCANCODE_F, true, true, false) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_RCTRL, false, false, false) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_F, false, false, false) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_F, true, false, false) == KEY_TO_TARGET);
    CHECK(input_route_key(&s, SDL_SCANCODE_F, false, false, false) == KEY_TO_TARGET);

    // Left Ctrl is an ordinary key.
    CHECK(input_route_key(&s, SDL_SCANCODE_LCTRL, true, false, false) == KEY_TO_TARGET);
    CHECK(input_route_key(&s, SDL_SCANCODE_LCTRL, false, false, false) == KEY_TO_TARGET);

    // With an overlay open, keys go to the UI, repeats too; shortcuts still work.
    CHECK(input_route_key(&s, SDL_SCANCODE_BACKSPACE, true, true, true) == KEY_TO_UI);
    CHECK(input_route_key(&s, SDL_SCANCODE_RCTRL, true, false, true) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_COMMA, true, false, true) == KEY_SHORTCUT);

    // A swallowed press: its release is dropped once.
    input_reset(&s);
    input_swallow(&s, SDL_SCANCODE_X);
    CHECK(input_route_key(&s, SDL_SCANCODE_X, false, false, false) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_X, false, false, false) == KEY_TO_TARGET);

    // Another host key.
    input_init(&s, SDL_SCANCODE_APPLICATION);
    CHECK(input_route_key(&s, SDL_SCANCODE_RCTRL, true, false, false) == KEY_TO_TARGET);
    CHECK(input_route_key(&s, SDL_SCANCODE_APPLICATION, true, false, false) == KEY_SWALLOW);
    CHECK(input_route_key(&s, SDL_SCANCODE_APPLICATION, false, false, false) == KEY_HOST_ALONE);
}

static void test_buttons(void) {
    CHECK(input_button(SDL_BUTTON_LEFT) == CH9329_BUTTON_LEFT);
    CHECK(input_button(SDL_BUTTON_X2) == CH9329_BUTTON_FORWARD);
    CHECK(input_button(9) == 0);

    // Fractions add up across events; with no device nothing is sent, but state is kept.
    input_state s;
    input_init(&s, SDL_SCANCODE_RCTRL);
    input_send_wheel(&s, nullptr, 0.4f);
    input_send_wheel(&s, nullptr, 0.4f);
    CHECK(s.wheel_acc > 0.79f && s.wheel_acc < 0.81f);
    input_send_wheel(&s, nullptr, 0.4f);
    CHECK(s.wheel_acc > 0.19f && s.wheel_acc < 0.21f);
    input_send_button(&s, nullptr, SDL_BUTTON_RIGHT, true);
    CHECK(s.buttons == CH9329_BUTTON_RIGHT);
    input_send_button(&s, nullptr, SDL_BUTTON_RIGHT, false);
    CHECK(s.buttons == 0);
}

int main(void) {
    test_mapping();
    test_routing();
    test_buttons();
    return test_result();
}
