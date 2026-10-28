#include "keymap.h"

#include <string.h>

#include "util.h"

#define SHIFT 0x80 // in a table entry: hold left Shift

// A layout maps printable ASCII (0x20-0x7E) to a HID usage, plus SHIFT. 0 is "cannot type".
// Layouts that need AltGr or non-ASCII characters will need a wider entry.
typedef struct {
    const char *name;
    const char *label;
    uint8_t ascii[95];
} layout;

static const layout layouts[] = {
    {
        "us",
        "English (US)",
        {
            [' ' - 32] = 0x2C,         ['!' - 32] = 0x1E | SHIFT, ['"' - 32] = 0x34 | SHIFT,
            ['#' - 32] = 0x20 | SHIFT, ['$' - 32] = 0x21 | SHIFT, ['%' - 32] = 0x22 | SHIFT,
            ['&' - 32] = 0x24 | SHIFT, ['\'' - 32] = 0x34,        ['(' - 32] = 0x26 | SHIFT,
            [')' - 32] = 0x27 | SHIFT, ['*' - 32] = 0x25 | SHIFT, ['+' - 32] = 0x2E | SHIFT,
            [',' - 32] = 0x36,         ['-' - 32] = 0x2D,         ['.' - 32] = 0x37,
            ['/' - 32] = 0x38,         ['0' - 32] = 0x27,         ['1' - 32] = 0x1E,
            ['2' - 32] = 0x1F,         ['3' - 32] = 0x20,         ['4' - 32] = 0x21,
            ['5' - 32] = 0x22,         ['6' - 32] = 0x23,         ['7' - 32] = 0x24,
            ['8' - 32] = 0x25,         ['9' - 32] = 0x26,         [':' - 32] = 0x33 | SHIFT,
            [';' - 32] = 0x33,         ['<' - 32] = 0x36 | SHIFT, ['=' - 32] = 0x2E,
            ['>' - 32] = 0x37 | SHIFT, ['?' - 32] = 0x38 | SHIFT, ['@' - 32] = 0x1F | SHIFT,
            ['[' - 32] = 0x2F,         ['\\' - 32] = 0x31,        [']' - 32] = 0x30,
            ['^' - 32] = 0x23 | SHIFT, ['_' - 32] = 0x2D | SHIFT, ['`' - 32] = 0x35,
            ['{' - 32] = 0x2F | SHIFT, ['|' - 32] = 0x31 | SHIFT, ['}' - 32] = 0x30 | SHIFT,
            ['~' - 32] = 0x35 | SHIFT,
            // Letters are filled in by keymap_lookup.
        },
    },
};

int keymap_count(void) {
    return COUNT(layouts);
}

const char *keymap_name(int i) {
    return i >= 0 && i < COUNT(layouts) ? layouts[i].name : "";
}

const char *keymap_label(int i) {
    return i >= 0 && i < COUNT(layouts) ? layouts[i].label : "";
}

int keymap_find(const char *name) {
    for (int i = 0; i < COUNT(layouts); i++)
        if (strcmp(layouts[i].name, name) == 0)
            return i;
    return -1;
}

bool keymap_lookup(int i, uint32_t cp, uint8_t *usage, ch9329_mod *mods) {
    if (i < 0 || i >= COUNT(layouts))
        return false;
    *mods = 0;
    switch (cp) {
    case '\n':
    case '\r': *usage = 0x28; return true;
    case '\t': *usage = 0x2B; return true;
    default: break;
    }
    // Letters not in the table sit at their QWERTY positions.
    uint8_t e = 0;
    if (cp >= 0x20 && cp <= 0x7E)
        e = layouts[i].ascii[cp - 0x20];
    if (!e && cp >= 'a' && cp <= 'z')
        e = (uint8_t)(0x04 + (cp - 'a'));
    else if (!e && cp >= 'A' && cp <= 'Z')
        e = (uint8_t)((0x04 + (cp - 'A')) | SHIFT);
    if (!e)
        return false;
    *usage = (uint8_t)(e & ~SHIFT);
    if (e & SHIFT)
        *mods = CH9329_MOD_LEFT_SHIFT;
    return true;
}
