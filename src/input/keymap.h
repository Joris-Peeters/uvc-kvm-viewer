// Characters to key positions on the target's keyboard layout, for paste. The CH9329 sends
// HID usages (positions), so typing a character needs the target's layout. Pure.
#ifndef KEYMAP_H
#define KEYMAP_H

#include <stdint.h>

#include "ch9329_proto.h"

int keymap_count(void);

// Short name as stored in the config file, such as "us".
const char *keymap_name(int layout);

// For the settings overlay, such as "English (US)".
const char *keymap_label(int layout);

// The index of a layout by name, or -1.
int keymap_find(const char *name);

// The key and modifiers that type codepoint cp. Returns false if the layout cannot type it.
// '\n' and '\r' are Enter, '\t' is Tab.
bool keymap_lookup(int layout, uint32_t cp, uint8_t *usage, ch9329_mod *mods);

#endif
