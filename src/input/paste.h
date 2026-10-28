// The paste job: types text on the target one character at a time, at the pace the CH9329
// answers, so the queue never builds up and a cancel takes effect at once.
#ifndef PASTE_H
#define PASTE_H

#include "ch9329.h"

typedef struct paste paste;

// Decodes UTF-8 text for the given keymap layout. CRLF counts as one Enter.
paste *paste_create(const char *utf8, int layout);
void paste_free(paste *p);

// Characters in the text, and how many have been handled (typed or skipped).
int paste_total(const paste *p);
int paste_done(const paste *p);

// Characters the layout cannot type.
int paste_skipped(const paste *p);

// Types the next character if the CH9329 has sent everything before it. Returns false once
// every character is handled.
bool paste_step(paste *p, ch9329 *dev);

// Counts the characters of UTF-8 text, as paste_total would.
int paste_count(const char *utf8);

#endif
