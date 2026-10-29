// Toolbar: a thin bar at the top with the session's actions and status.
#include <stdio.h>
#include <string.h>

#include "views.h"
#include "widgets.h"

#define MAX_CELLS 24

int view_toolbar_height(mu_Context *ctx) {
    return view_row_height(ctx) + 2 * ctx->style->padding;
}

typedef struct {
    int widths[MAX_CELLS];
    int n;
} cells;

static int button_width(mu_Context *ctx, const char *label) {
    return widget_text_width(ctx, label) + 4 * ctx->style->padding;
}

static void cell(cells *c, int w) {
    if (c->n < MAX_CELLS)
        c->widths[c->n++] = w;
}

// A toolbar button for an action, with its description and shortcut as the tooltip.
static void action_button(app *a, mu_Context *ctx, action_id id, const char *label) {
    const app_state *s = app_get_state(a);
    mu_push_id(ctx, &id, sizeof id);
    if (widget_button(ctx, label, app_can(a, id)))
        app_do(a, id);
    char tip[160], keys[48];
    actions_shortcut(&actions[id], s->host_name, keys, sizeof keys);
    snprintf(tip, sizeof tip, "%s (%s)", actions[id].description, keys);
    widget_tooltip(ctx, tip);
    mu_pop_id(ctx);
}

void view_toolbar(app *a, mu_Context *ctx) {
    const app_state *s = app_get_state(a);
    int h = view_toolbar_height(ctx);
    int y = -(int)(s->toolbar_offset * (float)h);
    if (!widget_begin_panel(ctx, "!toolbar", mu_rect(0, y, s->win_w, h), WIDGET_PANEL_BAR))
        return;

    // The buttons, in the order of the design. USB is only there on devices with the switch.
    typedef struct {
        action_id id;
        const char *label;
    } button;
    const button all[] = {
        {ACTION_MOUSE_MODE, s->mouse_mode == MOUSE_RELATIVE ? "Mouse: relative" : "Mouse: absolute"},
        {ACTION_PASTE, s->pasting ? "Stop paste" : actions[ACTION_PASTE].label},
        {ACTION_CTRL_ALT_DEL, actions[ACTION_CTRL_ALT_DEL].label},
        {ACTION_EXTRA_KEYS, actions[ACTION_EXTRA_KEYS].label},
        {ACTION_INFO, actions[ACTION_INFO].label},
        {ACTION_USB_SWITCH, s->link.usb_switch == 1 ? "USB: target" : "USB: host"},
        {ACTION_FULLSCREEN, s->fullscreen ? "Window" : actions[ACTION_FULLSCREEN].label},
        {ACTION_SETTINGS, actions[ACTION_SETTINGS].label},
        {ACTION_DISCONNECT, actions[ACTION_DISCONNECT].label},
    };
    button buttons[sizeof all / sizeof *all];
    int nbuttons = 0;
    for (size_t i = 0; i < sizeof all / sizeof *all; i++)
        if (all[i].id != ACTION_USB_SWITCH || app_can(a, ACTION_USB_SWITCH))
            buttons[nbuttons++] = all[i];

    // Status on the right: capture, lock LEDs, link state, video mode.
    bool link_ok = s->link.link == CH9329_LINK_OK;
    const char *link = link_ok ? "Link OK" : s->link_was_ok ? "Link lost" : "Link waiting";
    char mode[64], fourcc[5];
    snprintf(mode, sizeof mode, "%dx%d %s %.0f fps", s->capture.width, s->capture.height,
             format_name(s->capture.fourcc, fourcc), (double)s->capture.fps);

    // Capture: the state, and in the tooltip what it means and which keys change it.
    static const char *const grab_words[] = {"Released", "Captured", "Exclusive"};
    static const char *const grab_tips[] = {
        "Keyboard and mouse stay with this computer. Click the video to capture.",
        "Keyboard and mouse go to the target, desktop shortcuts stay here. %s releases, %s+G makes it exclusive.",
        "Keyboard, mouse and desktop shortcuts go to the target. %s releases, %s+G makes it captured.",
    };
    int grab_w = 0;
    for (int i = 0; i < 3; i++) // the widest, so the status does not move when it changes
        grab_w = mu_max(grab_w, widget_text_width(ctx, grab_words[i]));

    cells c = {0};
    for (int i = 0; i < nbuttons; i++)
        cell(&c, button_width(ctx, buttons[i].label));
    int spacer = c.n;
    cell(&c, 0);
    cell(&c, grab_w + ctx->style->padding * 3);
    for (int i = 0; i < 3; i++)
        cell(&c, widget_text_width(ctx, "Caps") + ctx->style->padding * 2);
    cell(&c, widget_text_width(ctx, link) + ctx->style->padding * 3);
    cell(&c, widget_text_width(ctx, mode) + ctx->style->padding * 3);
    // The spacer takes the width the other cells leave.
    int used = 0;
    for (int i = 0; i < c.n; i++)
        used += c.widths[i] + ctx->style->spacing;
    c.widths[spacer] = mu_max(s->win_w - used - 2 * ctx->style->padding, 1);
    mu_layout_row(ctx, c.n, c.widths, 0);

    for (int i = 0; i < nbuttons; i++)
        action_button(a, ctx, buttons[i].id, buttons[i].label);
    mu_label(ctx, "");

    char tip[160];
    snprintf(tip, sizeof tip, grab_tips[s->grab], s->host_name, s->host_name);
    mu_Color grab_color = s->grab == GRAB_EXCLUSIVE  ? WIDGET_COLOR_OK
                          : s->grab == GRAB_RELEASED ? WIDGET_COLOR_DIM
                                                     : ctx->style->colors[MU_COLOR_TEXT];
    widget_chip(ctx, "!grab", grab_words[s->grab], grab_color);
    widget_tooltip(ctx, tip);

    static const char *const leds[] = {"Num", "Caps", "Scrl"};
    static const ch9329_led bits[] = {CH9329_LED_NUM, CH9329_LED_CAPS, CH9329_LED_SCROLL};
    for (int i = 0; i < 3; i++)
        widget_label(ctx, leds[i], link_ok && s->link.leds & bits[i] ? WIDGET_COLOR_LED_ON : WIDGET_COLOR_DIM);
    widget_label(ctx, link, link_ok ? WIDGET_COLOR_OK : s->link_was_ok ? WIDGET_COLOR_ERROR : WIDGET_COLOR_DIM);
    mu_label(ctx, mode);
    mu_end_window(ctx);
}
