#include "notify.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "widgets.h"

void notify_push(notify_queue *q, note_level level, note_key key, int64_t now, int64_t ttl, const char *fmt, ...) {
    note *n = nullptr;
    for (int i = 0; key && i < q->count && !n; i++)
        if (q->items[i].key == key)
            n = &q->items[i];
    if (!n) {
        if (q->count == NOTIFY_MAX) {
            memmove(&q->items[0], &q->items[1], (NOTIFY_MAX - 1) * sizeof *q->items);
            q->count--;
        }
        n = &q->items[q->count++];
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(n->text, sizeof n->text, fmt, ap);
    va_end(ap);
    n->level = level;
    n->key = key;
    n->expires = ttl == NOTIFY_FOREVER ? NOTIFY_FOREVER : now + ttl;
}

static void remove_at(notify_queue *q, int i) {
    memmove(&q->items[i], &q->items[i + 1], (size_t)(q->count - i - 1) * sizeof *q->items);
    q->count--;
}

void notify_remove(notify_queue *q, note_key key) {
    for (int i = q->count - 1; i >= 0; i--)
        if (q->items[i].key == key)
            remove_at(q, i);
}

bool notify_expire(notify_queue *q, int64_t now) {
    bool changed = false;
    for (int i = q->count - 1; i >= 0; i--)
        if (q->items[i].expires <= now) {
            remove_at(q, i);
            changed = true;
        }
    return changed;
}

int64_t notify_next_expiry(const notify_queue *q) {
    int64_t next = INT64_MAX;
    for (int i = 0; i < q->count; i++)
        if (q->items[i].expires < next)
            next = q->items[i].expires;
    return next;
}

void notify_draw(mu_Context *ctx, const notify_queue *q, int w, int h) {
    int margin = ctx->style->padding * 3;
    int width = mu_min(w - 2 * margin, ctx->text_width(ctx->style->font, "m", 1) * 34);
    int y = h - margin;
    // Newest at the bottom, stacked upwards.
    for (int i = q->count - 1; i >= 0; i--) {
        const note *n = &q->items[i];
        int height = widget_text_height(ctx, n->text, width - 2 * ctx->style->padding) + ctx->style->padding;
        y -= height;
        char name[24];
        snprintf(name, sizeof name, "!toast%d", i % NOTIFY_MAX);
        if (widget_begin_panel(ctx, name, mu_rect(w - margin - width, y, width, height), WIDGET_PANEL_TOAST)) {
            mu_Color saved = ctx->style->colors[MU_COLOR_TEXT];
            if (n->level == NOTE_ERROR)
                ctx->style->colors[MU_COLOR_TEXT] = WIDGET_COLOR_ERROR;
            mu_layout_row(ctx, 1, (int[]){-1}, 0);
            mu_text(ctx, n->text);
            ctx->style->colors[MU_COLOR_TEXT] = saved;
            mu_end_window(ctx);
        }
        y -= ctx->style->spacing;
    }
}
