#include "ui.h"

#include <math.h>

#include <SDL3_ttf/SDL_ttf.h>

#define FONT_SIZE 15.0f   // points at scale 1
#define SCROLL_STEP 30.0f // pixels per wheel notch at scale 1
#define UNCLIPPED 0x1000000 // width of the clip rect microui uses to turn clipping off

struct ui {
    mu_Context mu; // over 256 KiB, which is why ui is heap-allocated
    mu_Style base_style; // microui's default style, at scale 1
    float scale;
    SDL_Renderer *renderer;
    TTF_Font *font;
    TTF_TextEngine *engine;
    TTF_Text *text; // reused for every string drawn
};

static int text_width(mu_Font font, const char *str, int len)
{
    // microui passes -1 for a null-terminated string, SDL3_ttf takes 0.
    if (len == 0)
        return 0;
    int w = 0, h = 0;
    TTF_GetStringSize(font, str, len < 0 ? 0 : (size_t)len, &w, &h);
    return w;
}

static int text_height(mu_Font font)
{
    return TTF_GetFontHeight(font);
}

ui *ui_create(SDL_Renderer *renderer, const char *font_path, float scale)
{
    if (!TTF_Init())
        return nullptr;
    ui *u = SDL_calloc(1, sizeof *u);
    if (!u) {
        TTF_Quit();
        return nullptr;
    }
    u->renderer = renderer;
    u->font = TTF_OpenFont(font_path, FONT_SIZE * scale);
    if (!u->font)
        goto fail;
    u->engine = TTF_CreateRendererTextEngine(renderer);
    if (!u->engine)
        goto fail;
    u->text = TTF_CreateText(u->engine, u->font, "", 0);
    if (!u->text)
        goto fail;

    mu_init(&u->mu);
    u->mu.text_width = text_width;
    u->mu.text_height = text_height;
    u->mu.style->font = u->font;
    u->base_style = *u->mu.style;
    ui_set_scale(u, scale);
    return u;

fail:
    ui_destroy(u);
    return nullptr;
}

void ui_destroy(ui *u)
{
    if (!u)
        return;
    if (u->text)
        TTF_DestroyText(u->text);
    if (u->engine)
        TTF_DestroyRendererTextEngine(u->engine);
    if (u->font)
        TTF_CloseFont(u->font);
    SDL_free(u);
    TTF_Quit();
}

mu_Context *ui_context(ui *u)
{
    return &u->mu;
}

static int scaled(int v, float scale)
{
    return (int)lroundf((float)v * scale);
}

void ui_set_scale(ui *u, float scale)
{
    if (scale <= 0.0f)
        scale = 1.0f;
    u->scale = scale;
    TTF_SetFontSize(u->font, FONT_SIZE * scale);

    const mu_Style *b = &u->base_style;
    mu_Style *s = u->mu.style;
    s->size = mu_vec2(scaled(b->size.x, scale), scaled(b->size.y, scale));
    s->padding = scaled(b->padding, scale);
    s->spacing = scaled(b->spacing, scale);
    s->indent = scaled(b->indent, scale);
    s->title_height = scaled(b->title_height, scale);
    s->scrollbar_size = scaled(b->scrollbar_size, scale);
    s->thumb_size = scaled(b->thumb_size, scale);
}

static int mouse_button(Uint8 button)
{
    switch (button) {
    case SDL_BUTTON_LEFT: return MU_MOUSE_LEFT;
    case SDL_BUTTON_RIGHT: return MU_MOUSE_RIGHT;
    case SDL_BUTTON_MIDDLE: return MU_MOUSE_MIDDLE;
    default: return 0;
    }
}

static int key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_LSHIFT:
    case SDLK_RSHIFT: return MU_KEY_SHIFT;
    case SDLK_LCTRL:
    case SDLK_RCTRL: return MU_KEY_CTRL;
    case SDLK_LALT:
    case SDLK_RALT: return MU_KEY_ALT;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return MU_KEY_RETURN;
    case SDLK_BACKSPACE: return MU_KEY_BACKSPACE;
    default: return 0;
    }
}

void ui_handle_event(ui *u, const SDL_Event *event)
{
    mu_Context *ctx = &u->mu;
    SDL_Event e = *event;
    SDL_ConvertEventToRenderCoordinates(u->renderer, &e); // window coordinates to pixels

    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION:
        mu_input_mousemove(ctx, (int)e.motion.x, (int)e.motion.y);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        int button = mouse_button(e.button.button);
        if (!button)
            break;
        if (e.button.down)
            mu_input_mousedown(ctx, (int)e.button.x, (int)e.button.y, button);
        else
            mu_input_mouseup(ctx, (int)e.button.x, (int)e.button.y, button);
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        // SDL's positive y is away from the user, microui's scrolls the content down.
        float step = SCROLL_STEP * u->scale;
        mu_input_scroll(ctx, (int)(e.wheel.x * step), (int)(-e.wheel.y * step));
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        mu_input_text(ctx, e.text.text);
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        int k = key(e.key.key);
        if (!k)
            break;
        if (e.key.down)
            mu_input_keydown(ctx, k);
        else
            mu_input_keyup(ctx, k);
        break;
    }
    default: break;
    }
}

static void set_color(SDL_Renderer *r, mu_Color c)
{
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
}

static void set_clip(SDL_Renderer *r, mu_Rect rect)
{
    if (rect.w >= UNCLIPPED) {
        SDL_SetRenderClipRect(r, nullptr);
        return;
    }
    SDL_Rect clip = {rect.x, rect.y, rect.w, rect.h};
    SDL_SetRenderClipRect(r, &clip);
}

static void fill_rect(SDL_Renderer *r, mu_Rect rect, mu_Color color)
{
    SDL_FRect f = {(float)rect.x, (float)rect.y, (float)rect.w, (float)rect.h};
    set_color(r, color);
    SDL_RenderFillRect(r, &f);
}

static void draw_text(ui *u, const char *str, int x, int y, mu_Color color)
{
    TTF_SetTextString(u->text, str, 0);
    TTF_SetTextColor(u->text, color.r, color.g, color.b, color.a);
    TTF_DrawRendererText(u->text, (float)x, (float)y);
}

static void draw_icon(ui *u, int id, mu_Rect rect, mu_Color color)
{
    if (id == MU_ICON_CHECK) {
        int inset = rect.h / 4;
        fill_rect(u->renderer, mu_rect(rect.x + inset, rect.y + inset, rect.w - 2 * inset, rect.h - 2 * inset),
                  color);
        return;
    }

    const char *glyph;
    switch (id) {
    case MU_ICON_CLOSE: glyph = "×"; break;     // multiplication sign
    case MU_ICON_COLLAPSED: glyph = "+"; break;
    case MU_ICON_EXPANDED: glyph = "−"; break;  // minus sign
    default: return;
    }
    int w = 0, h = 0;
    TTF_SetTextString(u->text, glyph, 0);
    TTF_GetTextSize(u->text, &w, &h);
    draw_text(u, glyph, rect.x + (rect.w - w) / 2, rect.y + (rect.h - h) / 2, color);
}

void ui_draw(ui *u)
{
    SDL_Renderer *r = u->renderer;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND); // microui colors have alpha

    mu_Command *cmd = nullptr;
    while (mu_next_command(&u->mu, &cmd)) {
        switch (cmd->type) {
        case MU_COMMAND_CLIP: set_clip(r, cmd->clip.rect); break;
        case MU_COMMAND_RECT: fill_rect(r, cmd->rect.rect, cmd->rect.color); break;
        case MU_COMMAND_TEXT: draw_text(u, cmd->text.str, cmd->text.pos.x, cmd->text.pos.y, cmd->text.color); break;
        case MU_COMMAND_ICON: draw_icon(u, cmd->icon.id, cmd->icon.rect, cmd->icon.color); break;
        default: break;
        }
    }
    SDL_SetRenderClipRect(r, nullptr);
}

bool ui_hit(ui *u, float x, float y)
{
    // The root list of the last frame stays valid until the next mu_begin.
    for (int i = 0; i < u->mu.root_list.idx; i++) {
        mu_Rect r = u->mu.root_list.items[i]->rect;
        if (x >= (float)r.x && y >= (float)r.y && x < (float)(r.x + r.w) && y < (float)(r.y + r.h))
            return true;
    }
    return false;
}

float ui_scale(ui *u)
{
    return u->scale;
}
