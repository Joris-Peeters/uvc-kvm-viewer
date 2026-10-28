#include "widgets.h"

#include <stdio.h>
#include <string.h>

bool widget_begin_panel(mu_Context *ctx, const char *name, mu_Rect rect, widget_panel kind) {
    int opt = MU_OPT_NORESIZE | MU_OPT_NOCLOSE;
    switch (kind) {
    case WIDGET_PANEL_OVERLAY: break;
    case WIDGET_PANEL_TOAST: opt |= MU_OPT_NOTITLE | MU_OPT_NOSCROLL | MU_OPT_NOINTERACT; break;
    case WIDGET_PANEL_BAR: opt |= MU_OPT_NOTITLE | MU_OPT_NOSCROLL; break;
    case WIDGET_PANEL_PLAIN: opt |= MU_OPT_NOTITLE; break;
    }
    mu_Container *cnt = mu_get_container(ctx, name);
    cnt->rect = rect;
    cnt->open = 1;
    return mu_begin_window_ex(ctx, name, rect, opt);
}

mu_Rect widget_centered(mu_Context *ctx, int w, int h, int win_w, int win_h) {
    int margin = ctx->style->padding * 4;
    w = mu_min(w, win_w - 2 * margin);
    h = mu_min(h, win_h - 2 * margin);
    return mu_rect((win_w - w) / 2, (win_h - h) / 2, w, h);
}

mu_Rect widget_fit(mu_Context *ctx, const char *name, int w, int guess_h, int win_w, int win_h) {
    mu_Container *cnt = mu_get_container(ctx, name);
    int h = guess_h;
    if (cnt->content_size.y > 0)
        h = cnt->content_size.y + ctx->style->title_height + 5 * ctx->style->padding;
    return widget_centered(ctx, w, h, win_w, win_h);
}

int widget_text_width(mu_Context *ctx, const char *text) {
    return ctx->text_width(ctx->style->font, text, (int)strlen(text));
}

// The same word wrapping as mu_text.
int widget_text_lines(mu_Context *ctx, const char *text, int width) {
    mu_Font font = ctx->style->font;
    const char *start, *end, *p = text;
    int lines = 0;
    do {
        int w = 0;
        start = end = p;
        do {
            const char *word = p;
            while (*p && *p != ' ' && *p != '\n')
                p++;
            w += ctx->text_width(font, word, (int)(p - word));
            if (w > width && end != start)
                break;
            w += ctx->text_width(font, p, 1);
            end = p++;
        } while (*end && *end != '\n');
        lines++;
        p = end + 1;
    } while (*end);
    return lines;
}

int widget_text_height(mu_Context *ctx, const char *text, int width) {
    int lines = widget_text_lines(ctx, text, width);
    return lines * ctx->text_height(ctx->style->font) + (lines - 1) * ctx->style->spacing + 2 * ctx->style->padding;
}

bool widget_dropdown(mu_Context *ctx, const char *id, const char *const *items, int n, int *selected) {
    bool changed = false;
    mu_push_id(ctx, id, (int)strlen(id));
    char label[160];
    snprintf(label, sizeof label, "%s  \xE2\x8C\x84", n && *selected >= 0 && *selected < n ? items[*selected] : "—");
    mu_Rect button = {0};
    if (n == 0) {
        widget_button(ctx, label, false);
    } else {
        bool clicked = mu_button_ex(ctx, label, 0, 0);
        button = ctx->last_rect;
        if (clicked) {
            // It opens at the pointer; move it under the button. (Looking the container up
            // before it was ever opened would create it open.)
            mu_open_popup(ctx, "!list");
            mu_get_container(ctx, "!list")->rect = mu_rect(button.x, button.y + button.h, button.w, 1);
        }
        if (mu_begin_popup(ctx, "!list")) {
            mu_Container *cnt = mu_get_current_container(ctx);
            cnt->rect.x = button.x;
            cnt->rect.y = button.y + button.h;
            int w = mu_max(button.w - 2 * ctx->style->padding, 1);
            mu_layout_row(ctx, 1, (int[]){w}, 0);
            for (int i = 0; i < n; i++) {
                mu_push_id(ctx, &i, sizeof i);
                if (mu_button_ex(ctx, items[i], 0, 0)) {
                    changed = i != *selected;
                    *selected = i;
                    cnt->open = 0;
                }
                mu_pop_id(ctx);
            }
            mu_end_popup(ctx);
        }
    }
    mu_pop_id(ctx);
    return changed;
}

bool widget_button(mu_Context *ctx, const char *label, bool enabled) {
    if (enabled)
        return mu_button(ctx, label);
    mu_Style *s = ctx->style;
    mu_Color text = s->colors[MU_COLOR_TEXT], button = s->colors[MU_COLOR_BUTTON];
    s->colors[MU_COLOR_TEXT] = WIDGET_COLOR_DIM;
    s->colors[MU_COLOR_BUTTON] = s->colors[MU_COLOR_BASE];
    mu_button_ex(ctx, label, 0, MU_OPT_ALIGNCENTER | MU_OPT_NOINTERACT);
    s->colors[MU_COLOR_TEXT] = text;
    s->colors[MU_COLOR_BUTTON] = button;
    return false;
}

void widget_label(mu_Context *ctx, const char *text, mu_Color color) {
    mu_Color saved = ctx->style->colors[MU_COLOR_TEXT];
    ctx->style->colors[MU_COLOR_TEXT] = color;
    mu_label(ctx, text);
    ctx->style->colors[MU_COLOR_TEXT] = saved;
}

void widget_tooltip(mu_Context *ctx, const char *text) {
    if (ctx->hover != ctx->last_id || !ctx->last_id)
        return;
    mu_Rect anchor = ctx->last_rect;
    int pad = ctx->style->padding;
    int w = widget_text_width(ctx, text) + 4 * pad;
    int h = ctx->text_height(ctx->style->font) + 4 * pad;
    mu_Rect r = mu_rect(anchor.x, anchor.y + anchor.h + pad, w, h);
    if (widget_begin_panel(ctx, "!tooltip", r, WIDGET_PANEL_TOAST)) {
        mu_bring_to_front(ctx, mu_get_current_container(ctx));
        mu_layout_row(ctx, 1, (int[]){-1}, 0);
        mu_label(ctx, text);
        mu_end_window(ctx);
    }
}
