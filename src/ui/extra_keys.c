// Extra keys overlay: keys a host keyboard cannot send or does not have.
#include <stdio.h>

#include "util.h"
#include "views.h"
#include "widgets.h"

#define COLUMNS 4

static const struct {
    const char *label;
    ch9329_consumer key;
} media[] = {
    {"Volume up", CH9329_CONSUMER_VOLUME_UP},
    {"Volume down", CH9329_CONSUMER_VOLUME_DOWN},
    {"Mute", CH9329_CONSUMER_MUTE},
    {"Play/Pause", CH9329_CONSUMER_PLAY_PAUSE},
    {"Next", CH9329_CONSUMER_NEXT},
    {"Previous", CH9329_CONSUMER_PREVIOUS},
    {"Stop", CH9329_CONSUMER_STOP},
    {"Eject", CH9329_CONSUMER_EJECT},
    {"Record", CH9329_CONSUMER_RECORD},
    {"Rewind", CH9329_CONSUMER_REWIND},
    {"Media player", CH9329_CONSUMER_MEDIA_PLAYER},
    {"Mail", CH9329_CONSUMER_MAIL},
    {"Search", CH9329_CONSUMER_SEARCH},
    {"Browser", CH9329_CONSUMER_BROWSER},
    {"Browser home", CH9329_CONSUMER_HOME},
    {"Browser back", CH9329_CONSUMER_BACK},
    {"Browser forward", CH9329_CONSUMER_FORWARD},
    {"Browser stop", CH9329_CONSUMER_BROWSER_STOP},
    {"Refresh", CH9329_CONSUMER_REFRESH},
    {"Bookmarks", CH9329_CONSUMER_BOOKMARKS},
    {"Calculator", CH9329_CONSUMER_CALCULATOR},
    {"File browser", CH9329_CONSUMER_FILE_BROWSER},
    {"Lock", CH9329_CONSUMER_LOCK},
    {"Minimize", CH9329_CONSUMER_MINIMIZE},
};

static const struct {
    const char *label;
    uint8_t usage;
} missing[] = {
    {"Insert", 0x49}, {"Print Screen", 0x46}, {"Pause", 0x48}, {"Scroll Lock", 0x47}, {"Menu", 0x65},
};

static void heading(mu_Context *ctx, const char *text) {
    mu_layout_row(ctx, 1, (int[]){-1}, 0);
    widget_label(ctx, text, ctx->style->colors[MU_COLOR_TITLETEXT]);
}

// Starts a new grid row every COLUMNS buttons.
static void grid(mu_Context *ctx, int i) {
    if (i % COLUMNS == 0)
        view_grid_row(ctx, COLUMNS);
}

void view_extra_keys(app *a, mu_Context *ctx) {
    const app_state *s = app_get_state(a);
    int em = widget_text_width(ctx, "m");
    int rows = 4 + 1 + (COUNT(media) + COLUMNS - 1) / COLUMNS + 5 + 4 + 2;
    int h = rows * (view_row_height(ctx) + ctx->style->spacing) + ctx->style->title_height;
    if (!widget_begin_panel(ctx, "Extra keys", widget_fit(ctx, "Extra keys", 44 * em, h, s->win_w, s->win_h),
                            WIDGET_PANEL_OVERLAY))
        return;
    bool ok = app_can(a, ACTION_CTRL_ALT_DEL); // the link is up
    if (!ok) {
        mu_layout_row(ctx, 1, (int[]){-1}, 0);
        widget_label(ctx, "The keyboard/mouse link is not connected.", WIDGET_COLOR_ERROR);
    }

    heading(ctx, "System");
    view_grid_row(ctx, COLUMNS);
    if (widget_button(ctx, "Power…", ok))
        app_ask_power(a);
    if (widget_button(ctx, "Sleep", ok))
        app_send_system(a, CH9329_SYSTEM_SLEEP);
    if (widget_button(ctx, "Wake", ok))
        app_send_system(a, CH9329_SYSTEM_WAKE);

    heading(ctx, "Media");
    for (int i = 0; i < COUNT(media); i++) {
        grid(ctx, i);
        if (widget_button(ctx, media[i].label, ok))
            app_send_consumer(a, media[i].key);
    }

    heading(ctx, "Missing keys");
    int n = 0;
    for (int i = 0; i < COUNT(missing); i++, n++) {
        grid(ctx, n);
        if (widget_button(ctx, missing[i].label, ok))
            app_send_tap(a, 0, missing[i].usage);
    }
    for (int f = 13; f <= 24; f++, n++) {
        char label[16];
        snprintf(label, sizeof label, "F%d", f);
        grid(ctx, n);
        mu_push_id(ctx, &f, sizeof f);
        if (widget_button(ctx, label, ok))
            app_send_tap(a, 0, (uint8_t)(0x68 + f - 13));
        mu_pop_id(ctx);
    }

    heading(ctx, "Combinations");
    view_grid_row(ctx, COLUMNS);
    if (widget_button(ctx, "Ctrl+Alt+Del", ok))
        app_do(a, ACTION_CTRL_ALT_DEL);
    for (int f = 1; f <= 12; f++) {
        char label[24];
        snprintf(label, sizeof label, "Ctrl+Alt+F%d", f);
        grid(ctx, f);
        mu_push_id(ctx, &f, sizeof f);
        if (widget_button(ctx, label, ok))
            app_send_tap(a, CH9329_MOD_LEFT_CTRL | CH9329_MOD_LEFT_ALT, (uint8_t)(0x3A + f - 1));
        mu_pop_id(ctx);
    }

    mu_layout_row(ctx, 2, (int[]){-(10 * em + ctx->style->spacing), 10 * em}, 0);
    mu_label(ctx, "");
    if (mu_button(ctx, "Close"))
        app_close_overlay(a);
    mu_end_window(ctx);
}
