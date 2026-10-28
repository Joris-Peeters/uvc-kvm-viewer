// Widgets microui lacks, shared by the views: fixed panels, dropdowns, tooltips, disabled and
// coloured controls.
#ifndef WIDGETS_H
#define WIDGETS_H

#include "microui.h"

#define WIDGET_COLOR_ERROR ((mu_Color){255, 120, 105, 255})
#define WIDGET_COLOR_OK ((mu_Color){130, 215, 130, 255})
#define WIDGET_COLOR_DIM ((mu_Color){135, 135, 135, 255})
#define WIDGET_COLOR_LED_ON ((mu_Color){120, 220, 120, 255})

typedef enum {
    WIDGET_PANEL_OVERLAY, // a titled window that takes input
    WIDGET_PANEL_TOAST,   // no title, no interaction
    WIDGET_PANEL_BAR,     // no title, no scrollbars
    WIDGET_PANEL_PLAIN,   // no title, scrolls if needed
} widget_panel;

// Begins a root window at exactly rect, every frame, whatever the user did to it.
bool widget_begin_panel(mu_Context *ctx, const char *name, mu_Rect rect, widget_panel kind);

// The rect of a w x h panel centred in a win_w x win_h window, shrunk to fit with a margin.
mu_Rect widget_centered(mu_Context *ctx, int w, int h, int win_w, int win_h);

// Like widget_centered, but as tall as the titled panel's content was in the last frame;
// guess_h until it has been drawn once.
mu_Rect widget_fit(mu_Context *ctx, const char *name, int w, int guess_h, int win_w, int win_h);

// How many lines mu_text needs for text at this width, and the height of a panel holding it.
int widget_text_lines(mu_Context *ctx, const char *text, int width);
int widget_text_height(mu_Context *ctx, const char *text, int width);

// A button that opens a list. Returns true when the user picked a different item.
bool widget_dropdown(mu_Context *ctx, const char *id, const char *const *items, int n, int *selected);

// A button that does nothing and looks greyed out when disabled.
bool widget_button(mu_Context *ctx, const char *label, bool enabled);

// A label in a colour.
void widget_label(mu_Context *ctx, const char *text, mu_Color color);

// Shows text next to the pointer while the last control is hovered.
void widget_tooltip(mu_Context *ctx, const char *text);

// Text width in pixels, for layouts.
int widget_text_width(mu_Context *ctx, const char *text);

#endif
