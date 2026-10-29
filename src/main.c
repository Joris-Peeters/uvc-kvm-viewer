#include "build_config.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "app.h"
#include "config.h"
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

static void usage(FILE *out)
{
    fprintf(out, "Usage: %s [--help] [--version]\n\n"
                 "View and control another computer through a USB capture card and a CH9329\n"
                 "keyboard/mouse adapter. Everything else is set in the app and saved in\n"
                 "$XDG_CONFIG_HOME/uvc-kvm-viewer/config.ini.\n",
            "uvc-kvm-viewer");
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            usage(stdout);
            return 0;
        }
        if (!strcmp(argv[i], "--version")) {
            printf("%s %s\n", APP_NAME, APP_VERSION);
            return 0;
        }
        fprintf(stderr, "Unknown option: %s\n", argv[i]);
        usage(stderr);
        return 2;
    }

    int status = 1;
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    ui *u = nullptr;
    app *a = nullptr;

    SDL_SetAppMetadata(APP_NAME, APP_VERSION, APP_ID); // also the Wayland app_id
    // SDL picks XWayland on compositors without the fifo-v1 protocol (such as niri), which
    // adds a copy per frame and blurs at fractional scales. Prefer Wayland anyway. The
    // SDL_VIDEO_DRIVER environment variable still overrides this.
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    // Exclusive capture sends Alt+Tab to the target too. The host key is the way out.
    SDL_SetHint(SDL_HINT_ALLOW_ALT_TAB_WHILE_GRABBED, "0");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return 1;
    }

    window_state ws;
    state_load(&ws);
    if (!ws.width || !ws.height) {
        ws.width = 1280;
        ws.height = 720;
    }
    if (!SDL_CreateWindowAndRenderer(APP_NAME, ws.width, ws.height,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer)) {
        SDL_Log("Cannot create window: %s", SDL_GetError());
        goto out;
    }
    if (ws.has_position && strcmp(SDL_GetCurrentVideoDriver(), "wayland") != 0)
        SDL_SetWindowPosition(window, ws.x, ws.y);
    // No VSync: a present that waits for the display would hold up input handling, and on
    // Wayland the compositor never tears anyway. Frames are only drawn when something changed.
    SDL_SetRenderVSync(renderer, SDL_RENDERER_VSYNC_DISABLED);

    const char *font = font_path();
    u = ui_create(renderer, font, display_scale(window));
    if (!u) {
        SDL_Log("Cannot load font %s: %s (set %s to override)", font, SDL_GetError(), FONT_ENV);
        goto out;
    }

    a = app_create(window, renderer, u, &ws);
    app_start(a);
    while (app_running(a)) {
        app_render(a);
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, app_timeout_ms(a))) {
            app_tick(a);
            continue;
        }
        do
            app_handle_event(a, &e);
        while (app_running(a) && SDL_PollEvent(&e));
        app_tick(a);
    }
    app_window_state(a, &ws);
    if (!state_save(&ws))
        SDL_Log("Cannot save the window state: %s", strerror(errno));
    status = 0;

out:
    app_destroy(a); // releases everything on the target before closing the serial port
    ui_destroy(u);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
