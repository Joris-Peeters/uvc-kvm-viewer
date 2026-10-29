#include "config.h"

#include <stdlib.h>

#include "test.h"

static const char *example = "[settings]\n"
                             "auto_start = true\n"
                             "toolbar = windowed\n"
                             "host_key = menu\n"
                             "mouse_mode = relative\n"
                             "paste_confirm_above = 50\n" // removed: dropped on save
                             "system_shortcuts = always\n" // replaced by exclusive_capture
                             "audio = maybe\n" // invalid: keeps the default
                             "future_setting = 7\n"
                             "\n"
                             "[setup.1]\n"
                             "video = /dev/v4l/by-id/old-video-index0\n"
                             "serial = /dev/serial/by-id/old-port0\n"
                             "width = 1280\n"
                             "height = 720\n"
                             "fps = 60\n"
                             "baud = auto\n"
                             "detected_baud = 57600\n"
                             "last_used = 2026-10-20T08:02:41Z\n"
                             "\n"
                             "[setup.2]\n"
                             "video = /dev/v4l/by-id/new-video-index0\n"
                             "serial = /dev/serial/by-id/new-port0\n"
                             "baud = 9600\n"
                             "nickname = desk\n"
                             "last_used = 2026-10-28T21:14:03Z\n"
                             "\n"
                             "[plugin]\n"
                             "kept = yes\n";

int main(void) {
    config c;
    config_from_text(&c, example);
    CHECK(c.settings.auto_start);
    CHECK(c.settings.toolbar == TOOLBAR_WINDOWED);
    CHECK(!c.settings.hide_cursor);
    CHECK(c.settings.host_key == HOST_KEY_MENU);
    CHECK(c.settings.mouse_mode == MOUSE_RELATIVE);
    CHECK(c.settings.audio);
    CHECK(c.settings.exclusive_capture == EXCLUSIVE_FULLSCREEN);
    CHECK(!c.settings.capture_on_focus);
    CHECK(c.settings.target_layout == 0);

    // Sorted by last_used, most recent first.
    CHECK(c.nsetups == 2);
    CHECK_STR(c.setups[0].video, "/dev/v4l/by-id/new-video-index0");
    CHECK(c.setups[0].width == 0);
    CHECK(c.setups[1].detected_baud == 57600);
    CHECK(c.setups[1].width == 1280 && c.setups[1].height == 720 && c.setups[1].fps == 60);
    CHECK(c.setups[1].last_used == 1792483361);

    // Touching the older setup moves it to the front and renumbers on save.
    setup *st = config_touch_setup(&c, "/dev/v4l/by-id/old-video-index0", "/dev/serial/by-id/old-port0", 1800000000);
    CHECK(st == &c.setups[0]);
    st->detected_baud = 115200;
    setup *fresh = config_touch_setup(&c, "/dev/v4l/by-id/x", "/dev/serial/by-id/y", 1700000000);
    CHECK(fresh == &c.setups[2] && c.nsetups == 3);
    config_remove_setup(&c, 2);

    char *text = config_to_text(&c);
    config again;
    config_from_text(&again, text);
    CHECK(again.nsetups == 2);
    CHECK_STR(again.setups[0].video, "/dev/v4l/by-id/old-video-index0");
    CHECK(again.setups[0].detected_baud == 115200);
    CHECK_STR(inidoc_get(&again.setups[1].extra, "nickname"), "desk");
    CHECK(!inidoc_get(&again.setups[1].extra, "baud")); // fixed rates are gone
    CHECK(!strstr(text, "\nbaud ="));
    CHECK(!strstr(text, "paste_confirm_above"));
    CHECK(!strstr(text, "system_shortcuts"));
    CHECK(strstr(text, "exclusive_capture = fullscreen\n"));
    CHECK_STR(inidoc_get(inidoc_find(&again.doc, "settings"), "future_setting"), "7");
    CHECK_STR(inidoc_get(inidoc_find(&again.doc, "plugin"), "kept"), "yes");
    CHECK_STR(inidoc_get(inidoc_find(&again.doc, "setup.1"), "last_used"), "2027-01-15T08:00:00Z");
    CHECK_STR(inidoc_get(inidoc_find(&again.doc, "settings"), "audio"), "true");
    CHECK(again.doc.count == 4 && !inidoc_find(&again.doc, "setup.3"));
    free(text);
    config_free(&again);
    config_free(&c);

    // An empty file: defaults, and [settings] comes first.
    config_from_text(&c, "");
    CHECK(!c.settings.auto_start && c.settings.toolbar == TOOLBAR_ALWAYS && c.settings.audio);
    config_touch_setup(&c, "v", "s", 1);
    text = config_to_text(&c);
    CHECK(!strncmp(text, "[settings]\n", 11));
    CHECK(strstr(text, "[setup.1]\nvideo = v\nserial = s\nlast_used = 1970-01-01T00:00:01Z\n"));
    free(text);
    config_free(&c);

    // The singular [setup] name from older files is read too.
    config_from_text(&c, "[setup]\nvideo = a\nserial = b\n");
    CHECK(c.nsetups == 1);
    config_free(&c);

    window_state ws;
    state_from_text(&ws, "[window]\nwidth = 1200\nheight = 700\n");
    CHECK(ws.width == 1200 && ws.height == 700 && !ws.has_position);
    ws.has_position = true;
    ws.x = -10;
    text = state_to_text(&ws);
    window_state ws2;
    state_from_text(&ws2, text);
    CHECK(ws2.has_position && ws2.x == -10 && ws2.y == 0 && ws2.width == 1200);
    free(text);
    return test_result();
}
