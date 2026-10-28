// The views: one draw function each. They read app_state and call app functions; they never
// touch devices or files.
#ifndef VIEWS_H
#define VIEWS_H

#include "app.h"
#include "microui.h"

void view_connect(app *a, mu_Context *ctx);
void view_toolbar(app *a, mu_Context *ctx);
void view_banners(app *a, mu_Context *ctx);
void view_settings(app *a, mu_Context *ctx);
void view_extra_keys(app *a, mu_Context *ctx);
void view_info(app *a, mu_Context *ctx);
void view_shortcuts(app *a, mu_Context *ctx);
void view_confirm_power(app *a, mu_Context *ctx);

// The toolbar's height in pixels when shown.
int view_toolbar_height(mu_Context *ctx);

// "CH9329 V1.8, 115200 baud", for the connect panel, the toolbar and the info overlay.
void view_chip(const ch9329_status *s, char *buf, size_t n);

// The height of a row of controls.
int view_row_height(mu_Context *ctx);

// Lays out a row of equal columns across the current container.
void view_grid_row(mu_Context *ctx, int columns);

#endif
