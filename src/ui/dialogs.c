// Session banners, confirmation dialogs and helpers the other views share.
#include <stdio.h>

#include "views.h"
#include "widgets.h"

void view_chip(const ch9329_status *s, char *buf, size_t n) {
    if (s->variant == CH9329_VARIANT_CH32V208)
        snprintf(buf, n, "Openterface CH32V208 (board %u), %d baud", s->version, s->baud);
    else if (s->version >= 0x30 && s->version <= 0x39)
        snprintf(buf, n, "CH9329 V1.%d, %d baud", s->version - 0x30, s->baud);
    else
        snprintf(buf, n, "CH9329, %d baud", s->baud);
}

int view_row_height(mu_Context *ctx) {
    return ctx->style->size.y + 2 * ctx->style->padding;
}

void view_grid_row(mu_Context *ctx, int columns) {
    int body = mu_get_current_container(ctx)->body.w - 2 * ctx->style->padding;
    int w = (body - (columns - 1) * ctx->style->spacing) / columns;
    int widths[16];
    for (int i = 0; i < columns && i < 16; i++)
        widths[i] = w;
    mu_layout_row(ctx, columns, widths, 0);
}

// One line in the middle of the video, under the toolbar.
static void banner(mu_Context *ctx, const char *name, const char *text, int *y, int win_w, bool error) {
    int pad = ctx->style->padding;
    int w = mu_min(widget_text_width(ctx, text) + 6 * pad, win_w - 4 * pad);
    int h = widget_text_height(ctx, text, w - 2 * pad) + pad;
    if (widget_begin_panel(ctx, name, mu_rect((win_w - w) / 2, *y, w, h), WIDGET_PANEL_TOAST)) {
        widget_text(ctx, text, error ? WIDGET_COLOR_ERROR : ctx->style->colors[MU_COLOR_TEXT]);
        mu_end_window(ctx);
    }
    *y += h + ctx->style->spacing;
}

void view_banners(app *a, mu_Context *ctx) {
    const app_state *s = app_get_state(a);
    int y = ctx->style->padding * 4;
    if (s->toolbar_visible)
        y += (int)((1.0f - s->toolbar_offset) * (float)view_toolbar_height(ctx));

    if (s->capture.state == CAPTURE_NO_SIGNAL)
        banner(ctx, "!banner-video", "No signal", &y, s->win_w, true);
    else if (s->capture.state == CAPTURE_STARTING)
        banner(ctx, "!banner-video", "Waiting for video…", &y, s->win_w, false);

    // An unplugged adapter ends the session, so here the chip is just not answering.
    if (s->link.link != CH9329_LINK_OK && s->link_was_ok)
        banner(ctx, "!banner-link", "Keyboard/mouse link lost", &y, s->win_w, true);
    else if (s->link.link != CH9329_LINK_OK)
        banner(ctx, "!banner-link", "Keyboard/mouse link: waiting for target", &y, s->win_w, false);
}

void view_confirm_power(app *a, mu_Context *ctx) {
    const app_state *s = app_get_state(a);
    const char *text = "Send the Power key to the target? It may shut down or go to sleep.";
    int em = widget_text_width(ctx, "m");
    int w = 28 * em;
    int h = widget_text_height(ctx, text, w - 4 * ctx->style->padding) + 2 * view_row_height(ctx) +
            ctx->style->title_height + 4 * ctx->style->padding;
    if (widget_begin_panel(ctx, "Power", widget_centered(ctx, w, h, s->win_w, s->win_h), WIDGET_PANEL_OVERLAY)) {
        mu_layout_row(ctx, 1, (int[]){-1}, 0);
        mu_text(ctx, text);
        view_grid_row(ctx, 2);
        if (mu_button(ctx, "Send Power"))
            app_confirm_power(a, true);
        else if (mu_button(ctx, "Cancel"))
            app_confirm_power(a, false);
        mu_end_window(ctx);
    }
}
