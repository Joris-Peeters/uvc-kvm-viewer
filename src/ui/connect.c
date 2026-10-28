// Connect panel: pick the capture card and serial port, or a known setup.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "views.h"
#include "widgets.h"

#define MAX_ITEMS 64
#define ITEM_LEN 160

typedef struct {
    char text[MAX_ITEMS][ITEM_LEN];
    const char *items[MAX_ITEMS];
    int n;
} item_list;

[[gnu::format(printf, 2, 3)]] static void add(item_list *l, const char *fmt, ...) {
    if (l->n == MAX_ITEMS)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(l->text[l->n], ITEM_LEN, fmt, ap);
    va_end(ap);
    l->items[l->n] = l->text[l->n];
    l->n++;
}

static const char *node_name(const char *node) {
    const char *slash = strrchr(node, '/');
    return slash ? slash + 1 : node;
}

// "Label  [control]", with the label column the same width everywhere.
static void field_row(mu_Context *ctx, int label_w, const char *label) {
    mu_layout_row(ctx, 2, (int[]){label_w, -1}, 0);
    mu_label(ctx, label);
}

static void probe_line(mu_Context *ctx, const connect_state *c) {
    char text[256], chip[96];
    mu_Color color = WIDGET_COLOR_DIM;
    if (!c->probing) {
        if (c->port < 0)
            snprintf(text, sizeof text, "No serial port found in /dev/serial/by-id.");
        else
            text[0] = '\0';
    } else if (c->probe.link == CH9329_LINK_OK) {
        view_chip(&c->probe, chip, sizeof chip);
        snprintf(text, sizeof text, "%s, %s", chip, c->probe.target_usb ? "target connected" : "target not connected");
        color = WIDGET_COLOR_OK;
    } else if (c->probe.link == CH9329_LINK_DOWN) {
        snprintf(text, sizeof text, "The serial port stopped working.");
        color = WIDGET_COLOR_ERROR;
    } else {
        snprintf(text, sizeof text, "Looking for the chip (trying %d baud). It answers once the target is on.",
                 c->probe.baud);
    }
    if (*text)
        widget_text(ctx, text, color);
}

static void known_setups(app *a, mu_Context *ctx, const app_state *s) {
    const config *cfg = s->cfg;
    if (!cfg->nsetups)
        return;
    widget_heading(ctx, "Known setups");
    int bw = widget_text_width(ctx, "Connect") + 4 * ctx->style->padding;
    for (int i = 0; i < cfg->nsetups; i++) {
        char label[256];
        app_setup_label(a, i, label, sizeof label);
        bool present = app_setup_present(a, i);
        const setup *st = &cfg->setups[i];
        if (st->width)
            snprintf(label + strlen(label), sizeof label - strlen(label), ", %dx%d@%d", st->width, st->height,
                     st->fps);
        mu_push_id(ctx, &i, sizeof i);
        widget_row_right(ctx, 2, bw);
        widget_label(ctx, label, present ? ctx->style->colors[MU_COLOR_TEXT] : WIDGET_COLOR_DIM);
        if (present) {
            if (mu_button(ctx, "Connect")) {
                mu_pop_id(ctx);
                app_connect_setup(a, i);
                return; // the list changed order
            }
        } else {
            mu_label(ctx, "");
        }
        if (mu_button(ctx, "Delete")) {
            mu_pop_id(ctx);
            app_delete_setup(a, i);
            return;
        }
        mu_pop_id(ctx);
    }
}

void view_connect(app *a, mu_Context *ctx) {
    const app_state *s = app_get_state(a);
    const connect_state *c = &s->connect;
    const devscan_result *d = s->devs;
    int em = widget_text_width(ctx, "m");
    int row = view_row_height(ctx) + ctx->style->spacing;
    int rows = 16 + (s->cfg->nsetups ? s->cfg->nsetups + 1 : 0);
    mu_Rect r = widget_fit(ctx, "Connect", 42 * em, rows * row + ctx->style->title_height, s->win_w, s->win_h);
    if (!widget_begin_panel(ctx, "Connect", r, WIDGET_PANEL_BASE))
        return;
    int label_w = 9 * em;

    widget_heading(ctx, "Capture card");
    static item_list cards, sizes, rates, ports;
    cards.n = sizes.n = rates.n = ports.n = 0;
    for (int i = 0; i < d->ncards; i++)
        add(&cards, "%s (%s)", d->cards[i].name, node_name(d->cards[i].node));
    field_row(ctx, label_w, "Device");
    int sel = c->card;
    if (widget_dropdown(ctx, "card", cards.items, cards.n, &sel))
        app_select_card(a, sel);
    if (!d->ncards) {
        mu_layout_row(ctx, 1, (int[]){-1}, 0);
        widget_label(ctx, "No capture card found in /dev/v4l/by-id.", WIDGET_COLOR_DIM);
    }

    for (int i = 0; i < c->nsizes; i++)
        add(&sizes, "%dx%d", c->sizes[i].width, c->sizes[i].height);
    for (int i = 0; i < c->nrates; i++)
        add(&rates, "%d fps", c->rates[i]);
    mu_layout_row(ctx, 4, (int[]){label_w, 12 * em, 7 * em, -1}, 0);
    mu_label(ctx, "Resolution");
    sel = c->size;
    if (widget_dropdown(ctx, "size", sizes.items, sizes.n, &sel))
        app_select_size(a, sel);
    mu_label(ctx, "Frame rate");
    sel = c->rate;
    if (widget_dropdown(ctx, "rate", rates.items, rates.n, &sel))
        app_select_rate(a, sel);
    if (c->choice_ok) {
        mu_layout_row(ctx, 1, (int[]){-1}, 0);
        widget_label(ctx, c->choice.note, WIDGET_COLOR_DIM);
    }

    widget_heading(ctx, "Serial port");
    for (int i = 0; i < d->nports; i++)
        add(&ports, "%s (%s)", d->ports[i].name, node_name(d->ports[i].node));
    field_row(ctx, label_w, "Device");
    sel = c->port;
    if (widget_dropdown(ctx, "port", ports.items, ports.n, &sel))
        app_select_port(a, sel);
    probe_line(ctx, c);

    widget_gap(ctx);
    mu_layout_row(ctx, 1, (int[]){-1}, 0);
    if (widget_button(ctx, "Connect", c->card >= 0 && c->port >= 0 && c->choice_ok))
        app_connect_selected(a);
    if (*c->error)
        widget_text(ctx, c->error, WIDGET_COLOR_ERROR);
    widget_gap(ctx);

    known_setups(a, ctx, s);

    widget_gap(ctx);
    char hint[96];
    snprintf(hint, sizeof hint, "%s+/ lists the keyboard shortcuts.", s->host_name);
    widget_row_right(ctx, 2, 10 * em);
    widget_label(ctx, hint, WIDGET_COLOR_DIM);
    if (mu_button(ctx, "Shortcuts"))
        app_do(a, ACTION_SHORTCUTS);
    if (mu_button(ctx, "Settings"))
        app_do(a, ACTION_SETTINGS);
    mu_end_window(ctx);
}
