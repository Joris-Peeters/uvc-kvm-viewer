#include "paste.h"

#include <stdlib.h>

#include "keymap.h"
#include "util.h"

struct paste {
    uint32_t *text;
    int total, done, skipped;
    int layout;
};

// Decodes one UTF-8 sequence. Invalid bytes decode as U+FFFD, one byte at a time.
static uint32_t next_codepoint(const unsigned char **s) {
    const unsigned char *p = *s;
    uint32_t cp;
    int extra;
    if (p[0] < 0x80) {
        *s += 1;
        return p[0];
    } else if ((p[0] & 0xE0) == 0xC0) {
        cp = p[0] & 0x1F;
        extra = 1;
    } else if ((p[0] & 0xF0) == 0xE0) {
        cp = p[0] & 0x0F;
        extra = 2;
    } else if ((p[0] & 0xF8) == 0xF0) {
        cp = p[0] & 0x07;
        extra = 3;
    } else {
        *s += 1;
        return 0xFFFD;
    }
    for (int i = 1; i <= extra; i++) {
        if ((p[i] & 0xC0) != 0x80) {
            *s += 1;
            return 0xFFFD;
        }
        cp = cp << 6 | (p[i] & 0x3F);
    }
    *s += 1 + extra;
    return cp;
}

// Decodes into out, if it is not nullptr, with \r\n folded into one \n. Returns the count.
static int decode(const char *utf8, uint32_t *out) {
    const unsigned char *s = (const unsigned char *)utf8;
    int n = 0;
    uint32_t prev = 0;
    while (*s) {
        uint32_t cp = next_codepoint(&s);
        if (cp == '\n' && prev == '\r') {
            prev = cp;
            continue;
        }
        prev = cp;
        if (out)
            out[n] = cp;
        n++;
    }
    return n;
}

int paste_count(const char *utf8) {
    return decode(utf8, nullptr);
}

paste *paste_create(const char *utf8, int layout) {
    paste *p = xcalloc(1, sizeof *p);
    p->total = decode(utf8, nullptr);
    p->text = xmalloc((size_t)p->total * sizeof *p->text);
    decode(utf8, p->text);
    p->layout = layout;
    return p;
}

void paste_free(paste *p) {
    if (!p)
        return;
    free(p->text);
    free(p);
}

int paste_total(const paste *p) {
    return p->total;
}

int paste_done(const paste *p) {
    return p->done;
}

int paste_skipped(const paste *p) {
    return p->skipped;
}

bool paste_step(paste *p, ch9329 *dev) {
    if (ch9329_pending(dev) > 0)
        return p->done < p->total;
    // Characters that cannot be typed are skipped without waiting.
    while (p->done < p->total) {
        uint8_t usage;
        ch9329_mod mods;
        uint32_t cp = p->text[p->done++];
        if (keymap_lookup(p->layout, cp, &usage, &mods)) {
            ch9329_tap(dev, mods, usage);
            break;
        }
        p->skipped++;
    }
    return p->done < p->total;
}
