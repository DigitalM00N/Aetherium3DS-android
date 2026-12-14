#include "lang.h"
#include "ui_top.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#include "codex.h"
#include "ui.h"

#define TOAST_TIME 2.8f
#define POP_TIME   0.4f

typedef enum { TOP_WELCOME, TOP_NEW, TOP_KNOWN, TOP_LATEST, TOP_HINT, TOP_TOUCHED, TOP_WOVEN } TopMode;

static const GameState* s_game;
static const HintState* s_hints;
static TopMode s_mode = TOP_WELCOME;
static ElementId s_result, s_a, s_b;
static float s_anim;  // seconds since the panel changed
static int s_gain;     // Aether just earned (or spent, < 0), shown beside the counter
static float s_gain_t;
static int s_last_aether;  // the amount last frame: any change shows as a gain or a spend
#define GAIN_TIME 1.4f
static char s_toast[96*3];
static float s_toast_t;

void ui_top_init(const GameState* g, const HintState* h)
{
    s_game = g;
    s_hints = h;
    s_last_aether = g->aether;
    s_gain_t = 0;
    s_mode = TOP_WELCOME;
    s_anim = 0;
    s_toast_t = 0;
}

void ui_top_toast(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(s_toast, sizeof(s_toast), tr(fmt), args);
    va_end(args);
    s_toast_t = TOAST_TIME;
}

void ui_top_on_combine(CombineOutcome outcome, ElementId a, ElementId b, ElementId result)
{
    if (outcome == COMBINE_NOTHING) {
        ui_top_toast("%s + %s: nothing happens.", element_name(a), element_name(b));
        return;
    }
    s_mode = outcome == COMBINE_NEW ? TOP_NEW : TOP_KNOWN;
    s_result = result;
    s_a = a;
    s_b = b;
    s_anim = 0;
    if (outcome == COMBINE_NEW && game_complete(s_game))
        ui_top_toast("Every element discovered - for now!");
}

void ui_top_on_woven(ElementId e, ElementId a, ElementId b)
{
    s_mode = TOP_WOVEN;
    s_result = e;
    s_a = a;
    s_b = b;
    s_anim = 0;
}

void ui_top_on_touch(ElementId e)
{
    if (!element_info(e))
        return;
    if ((s_mode == TOP_NEW || s_mode == TOP_WOVEN || s_mode == TOP_TOUCHED) && s_result == e)
        return;  // already showing it (a new discovery keeps its banner)
    int r;
    s_mode = TOP_TOUCHED;
    s_result = e;
    s_a = s_b = ELEMENT_NONE;  // a base element: no recipe
    if (element_is_woven(e)) {
        s_a = s_game->woven[woven_index(e)].a;
        s_b = s_game->woven[woven_index(e)].b;
    } else if (codex_found_recipes_for(s_game, e, &r, 1) > 0) {
        s_a = recipe_a(r);
        s_b = recipe_b(r);
    }
    s_anim = 0;
}

void ui_top_show_latest(ElementId e)
{
    int cursor = 0;
    ElementId a, b;
    if (!element_valid(e) || !element_next_recipe_for(e, &cursor, &a, &b))
        return;  // base elements have no recipe: keep the welcome panel
    s_mode = TOP_LATEST;
    s_result = e;
    s_a = a;
    s_b = b;
    s_anim = 0;
}

void ui_top_show_hint(ElementId target, ElementId a, ElementId b)
{
    s_mode = TOP_HINT;
    s_result = target;
    s_a = a;
    s_b = b;
    s_anim = 0;
}

static void draw_hint(void)
{
    const ElementInfo* e = &g_elements[s_result];
    float icx = 72, icy = 122;
    gfx_text(200, 44, 13, T_INK_RED, TEXT_CENTER, "HINT");
    ui_icon_disc(icx, icy);
    gfx_icon_silhouette(s_result, icx, icy, 2.0f, ui_mix(T_PARCH_RIM, T_INK_DIM, ui_pulse(3.0f)));
    gfx_text(icx, icy - 16, 32, T_PARCH, TEXT_CENTER, "?");

    float x = 124;
    gfx_text(x, 64, 13, T_INK_DIM, TEXT_LEFT, "You can make");
    gfx_text(x, 80, 24, T_INK, TEXT_LEFT, "%s", e->name);
    gfx_text(x, 116, 13, T_INK_DIM, TEXT_LEFT, "Try combining:");
    if (s_b != ELEMENT_NONE)
        gfx_text(x, 134, 16, T_INK_RED, TEXT_LEFT, "%s + %s", element_name(s_a), element_name(s_b));
    else
        gfx_text(x, 134, 16, T_INK_RED, TEXT_LEFT, "%s + ?", element_name(s_a));
    if (s_b == ELEMENT_NONE)
        gfx_text(x, 166, 11, T_INK_DIM, TEXT_LEFT, "Use another hint to see the whole recipe.");
}

void ui_top_update(float dt)
{
    s_anim += dt;
    if (s_gain_t > 0)
        s_gain_t -= dt;
    int d = s_game->aether - s_last_aether;
    if (d != 0) {  // a spend and an earning close together show apart, not netted
        bool same = s_gain_t > 0 && (s_gain > 0) == (d > 0);
        s_gain = (same ? s_gain : 0) + d;
        s_gain_t = GAIN_TIME;
        s_last_aether = s_game->aether;
    }
    if (s_toast_t > 0)
        s_toast_t -= dt;
}

static float ease_out_back(float x)
{
    const float c1 = 1.70158f, c3 = c1 + 1;
    float t = x - 1;
    return 1 + c3 * t * t * t + c1 * t * t;
}

static void draw_rays(float cx, float cy, float r, float angle, u32 inner, u32 outer)
{
    const int n = 12;
    for (int i = 0; i < n; i++) {
        float a0 = angle + i * 6.2831853f / n;
        float a1 = a0 + 0.22f;
        C2D_DrawTriangle(cx, cy, inner,
                         cx + cosf(a0) * r, cy + sinf(a0) * r, outer,
                         cx + cosf(a1) * r, cy + sinf(a1) * r, outer, 0.5f);
    }
}

static void draw_welcome(void)
{
    gfx_text(200, 56, 13, T_INK_RED, TEXT_CENTER, "COMBINE THE ELEMENTS");
    static const ElementId base[] = { EL_FIRE, EL_WATER, EL_EARTH, EL_AIR };
    for (int i = 0; i < 4; i++) {
        float x = 200 - 2 * 56 + i * 56 + 28;
        gfx_icon_centered(base[i], x, 104, 1.0f);
        gfx_text(x, 124, 11, T_INK_DIM, TEXT_CENTER, "%s", g_elements[base[i]].name);
    }
    gfx_text(200, 150, 13, T_INK, TEXT_CENTER, "Drag an element up from the palette onto");
    gfx_text(200, 167, 13, T_INK, TEXT_CENTER, "another one to see what they make.");
}

static void draw_result(void)
{
    const ElementInfo* e = element_info(s_result);
    bool woven = element_is_woven(s_result);
    bool is_new = s_mode == TOP_NEW || s_mode == TOP_WOVEN;
    float icx = 72, icy = 122;

    if (is_new) {
        float glow = s_anim < 1.0f ? 1.0f : 0.6f;
        float spin = s_anim * 0.6f;
        if (s_mode == TOP_WOVEN) {
            gfx_text(200, 44, 13, T_AETHER_INK, TEXT_CENTER, "NEWLY WOVEN!");
            draw_rays(icx, icy, 54, spin, T_AETHER_GLOW_A((u8)(200 * glow)), T_AETHER_GLOW_A(0));
        } else {
            gfx_text(200, 44, 13, T_INK_RED, TEXT_CENTER, "NEW DISCOVERY!");
            draw_rays(icx, icy, 54, spin, T_RAYS_A((u8)(170 * glow)), T_RAYS_A(0));
        }
    } else if (s_mode != TOP_TOUCHED) {
        gfx_text(200, 44, 12, woven ? T_AETHER_INK : T_INK_DIM, TEXT_CENTER,
                 woven ? "WOVEN ELEMENT" : s_mode == TOP_LATEST ? "LATEST DISCOVERY" : "ALREADY DISCOVERED");
    }
    ui_icon_disc(icx, icy);

    float scale = 2.0f;
    if (is_new && s_anim < POP_TIME)
        scale = 2.0f * ease_out_back(s_anim / POP_TIME);
    if (scale > 0.05f)
        gfx_icon_centered(s_result, icx, icy, scale);

    float x = 124;
    gfx_text(x, 62, 24, T_INK, TEXT_LEFT, "%s", e->name);
    ui_chip(x, 94, e->category);
    const char* by = game_woven_by(s_game, s_result);
    bool pair = s_a != ELEMENT_NONE && s_b != ELEMENT_NONE;
    if (pair)
        gfx_text(x, 114, 13, T_INK_RED, TEXT_LEFT, "%s + %s", element_name(s_a), element_name(s_b));
    else if (by)
        gfx_text(x, 114, 13, T_AETHER_INK, TEXT_LEFT, "Woven by %s", by);
    else
        gfx_text(x, 114, 13, T_INK_DIM, TEXT_LEFT, "A base element");
    gfx_text_wrap(x, 136, 13, T_INK, 244, e->description);
    if (pair && by)  // the recipe has the line under the name: the creator goes at the foot
        gfx_text(x, 186, 12, T_AETHER_INK, TEXT_LEFT, "Woven by %s", by);
}

void ui_top_draw_header(void)
{
    char note[96];
    snprintf(note, sizeof(note), tr("%d / %d discovered"), s_game->count, ELEMENT_COUNT);
    ui_top_draw_header_as("AETHERIUM", note, (float)s_game->count / ELEMENT_COUNT);
}

void ui_top_draw_header_as(const char* title, const char* note, float progress)
{
    ui_desk();
    ui_header(title, note, progress);
    float g = s_gain_t > 0 ? s_gain_t / GAIN_TIME : 0;
    ui_aether(LAYOUT_AETHER_X, LAYOUT_RIBBON_Y + 2, s_game->aether, s_gain > 0 && g > 0.6f ? (g - 0.6f) / 0.4f : 0,
              s_gain, g);
}

bool ui_top_draw_toast(void)
{
    if (s_toast_t <= 0)
        return false;
    u8 a = s_toast_t < 0.4f ? (u8)(255 * s_toast_t / 0.4f) : 255;
    ui_text_shadow(200, TOP_FOOTER_Y, 13, T_GLOW_A(a), TEXT_CENTER, "%s", s_toast);
    return true;
}

void ui_top_draw(void)
{
    ui_top_draw_header();

    ui_card(TOP_CARD_X, TOP_CARD_Y, TOP_CARD_W, TOP_CARD_H, 0);
    if (s_mode == TOP_WELCOME)
        draw_welcome();
    else if (s_mode == TOP_HINT)
        draw_hint();
    else
        draw_result();

    if (!ui_top_draw_toast()) {
        ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER,
                       "Y: hint (%d)   R: palette   START: menu",
                       s_hints ? s_hints->banked : 0);
    }
}
