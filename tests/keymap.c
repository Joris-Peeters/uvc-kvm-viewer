#include "keymap.h"

#include "test.h"

int main(void) {
    int us = keymap_find("us");
    CHECK(us == 0 && keymap_count() >= 1);
    CHECK(keymap_find("xx") == -1);

    uint8_t usage;
    ch9329_mod mods;
    CHECK(keymap_lookup(us, 'a', &usage, &mods) && usage == 0x04 && mods == 0);
    CHECK(keymap_lookup(us, 'Z', &usage, &mods) && usage == 0x1D && mods == CH9329_MOD_LEFT_SHIFT);
    CHECK(keymap_lookup(us, '0', &usage, &mods) && usage == 0x27 && mods == 0);
    CHECK(keymap_lookup(us, ')', &usage, &mods) && usage == 0x27 && mods == CH9329_MOD_LEFT_SHIFT);
    CHECK(keymap_lookup(us, ' ', &usage, &mods) && usage == 0x2C);
    CHECK(keymap_lookup(us, '~', &usage, &mods) && usage == 0x35 && mods == CH9329_MOD_LEFT_SHIFT);
    CHECK(keymap_lookup(us, '\n', &usage, &mods) && usage == 0x28);
    CHECK(keymap_lookup(us, '\t', &usage, &mods) && usage == 0x2B);
    CHECK(!keymap_lookup(us, 0xE9, &usage, &mods)); // é
    CHECK(!keymap_lookup(us, 0x7F, &usage, &mods));

    // Every printable ASCII character can be typed on US.
    for (uint32_t cp = 0x20; cp < 0x7F; cp++)
        CHECK(keymap_lookup(us, cp, &usage, &mods));
    return test_result();
}
