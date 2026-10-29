#include "grab.h"

#include "test.h"

// A focused session in a window, absolute mouse.
static grab session(const settings *s) {
    grab g;
    grab_init(&g, s);
    grab_start(&g);
    return g;
}

static void test_levels(void) {
    settings s;
    settings_defaults(&s);
    grab g;
    grab_init(&g, &s);
    CHECK(grab_get(&g) == GRAB_RELEASED); // no session
    grab_start(&g);
    CHECK(grab_get(&g) == GRAB_CAPTURED); // exclusive only in fullscreen
    grab_set_fullscreen(&g, true);
    CHECK(grab_get(&g) == GRAB_EXCLUSIVE);
    s.exclusive_capture = EXCLUSIVE_NEVER;
    CHECK(grab_get(&g) == GRAB_CAPTURED);
    s.exclusive_capture = EXCLUSIVE_ALWAYS;
    grab_set_fullscreen(&g, false);
    CHECK(grab_get(&g) == GRAB_EXCLUSIVE);
    grab_end(&g);
    CHECK(grab_get(&g) == GRAB_RELEASED);
}

static void test_host_and_click(void) {
    settings s;
    settings_defaults(&s);
    grab g = session(&s);
    CHECK(grab_click(&g)); // already captured: sent

    // The host key releases, and only releases; a click captures and is not sent.
    grab_host(&g);
    CHECK(grab_get(&g) == GRAB_RELEASED);
    grab_host(&g);
    CHECK(grab_get(&g) == GRAB_RELEASED);
    CHECK(!grab_click(&g));
    CHECK(grab_get(&g) == GRAB_CAPTURED);

    // From Exclusive too.
    grab_set_fullscreen(&g, true);
    grab_host(&g);
    CHECK(grab_get(&g) == GRAB_RELEASED);
    CHECK(!grab_click(&g));
    CHECK(grab_get(&g) == GRAB_EXCLUSIVE);
}

static void test_flip(void) {
    settings s;
    settings_defaults(&s);
    grab g = session(&s);
    grab_flip(&g);
    CHECK(grab_active(&g) == GRAB_EXCLUSIVE && grab_get(&g) == GRAB_EXCLUSIVE);
    grab_flip(&g);
    CHECK(grab_get(&g) == GRAB_CAPTURED);

    // Host+G captures after a release.
    grab_host(&g);
    grab_flip(&g);
    CHECK(grab_get(&g) == GRAB_EXCLUSIVE);

    // Fullscreen changes and the setting undo it.
    grab_set_fullscreen(&g, true);
    CHECK(grab_get(&g) == GRAB_EXCLUSIVE && !g.flipped);
    grab_flip(&g);
    CHECK(grab_get(&g) == GRAB_CAPTURED);
    grab_unflip(&g);
    CHECK(grab_get(&g) == GRAB_EXCLUSIVE);
}

static void test_suspend(void) {
    settings s;
    settings_defaults(&s);
    grab g = session(&s);

    // An overlay suspends, and closing it brings back what was there.
    grab_set_overlay(&g, true);
    CHECK(grab_get(&g) == GRAB_RELEASED);
    grab_host(&g); // ignored while suspended
    grab_set_overlay(&g, false);
    CHECK(grab_get(&g) == GRAB_CAPTURED);

    // Without focus the absolute mouse goes on. Gaining focus leaves a host release, or undoes
    // it with capture_on_focus.
    grab_set_focus(&g, false);
    CHECK(grab_get(&g) == GRAB_CAPTURED);
    grab_host(&g);
    grab_set_focus(&g, false);
    CHECK(grab_get(&g) == GRAB_RELEASED);
    grab_set_focus(&g, true);
    CHECK(grab_get(&g) == GRAB_RELEASED);
    s.capture_on_focus = true;
    grab_set_focus(&g, false);
    grab_set_focus(&g, true);
    CHECK(grab_get(&g) == GRAB_CAPTURED);

    // The relative mouse needs focus to lock the pointer.
    grab_set_relative(&g, true);
    grab_set_focus(&g, false);
    CHECK(grab_get(&g) == GRAB_RELEASED);
    grab_set_focus(&g, true);
    CHECK(grab_get(&g) == GRAB_CAPTURED);

    // A new session closes the overlay.
    grab_set_overlay(&g, true);
    grab_end(&g);
    grab_start(&g);
    CHECK(grab_get(&g) == GRAB_CAPTURED);
}

int main(void) {
    test_levels();
    test_host_and_click();
    test_flip();
    test_suspend();
    return test_result();
}
