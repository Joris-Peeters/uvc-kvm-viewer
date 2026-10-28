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
            group = opt->group;
            mu_layout_row(ctx, 1, (int[]){-1}, 0);
            widget_label(ctx, group, ctx->style->colors[MU_COLOR_TITLETEXT]);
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
        case OPT_INT: {
            // microui names the field by the address of its value, so that must not move.
            static mu_Real numbers[32];
            mu_Real *value = &numbers[i % 32];
            *value = (mu_Real)*config_int(&values, opt);
            if (mu_number_ex(ctx, value, 100, "%.0f", MU_OPT_ALIGNCENTER) & MU_RES_CHANGE) {
                int v = (int)*value;
                v = v < opt->min ? opt->min : v > opt->max ? opt->max : v;
                app_set_int(a, opt, v);
            }
            widget_tooltip(ctx, "Drag to change, or Shift+click to type");
            break;
        }
        }
        mu_pop_id(ctx);
    }
    mu_layout_row(ctx, 1, (int[]){-1}, ctx->style->padding);
    mu_label(ctx, "");
    mu_layout_row(ctx, 2, (int[]){-(10 * em + ctx->style->spacing), 10 * em}, 0);
    widget_label(ctx, "Changes are saved at once. Esc closes.", WIDGET_COLOR_DIM);
    if (mu_button(ctx, "Close"))
        app_close_overlay(a);
    mu_end_window(ctx);
}
