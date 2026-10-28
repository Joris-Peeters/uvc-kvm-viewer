// Info overlay: live values for bug reports, with a Copy button.
#include <SDL3_ttf/SDL_ttf.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "build_config.h"
#include "views.h"
#include "widgets.h"

typedef struct {
    char buf[4096];
    size_t len;
} text;

[[gnu::format(printf, 2, 3)]] static void line(text *t, const char *fmt, ...) {
    if (t->len >= sizeof t->buf - 1)
        return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(t->buf + t->len, sizeof t->buf - t->len, fmt, ap);
    va_end(ap);
    if (n > 0)
        t->len = mu_min(t->len + (size_t)n, sizeof t->buf - 2);
    t->buf[t->len++] = '\n';
    t->buf[t->len] = '\0';
}

static const char *link_state(const app_state *s) {
    if (!s->have_link)
        return "not open";
    switch (s->link.link) {
    case CH9329_LINK_OK: return "connected";
    case CH9329_LINK_DOWN: return "serial port lost";
    default: return s->link_was_ok ? "lost, probing" : "waiting for target, probing";
    }
}

static const char *capture_state_name(capture_state st) {
    switch (st) {
    case CAPTURE_STARTING: return "starting";
    case CAPTURE_STREAMING: return "streaming";
    case CAPTURE_NO_SIGNAL: return "no signal";
    default: return "lost";
    }
}

static void build(const app_state *s, text *t) {
    int v = SDL_GetVersion(), tv = TTF_Version();
    line(t, "App");
    line(t, "  %s %s", APP_NAME, APP_VERSION);
    line(t, "  SDL %d.%d.%d, SDL3_ttf %d.%d.%d", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v),
         SDL_VERSIONNUM_MICRO(v), SDL_VERSIONNUM_MAJOR(tv), SDL_VERSIONNUM_MINOR(tv), SDL_VERSIONNUM_MICRO(tv));
    line(t, "  Video driver %s, renderer %s", SDL_GetCurrentVideoDriver(),
         s->renderer_name ? s->renderer_name : "?");

    line(t, "Capture card");
    const setup *st = s->setup;
    if (s->card) {
        line(t, "  %s", s->card->name);
        line(t, "  %s", s->card->path);
        line(t, "  USB %s, %d Mbit/s", *s->card->usb_id ? s->card->usb_id : "?", s->card->speed_mbps);
    } else if (st) {
        line(t, "  %s (not plugged in)", st->video);
    }
    if (s->have_capture) {
        const capture_status *c = &s->capture;
        char fourcc[5];
        line(t, "  %s %dx%d, requested %d fps, measured %.1f fps, %s", format_name(c->fourcc, fourcc), c->width,
             c->height, format_fps(c->interval), (double)c->fps, capture_state_name(c->state));
        line(t, "  %llu frames, %llu dropped, %llu corrupt", (unsigned long long)c->frames,
             (unsigned long long)c->dropped, (unsigned long long)c->errors);
    }

    line(t, "Keyboard/mouse link");
    if (st)
        line(t, "  %s", st->serial);
    if (s->have_link) {
        const ch9329_status *l = &s->link;
        char chip[96];
        view_chip(l, chip, sizeof chip);
        if (l->link == CH9329_LINK_OK || l->version)
            line(t, "  %s", chip);
        line(t, "  Baud rate %d, %s", l->baud, l->baud_fixed ? "fixed in the config" : "detected");
        line(t, "  State: %s", link_state(s));
        line(t, "  Target USB: %s", l->target_usb ? "enumerated" : "not enumerated");
        line(t, "  LEDs: Num %s, Caps %s, Scroll %s", l->leds & CH9329_LED_NUM ? "on" : "off",
             l->leds & CH9329_LED_CAPS ? "on" : "off", l->leds & CH9329_LED_SCROLL ? "on" : "off");
        line(t, "  Round trip %.1f ms, %u errors, %u timeouts", (double)l->rtt_us / 1000, l->errors, l->timeouts);
        if (l->work_mode >= 0)
            line(t, "  Work mode %d", l->work_mode);
    } else {
        line(t, "  State: %s", s->link_error);
    }

    line(t, "Audio");
    if (s->have_audio) {
        line(t, "  On: %s, %d Hz, %d channels", s->audio.recording, s->audio.rate, s->audio.channels);
        line(t, "  Playback: %s", s->audio.playback);
    } else if (!s->cfg->settings.audio) {
        line(t, "  Off");
    } else {
        line(t, "  Off: %s", *s->audio_error ? s->audio_error : "no capture card");
    }
}

void view_info(app *a, mu_Context *ctx) {
    const app_state *s = app_get_state(a);
    static text t;
    t.len = 0;
    t.buf[0] = '\0';
    build(s, &t);
    int em = widget_text_width(ctx, "m");
    int w = 44 * em;
    int h = widget_text_height(ctx, t.buf, w - 4 * ctx->style->padding) + 2 * view_row_height(ctx) +
            ctx->style->title_height + 4 * ctx->style->padding;
    if (!widget_begin_panel(ctx, "Info", widget_centered(ctx, w, h, s->win_w, s->win_h), WIDGET_PANEL_OVERLAY))
        return;
    mu_layout_row(ctx, 1, (int[]){-1}, 0);
    mu_text(ctx, t.buf);
    mu_layout_row(ctx, 3, (int[]){-(20 * em + 2 * ctx->style->spacing), 10 * em, 10 * em}, 0);
    mu_label(ctx, "");
    if (mu_button(ctx, "Copy"))
        app_set_clipboard(a, t.buf);
    if (mu_button(ctx, "Close"))
        app_close_overlay(a);
    mu_end_window(ctx);
}
