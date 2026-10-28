// Shortcut list overlay, generated from the action table.
#include <stdio.h>

#include "views.h"
#include "widgets.h"

void view_shortcuts(app *a, mu_Context *ctx) {
    const app_state *s = app_get_state(a);
    int em = widget_text_width(ctx, "m");
    int rows = ACTION_COUNT + action_nnotes + 3;
    int h = rows * (view_row_height(ctx) + ctx->style->spacing) + ctx->style->title_height;
    if (!widget_begin_panel(ctx, "Keyboard shortcuts", widget_fit(ctx, "Keyboard shortcuts", 42 * em, h, s->win_w, s->win_h),
                            WIDGET_PANEL_OVERLAY))
        return;
    char keys[64];
    for (int i = 0; i < ACTION_COUNT; i++) {
        mu_layout_row(ctx, 2, (int[]){12 * em, -1}, 0);
        actions_shortcut(&actions[i], s->host_name, keys, sizeof keys);
        mu_label(ctx, keys);
        mu_label(ctx, actions[i].description);
    }
    for (int i = 0; i < action_nnotes; i++) {
        mu_layout_row(ctx, 2, (int[]){12 * em, -1}, 0);
        snprintf(keys, sizeof keys, action_notes[i].keys, s->host_name);
        mu_label(ctx, keys);
        mu_label(ctx, action_notes[i].description);
    }
    mu_layout_row(ctx, 2, (int[]){-(10 * em + ctx->style->spacing), 10 * em}, 0);
    char hint[96];
    snprintf(hint, sizeof hint, "The host key is %s. Change it in the settings.", s->host_name);
    widget_label(ctx, hint, WIDGET_COLOR_DIM);
    if (mu_button(ctx, "Close"))
        app_close_overlay(a);
    mu_end_window(ctx);
}
