#include "build_config.h"

#include <math.h>

#include <SDL3/SDL.h>

#include "ui.h"

#define FONT_ENV "UVC_KVM_VIEWER_FONT" // overrides the font path chosen at build time

static const char *font_path(void)
{
    const char *path = SDL_getenv(FONT_ENV);
    return path && *path ? path : FONT_PATH;
}

static float display_scale(SDL_Window *window)
{
    float scale = SDL_GetWindowDisplayScale(window);
    return scale > 0.0f ? scale : 1.0f;
}

static int px(int v, float scale)
{
    return (int)lroundf((float)v * scale);
}

static void build_frame(mu_Context *ctx, float scale, int *clicks)
{
    char buf[64];

    mu_begin(ctx);
    // microui only uses the rect when the window first opens.
    mu_Rect rect = mu_rect(px(20, scale), px(20, scale), px(320, scale), px(180, scale));
    if (mu_begin_window_ex(ctx, "Hello", rect, MU_OPT_NOCLOSE)) {
        mu_layout_row(ctx, 1, (int[]){-1}, 0);
        mu_label(ctx, "Hello, world!");
        if (mu_button(ctx, "Click me"))
            (*clicks)++;
        SDL_snprintf(buf, sizeof buf, "Clicked %d times", *clicks);
        mu_label(ctx, buf);
        SDL_snprintf(buf, sizeof buf, "Video driver: %s", SDL_GetCurrentVideoDriver());
        mu_label(ctx, buf);
        mu_end_window(ctx);
    }
    mu_end(ctx);
}

int main(void)
{
    int status = 1;
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    ui *u = nullptr;

    SDL_SetAppMetadata(APP_NAME, APP_VERSION, APP_ID); // also the Wayland app_id
    // SDL picks XWayland on compositors without the fifo-v1 protocol (such as niri), which
    // adds a copy per frame and blurs at fractional scales. Prefer Wayland anyway. The
    // SDL_VIDEO_DRIVER environment variable still overrides this.
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return 1;
    }
    if (!SDL_CreateWindowAndRenderer(APP_NAME, 800, 500, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY,
                                     &window, &renderer)) {
        SDL_Log("Cannot create window: %s", SDL_GetError());
        goto out;
    }
    SDL_SetRenderVSync(renderer, 1);

    float scale = display_scale(window);
    const char *font = font_path();
    u = ui_create(renderer, font, scale);
    if (!u) {
        SDL_Log("Cannot load font %s: %s (set %s to override)", font, SDL_GetError(), FONT_ENV);
        goto out;
    }

    // Only redraw after events: nothing changes on its own yet.
    int clicks = 0;
    bool running = true;
    while (running) {
        build_frame(ui_context(u), scale, &clicks);
        SDL_SetRenderDrawColor(renderer, 20, 20, 20, 255);
        SDL_RenderClear(renderer);
        ui_draw(u);
        SDL_RenderPresent(renderer);

        SDL_Event e;
        if (!SDL_WaitEvent(&e)) {
            SDL_Log("SDL_WaitEvent: %s", SDL_GetError());
            goto out;
        }
        do {
            switch (e.type) {
            case SDL_EVENT_QUIT: running = false; break;
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                scale = display_scale(window);
                ui_set_scale(u, scale);
                break;
            default: ui_handle_event(u, &e); break;
            }
        } while (SDL_PollEvent(&e));
    }
    status = 0;

out:
    ui_destroy(u);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
