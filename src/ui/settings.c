// Settings overlay, built from the option table in config.c. Changes apply at once.
#include <string.h>

#include "views.h"
#include "widgets.h"

#define MAX_CHOICES 16

void view_settings(app *a, mu_Context *ctx) {
    const app_state *s = app_get_state(a);
    int em = widget_text_width(ctx, "m");
    int rows = config_noptions + 8;
    int h = rows * (view_row_height(ctx) + ctx->style->spacing) + ctx->style->title_height;
    if (!widget_begin_panel(ctx, "Settings", widget_fit(ctx, "Settings", 40 * em, h, s->win_w, s->win_h),
                            WIDGET_PANEL_OVERLAY))
        return;
    settings values = s->cfg->settings; // a copy: changes go through app_set_*
    const char *group = "";
    for (int i = 0; i < config_noptions; i++) {
        const config_option *opt = &config_options[i];
        if (strcmp(group, opt->group)) {
            if (*group)
                widget_gap(ctx);
            group = opt->group;
            widget_heading(ctx, group);
        }
        mu_push_id(ctx, opt->key, (int)strlen(opt->key));
        mu_layout_row(ctx, 2, (int[]){24 * em, -1}, 0);
        mu_label(ctx, opt->label);
        switch (opt->type) {
        case OPT_BOOL: {
            int on = *config_bool(&values, opt);
            if (mu_checkbox(ctx, "", &on) & MU_RES_CHANGE)
                app_set_bool(a, opt, on != 0);
            break;
        }
        case OPT_CHOICE: {
            const char *items[MAX_CHOICES];
            int n = mu_min(config_choice_count(opt), MAX_CHOICES);
            for (int c = 0; c < n; c++)
                items[c] = config_choice_label(opt, c);
            int sel = *config_int(&values, opt);
            if (widget_dropdown(ctx, opt->key, items, n, &sel))
                app_set_int(a, opt, sel);
            break;
        }
        }
        mu_pop_id(ctx);
    }
    widget_gap(ctx);
    widget_row_right(ctx, 1, 10 * em);
    widget_label(ctx, "Changes are saved at once. Esc closes.", WIDGET_COLOR_DIM);
    if (mu_button(ctx, "Close"))
        app_close_overlay(a);
    mu_end_window(ctx);
}
