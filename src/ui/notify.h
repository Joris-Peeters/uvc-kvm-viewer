// Notification queue and toasts: short messages in a corner that disappear after a while.
#ifndef NOTIFY_H
#define NOTIFY_H

#include <stdint.h>

#include "microui.h"

#define NOTIFY_MAX 4
#define NOTIFY_TTL (4000 * 1000000LL)       // ns, informational messages
#define NOTIFY_ERROR_TTL (8000 * 1000000LL) // ns, errors
#define NOTIFY_FOREVER INT64_MAX

typedef enum { NOTE_INFO, NOTE_ERROR } note_level;

// Keys let a message replace an earlier one of the same kind, such as paste progress.
typedef enum {
    NOTE_KEY_NONE,
    NOTE_KEY_PASTE,
    NOTE_KEY_MOUSE,
    NOTE_KEY_LINK,
    NOTE_KEY_CAPTURE, // the video
    NOTE_KEY_USB,
    NOTE_KEY_GRAB, // keyboard and mouse capture
} note_key;

typedef struct {
    char text[200];
    note_level level;
    note_key key;
    int64_t expires; // CLOCK_MONOTONIC ns
} note;

typedef struct {
    note items[NOTIFY_MAX];
    int count;
} notify_queue;

// Adds a message, or replaces the one with the same key. With a full queue the oldest goes.
// ttl is NOTIFY_FOREVER for a message that stays until it is replaced or removed.
[[gnu::format(printf, 6, 7)]] void notify_push(notify_queue *q, note_level level, note_key key, int64_t now,
                                               int64_t ttl, const char *fmt, ...);

void notify_remove(notify_queue *q, note_key key);

// Drops expired messages. Returns true if any were dropped.
bool notify_expire(notify_queue *q, int64_t now);

// When the next message expires, INT64_MAX if none will.
int64_t notify_next_expiry(const notify_queue *q);

// Draws the toasts in the bottom right corner of a w x h window.
void notify_draw(mu_Context *ctx, const notify_queue *q, int w, int h);

#endif
