// microui on SDL3: feeds it SDL events and draws its commands with SDL_Renderer, using
// SDL3_ttf for text.
//
// microui works in render output pixels, so text stays sharp at any display scale. The font
// size and the style metrics follow the scale given to ui_create and ui_set_scale.
#ifndef UI_H
#define UI_H

#include <SDL3/SDL.h>

#include "microui.h"

typedef struct ui ui;

// Loads the font and sets up microui. Returns nullptr on failure; see SDL_GetError().
ui *ui_create(SDL_Renderer *renderer, const char *font_path, float scale);

void ui_destroy(ui *u);

// The context to build each frame with, between mu_begin and mu_end.
mu_Context *ui_context(ui *u);

// Call when the window's display scale changes, from SDL_GetWindowDisplayScale.
void ui_set_scale(ui *u, float scale);

// Passes mouse, wheel, text and the keys microui uses on to it. Other events are ignored.
void ui_handle_event(ui *u, const SDL_Event *event);

// Draws the frame built since the last mu_begin. Leaves the clip rect unset.
void ui_draw(ui *u);

// Whether a window of the last frame covers this point, in render coordinates. Mouse events
// there are for the UI, not the target.
bool ui_hit(ui *u, float x, float y);

float ui_scale(ui *u);

#endif
