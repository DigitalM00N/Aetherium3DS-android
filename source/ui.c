#include "lang.h"
#include "ui.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#include "battle.h"
#include "layout.h"

#define TAU 6.2831853f

typedef struct {
    float press, focus;   // animated 0..1
    bool press_on, focus_on;  // targets set while drawing
    float flash;          // a press played by ui_press
    float x, y, w, h;     // last drawn box, for touch
} CtlState;

static CtlState s_ctl[UI_ID_COUNT];
static float s_time;
static bool s_touch_held;
static touchPosition s_touch;

void ui_init(void)
{
    for (int i = 0; i < UI_ID_COUNT; i++)
        s_ctl[i] = (CtlState){ 0 };
}

void ui_input(u32 down, u32 held)
{
    s_touch_held = (held | down) & KEY_TOUCH;
    if (s_touch_held)
        hidTouchRead(&s_touch);
}

static float approach(float v, float target, float step)
{
    return v < target ? fminf(v + step, target) : fmaxf(v - step, target);
}

void ui_update(float dt)
{
    s_time += dt;
    for (int i = 0; i < UI_ID_COUNT; i++) {
        CtlState* c = &s_ctl[i];
        if (c->flash > 0)
            c->flash -= dt;
        bool p = c->press_on || c->flash > 0;
        c->press = approach(c->press, p ? 1 : 0, dt / (p ? T_PRESS_IN : T_PRESS_OUT));
        c->focus = approach(c->focus, c->focus_on ? 1 : 0, dt / T_FOCUS_TIME);
        c->press_on = c->focus_on = false;  // set again by this frame's draw
    }
}

float ui_pulse(float speed)
{
    return 0.5f + 0.5f * sinf(s_time * speed);
}

void ui_press(int id)
{
    if (id >= 0 && id < UI_ID_COUNT)
        s_ctl[id].flash = T_PRESS_IN + 0.06f;
}

// Records a control drawn this frame and returns its state.
static CtlState* track(int id, float x, float y, float w, float h, bool focus, bool enabled)
{
    if (id < 0 || id >= UI_ID_COUNT)
        return NULL;
    CtlState* c = &s_ctl[id];
    c->x = x, c->y = y, c->w = w, c->h = h;
    c->focus_on = focus;
    if (enabled && s_touch_held && s_touch.px >= x && s_touch.px < x + w && s_touch.py >= y && s_touch.py < y + h)
        c->press_on = true;
    return c;
}

static float press_of(const CtlState* c)
{
    return c ? c->press : 0;
}

static float focus_of(const CtlState* c, bool focus)
{
    if (!c)
        return focus ? 1 : 0;
    return c->focus;
}

// --- colour helpers -------------------------------------------------------------------------
static u32 lerp_color(u32 a, u32 b, float t);
static u32 rgb24_mix(u32 rgb, u32 other, float t, u8 alpha)
{
    float r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    float r2 = (other >> 16) & 0xFF, g2 = (other >> 8) & 0xFF, b2 = other & 0xFF;
    return RGBA((u8)(r + (r2 - r) * t), (u8)(g + (g2 - g) * t), (u8)(b + (b2 - b) * t), alpha);
}

static u32 with_alpha(u32 c, float a)
{
    u32 base = c & 0x00FFFFFF;  // ABGR
    float a0 = (c >> 24) & 0xFF;
    return base | ((u32)(a0 * fmaxf(0, fminf(1, a))) << 24);
}

u32 ui_mix(u32 a, u32 b, float t)
{
    return lerp_color(a, b, t);
}

static u32 lerp_color(u32 a, u32 b, float t)
{
    u8 r = (u8)((a & 0xFF) + (((int)(b & 0xFF) - (int)(a & 0xFF)) * t));
    u8 g = (u8)(((a >> 8) & 0xFF) + (((int)((b >> 8) & 0xFF) - (int)((a >> 8) & 0xFF)) * t));
    u8 bl = (u8)(((a >> 16) & 0xFF) + (((int)((b >> 16) & 0xFF) - (int)((a >> 16) & 0xFF)) * t));
    u8 al = (u8)(((a >> 24) & 0xFF) + (((int)((b >> 24) & 0xFF) - (int)((a >> 24) & 0xFF)) * t));
    return RGBA(r, g, bl, al);
}

// --- Surfaces ---------------------------------------------------------------------------------
static float hash01(u32 n)
{
    n = (n << 13) ^ n;
    n = n * (n * n * 15731u + 789221u) + 1376312589u;
    return (n & 0x7FFFFFFF) / 2147483648.0f;
}

void ui_desk(void)
{
    gfx_art(UI_ART_WOOD, 0, 0);
    // Dust motes drift up through the candle light.
    for (int i = 0; i < T_MOTES; i++) {
        float speed = 4 + hash01(i * 5 + 1) * 7;
        float y = fmodf(hash01(i * 5 + 2) * SCREEN_H - s_time * speed + 10 * SCREEN_H, SCREEN_H + 10) - 5;
        float x = hash01(i * 5 + 3) * TOP_W + sinf(s_time * 0.5f + i) * 6;
        float tw = 0.5f + 0.5f * sinf(s_time * (1 + hash01(i * 5 + 4)) + i * 1.7f);
        gfx_rect((int)x, (int)y, 1, 1, T_MOTE_A((u8)(50 + 110 * tw)));
    }
}

void ui_mat(void)
{
    gfx_art(UI_ART_FELT, 0, 0);
}

void ui_mat_part(float x, float y, float w, float h)
{
    gfx_art_part(UI_ART_FELT, x, y, w, h, x, y);
}

void ui_shelf(void)
{
    gfx_rect(0, TRAY_Y - 3, BOTTOM_W, 3, T_SHADOW_SOFT);
    gfx_art(UI_ART_SHELF, 0, TRAY_Y);
}

void ui_text_shadow(float x, float y, float size, u32 color, int align, const char* fmt, ...)
{
    char buf[160];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), tr(fmt), args);
    va_end(args);
    gfx_text(x + 1, y + 1, size, with_alpha(T_TEXT_SHADOW, ((color >> 24) & 0xFF) / 255.0f), align, "%s", buf);
    gfx_text(x, y, size, color, align, "%s", buf);
}

// Ribbon: a band with a notch cut into each end.
static void ribbon_shape(float x, float y, float w, float h, float n, u32 c)
{
    gfx_rect(x + n, y, w - 2 * n, h, c);
    float m = y + h / 2;
    gfx_triangle(x, y, x + n, y, x + n, m, c);
    gfx_triangle(x + n, m, x + n, y + h, x, y + h, c);
    gfx_triangle(x + w, y, x + w - n, y, x + w - n, m, c);
    gfx_triangle(x + w - n, m, x + w - n, y + h, x + w, y + h, c);
}

void ui_ribbon(float x, float y, float w, float h, const char* title, const char* note)
{
    const float n = 6;
    ribbon_shape(x + 1, y + 2, w, h, n, T_SHADOW);
    ribbon_shape(x - 1, y - 1, w + 2, h + 2, n, T_PARCH_RIM);
    ribbon_shape(x, y, w, h, n, T_PARCH);
    gfx_rect(x + n + 2, y + h - 2, w - 2 * n - 4, 1, T_PARCH_EDGE);
    if (title && title[0])
        gfx_text(x + 14, y + 2, h - 4 < 16 ? h - 4 : 16, T_INK_RED, TEXT_LEFT, "%s", title);
    if (note && note[0])
        gfx_text(x + w - 14, y + 2, h - 4 < 16 ? h - 4 : 16, T_INK_DIM, TEXT_RIGHT, "%s", note);
}

void ui_progress(float x, float y, float w, float t)
{
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    gfx_rrect(x, y, w, 5, 2, T_BRASS_DARK);
    gfx_rrect(x + 1, y + 1, w - 2, 3, 1, T_WOOD_DARK);
    float fw = (w - 2) * t;
    if (fw >= 2) {
        gfx_rrect(x + 1, y + 1, fw, 3, 1, T_BRASS);
        gfx_rect(x + 2, y + 1, fw - 2, 1, T_BRASS_LIGHT);
    }
}

void ui_header(const char* title, const char* note, float progress)
{
    ui_ribbon(LAYOUT_RIBBON_X, LAYOUT_RIBBON_Y, LAYOUT_RIBBON_W, LAYOUT_RIBBON_H, title, note);
    ui_progress(LAYOUT_PROGRESS_X, LAYOUT_PROGRESS_Y, LAYOUT_PROGRESS_W, progress);
}

static void gem(float cx, float cy, float w, float h)
{
    gfx_triangle(cx, cy - h - 1, cx - w - 1, cy, cx + w + 1, cy, T_AETHER_DARK);  // outline
    gfx_triangle(cx, cy + h + 1, cx - w - 1, cy, cx + w + 1, cy, T_AETHER_DARK);
    gfx_triangle(cx, cy - h, cx - w, cy, cx, cy, T_AETHER_LIGHT);  // lit upper-left facet
    gfx_triangle(cx, cy - h, cx, cy, cx + w, cy, T_AETHER);
    gfx_triangle(cx, cy + h, cx - w, cy, cx, cy, T_AETHER);
    gfx_triangle(cx, cy + h, cx, cy, cx + w, cy, T_AETHER_DARK);
}

#define PRICE_H    11
#define PRICE_TEXT 10  // the pixel font

float ui_price(float x, float y, int cost, bool afford)
{
    char buf[8];
    snprintf(buf, sizeof(buf), tr("%d"), cost);
    float w = gfx_text_width(PRICE_TEXT, buf) + 12;
    float x0 = (int)(x - w);
    gfx_rrect(x0, y, w, PRICE_H, 3, T_PRICE_BG);
    gem(x0 + 4.5f, y + PRICE_H / 2.0f, 2, 3);
    gfx_text(x0 + 9, y + 1, PRICE_TEXT, afford ? T_PRICE_INK : T_PRICE_SHORT, TEXT_LEFT, "%s", buf);
    return w;
}

void ui_chosen(float x, float y, float w, float h)
{
    gfx_rrect_line((int)x - 3, (int)y - 3, (int)w + 6, (int)h + 6, ((int)h + 6) / 2, 2, T_CHOSEN);
}

void ui_bolt(float cx, float cy, float s)
{
    // Two wedges meeting in the middle, as a zigzag; the dark copy below is its edge.
    for (int k = 0; k < 2; k++) {
        float ox = cx + (k ? 0 : 1), oy = cy + (k ? 0 : 1);
        u32 c = k ? T_ENERGY : T_ENERGY_DARK;
        gfx_triangle(ox + 2.5f * s, oy - 6.5f * s, ox - 3.5f * s, oy + 1.0f * s, ox + 1.2f * s, oy + 1.0f * s, c);
        gfx_triangle(ox - 2.5f * s, oy + 6.5f * s, ox + 3.5f * s, oy - 1.0f * s, ox - 1.2f * s, oy - 1.0f * s, c);
    }
    gfx_triangle(cx + 2.0f * s, cy - 5.0f * s, cx - 1.5f * s, cy, cx, cy, T_ENERGY_LIGHT);
}

void ui_energy(float x, float y, float w, float h, int energy, int max)
{
    x = (int)x, y = (int)y, w = (int)w, h = (int)h;
    gfx_rrect(x, y, w, h, h / 2, T_WELL_LIP);
    gfx_rrect(x + 1, y + 1, w - 2, h - 2, h / 2 - 1, T_WELL);
    ui_bolt(x + 10, y + h / 2, 1.0f);
    bool low = energy < BATTLE_CAST_ENERGY;
    gfx_text(x + 19, y + (h - 14) / 2, 14, low ? T_ENERGY_LOW : T_ENERGY_LIGHT, TEXT_LEFT, "%d", energy);
    float bx = x + 19 + 24, bw = w - 19 - 24 - 7;
    if (bw > 4) {
        float t = max > 0 ? (float)energy / max : 0;
        if (t > 1)
            t = 1;
        gfx_rrect(bx, y + h / 2 - 2, bw, 4, 2, T_WELL_DEEP);
        if (bw * t >= 2)
            gfx_rrect(bx, y + h / 2 - 2, bw * t, 4, 2, low ? T_ENERGY_LOW : T_ENERGY);
    }
}

static void aether_gem(float cx, float cy, float flash)
{
    const float w = 4, h = 6;
    if (flash > 0)
        gfx_circle(cx, cy, 6 + 3 * flash, T_AETHER_GLOW_A((u8)(150 * flash)));
    gem(cx, cy, w, h);
    gfx_rect((int)cx - 2, (int)cy - 3, 1, 1, T_SHEEN_A(230));
}

void ui_aether(float x, float y, int amount, float flash, int gain, float fade)
{
    char buf[16];
    snprintf(buf, sizeof(buf), tr("%d"), amount);
    float tw = gfx_text_width(14, buf), w = 9 + 4 + tw;
    float x0 = (int)(x - w / 2);
    aether_gem(x0 + 4, y + 7, flash);
    gfx_text(x0 + 13, y, 14, T_AETHER_INK, TEXT_LEFT, "%s", buf);
    if (gain != 0 && fade > 0) {
        float rise = (1 - fade) * 4 * (gain > 0 ? 1 : -1);  // earnings float up, spending sinks
        u8 a = (u8)(255 * (fade < 0.5f ? fade * 2 : 1));
        u32 ink = gain > 0 ? T_AETHER_INK : T_INK_RED;
        gfx_text(x0 + w + 5, y - rise, 14, (ink & 0x00FFFFFF) | ((u32)a << 24), TEXT_LEFT, "%+d", gain);
    }
}

static void pin(float x, float y)
{
    gfx_circle(x, y, T_PIN_R, T_BRASS_DARK);
    gfx_circle(x, y, T_PIN_R - 1, T_BRASS);
    gfx_rect((int)x - 1, (int)y - 1, 1, 1, T_BRASS_LIGHT);
}

void ui_card(float x, float y, float w, float h, int flags)
{
    x = (int)x, y = (int)y, w = (int)w, h = (int)h;
    gfx_rrect(x + 1, y + T_SHADOW_Y, w, h, T_R_CARD, T_SHADOW);
    gfx_rrect(x, y, w, h, T_R_CARD, T_PARCH_RIM);
    gfx_rrect(x + 1, y + 1, w - 2, h - 2, T_R_CARD - 1, T_PARCH);
    gfx_rrect_line(x + 3, y + 3, w - 6, h - 6, T_R_CARD - 2, 1, T_PARCH_EDGE);
    // Folded corner: the corner behind the fold shows the surface underneath.
    float f = T_DOG_EAR, x1 = x + w, y1 = y + h;
    u32 under = (flags & UI_ON_FELT) ? T_FELT : T_WOOD;
    gfx_triangle(x1 - f, y1, x1, y1 - f, x1 + 1, y1 + 1, under);
    gfx_triangle(x1 - f + 1, y1 + 1, x1 + 1, y1 - f + 1, x1 + 2, y1 + 2, T_SHADOW_SOFT);
    gfx_triangle(x1 - f, y1 - 1, x1 - 1, y1 - f, x1 - f, y1 - f, T_PARCH_EDGE);
    gfx_rect(x1 - f, y1 - f, 1, f, T_PARCH_RIM);
    gfx_rect(x1 - f, y1 - f, f, 1, T_PARCH_RIM);
    pin(x + 8, y + 1);
    pin(x + w - 9, y + 1);
}

void ui_icon_disc(float cx, float cy)
{
    gfx_circle(cx, cy, 38, T_PARCH_RIM);
    gfx_circle(cx, cy, 37, T_PARCH_EDGE);
    gfx_circle(cx, cy, 34, with_alpha(T_PARCH_RIM, 0.45f));
    gfx_circle(cx, cy, 33, T_PARCH_EDGE);
}

float ui_chip(float x, float y, int category)
{
    const CategoryInfo* cat = &g_categories[category];
    char buf[32];
    snprintf(buf, sizeof(buf), tr("%s"), cat->name);
    float w = (int)gfx_text_width(11, buf) + 13;
    gfx_rrect(x, y, w, 13, 6, rgb24_mix(cat->color, T_RGB_CHIP_EDGE, 0.5f, 255));
    gfx_rrect(x + 1, y + 1, w - 2, 11, 5, rgb24_mix(cat->color, T_RGB_CHIP_FILL, 0.25f, 255));
    gfx_text(x + w / 2, y + 1, 11, T_CHIP_INK, TEXT_CENTER, "%s", buf);
    return w;
}

// --- Controls ---------------------------------------------------------------------------------
static void glint(float x, float y, float w)
{
    float t = fmodf(s_time, T_GLINT_PERIOD) / 0.5f;  // sweeps in the first 0.5 s of each period
    if (t > 1)
        return;
    float gx = x + (w - 6) * t;
    gfx_rect((int)gx, (int)y, 5, 1, T_SHEEN_A((u8)(230 * sinf(t * 3.14159f))));
}

void ui_button(int id, float x, float y, float w, float h, const char* label, float text_size, int flags)
{
    x = (int)x, y = (int)y, w = (int)w, h = (int)h;
    bool disabled = flags & UI_DISABLED, danger = flags & UI_DANGER, focus = flags & UI_FOCUS;
    CtlState* c = track(id, x, y, w, h, focus, !disabled);
    float p = disabled ? 0 : press_of(c);
    float f = focus_of(c, focus);
    float r = h / 2;
    float dy = p > 0.5f ? T_PRESS_DEPTH : 0;

    if (p < 0.5f)
        gfx_rrect(x, y + T_BTN_SHADOW_Y, w, h, r, T_SHADOW);
    if (f > 0.01f)  // focus halo
        gfx_rrect_line(x - 2, y - 2 + dy, w + 4, h + 4, r + 2, 1, with_alpha(T_BRASS_LIGHT, 0.45f * f));
    u32 rim = disabled ? T_LEATHER_DARK : danger ? T_DANGER : (flags & UI_ACCENT) ? T_BRASS_LIGHT : T_BRASS;
    rim = lerp_color(rim, T_BRASS_LIGHT, danger ? 0 : f);
    bool on = (flags & UI_ON) && !disabled;
    u32 fill = disabled ? T_LEATHER_DIM
               : on     ? lerp_color(T_TOGGLE_ON, T_TOGGLE_ON_DN, p)
                        : lerp_color(T_LEATHER, T_LEATHER_DARK, p);
    if (on)
        rim = lerp_color(T_BRASS_LIGHT, T_CREAM, f);
    gfx_rrect(x, y + dy, w, h, r, rim);
    float t = f > 0.5f && !danger ? 2 : 1;
    gfx_rrect(x + t, y + dy + t, w - 2 * t, h - 2 * t, r - t, fill);
    if (!disabled) {
        if (p < 0.5f)
            gfx_rect(x + r, y + dy + t + 1, w - 2 * r, 1, with_alpha(T_BRASS_LIGHT, 0.28f));
        else
            gfx_rect(x + r, y + dy + t, w - 2 * r, 1, T_INSET);
        if (focus)
            glint(x + r, y + dy + t + 1, w - 2 * r);
    }
    u32 tc = disabled ? T_CREAM_FAINT : on ? T_TOGGLE_ON_INK : danger ? T_DANGER_INK : (flags & UI_ACCENT) ? T_GLOW : T_CREAM;
    float ty = y + dy + (h - text_size) / 2;
    gfx_text(x + w / 2, ty, text_size, tc, TEXT_CENTER, "%s", label);
}

void ui_well(int id, float x, float y, float w, float h, int flags)
{
    x = (int)x, y = (int)y, w = (int)w, h = (int)h;
    bool focus = flags & UI_FOCUS;
    CtlState* c = track(id, x, y, w, h, focus, true);
    float f = focus_of(c, focus);
    if (flags & UI_TARGET) {
        float pl = ui_pulse(8);
        gfx_rrect_line(x - 3, y - 3, w + 6, h + 6, T_R_SLOT + 3, 2, with_alpha(T_BRASS_LIGHT, 0.4f + 0.5f * pl));
    }
    gfx_rrect(x, y, w, h, T_R_SLOT, T_BRASS_DARK);
    gfx_rrect(x + 1, y + 1, w - 2, h - 2, T_R_SLOT - 1, T_WELL);
    gfx_rect(x + T_R_SLOT - 2, y + 1, w - 2 * T_R_SLOT + 4, 2, T_WELL_DEEP);
    gfx_rect(x + T_R_SLOT - 2, y + h - 2, w - 2 * T_R_SLOT + 4, 1, T_WELL_LIP);
    if (flags & UI_TARGET)
        gfx_rrect(x + 1, y + 1, w - 2, h - 2, T_R_SLOT - 1, with_alpha(T_BRASS, 0.2f));
    if (f > 0.01f)
        gfx_rrect_line(x, y, w, h, T_R_SLOT, 2, with_alpha(T_BRASS_LIGHT, f));
    if (flags & UI_MARKER) {
        gfx_circle(x + w - 6, y + 6, 2.5f, T_BRASS_DARK);
        gfx_circle(x + w - 6, y + 6, 1.5f, T_BRASS_LIGHT);
    }
}

float ui_well_offset(int id)
{
    return (id >= 0 && id < UI_ID_COUNT && s_ctl[id].press > 0.5f) ? 1 : 0;
}

void ui_palette_plate(int id, float x, float y, float w, float h, bool open, int flags)
{
    x = (int)x, y = (int)y, w = (int)w, h = (int)h;
    bool focus = flags & UI_FOCUS;
    CtlState* c = track(id, x, y, w, h, focus, true);
    float p = press_of(c);
    float f = focus_of(c, focus || open);
    float dy = p > 0.5f ? T_PRESS_DEPTH : 0;
    if (p < 0.5f)
        gfx_rrect(x, y + T_BTN_SHADOW_Y, w, h, T_R_PANEL, T_SHADOW);
    gfx_rrect(x, y + dy, w, h, T_R_PANEL, T_BRASS_DARK);
    gfx_rrect(x + 1, y + 1 + dy, w - 2, h - 2, T_R_PANEL - 1, lerp_color(T_BRASS, T_BRASS_LIGHT, open ? 0.6f : 0));
    gfx_rect(x + T_R_PANEL, y + 1 + dy, w - 2 * T_R_PANEL, 1, p < 0.5f ? T_BRASS_LIGHT : T_BRASS_DARK);
    if (f > 0.01f)
        gfx_rrect_line(x - 2, y - 2 + dy, w + 4, h + 4, T_R_PANEL + 2, 1, with_alpha(T_BRASS_LIGHT, 0.6f * f));
    // Nine gem studs in the category colours
    for (int i = 0; i < 9 && i < CATEGORY_COUNT; i++) {
        float gx = x + w / 2 - 8 + (i % 3) * 8, gy = y + 7 + (i / 3) * 7 + dy;
        gfx_circle(gx, gy, 2.6f, T_BRASS_DARK);
        gfx_circle(gx, gy, 1.9f, rgb24_mix(g_categories[i].color, 0, 0, 255));
    }
    gfx_text(x + w / 2, y + 27 + dy, 9, T_INK, TEXT_CENTER, "Palette");
}

void ui_field(int id, float x, float y, float w, float h, const char* text, bool placeholder)
{
    x = (int)x, y = (int)y, w = (int)w, h = (int)h;
    CtlState* c = track(id, x, y, w, h, false, true);
    float p = press_of(c);
    float r = h / 2;
    gfx_rrect(x, y + 1, w, h, r, T_SHADOW_SOFT);
    gfx_rrect(x, y, w, h, r, T_PARCH_RIM);
    gfx_rrect(x + 1, y + 1, w - 2, h - 2, r - 1, lerp_color(T_PARCH, T_PARCH_EDGE, p * 0.6f));
    gfx_rect(x + r, y + 1, w - 2 * r, 2, T_PARCH_EDGE);  // inset: the paper sits below the rim
    gfx_text(x + 10, y + (h - 12) / 2, 12, placeholder ? T_INK_DIM : T_INK, TEXT_LEFT, "%s", text);
}

void ui_slider(float x, float y, float w, float t, bool focus)
{
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    gfx_rrect(x, y, w, 4, 2, T_WELL_LIP);
    gfx_rrect(x, y, 4 + (w - 4) * t, 4, 2, T_BRASS);
    for (int i = 0; i <= 10; i++)
        gfx_rect((int)(x + (w - 1) * i / 10), y + 6, 1, 2, T_PARCH_RIM);
    float kx = x + 2 + (w - 4) * t;
    gfx_circle(kx, y + 2, 5.5f, T_BRASS_DARK);
    gfx_circle(kx, y + 2, 4.5f, focus ? T_BRASS_LIGHT : T_BRASS);
    gfx_rect((int)kx - 2, (int)y - 1, 2, 1, T_SHEEN_A(200));
}

void ui_scrollbar(float x, float y, float h, float t, float frac)
{
    if (frac >= 1)
        return;
    gfx_rrect(x, y, 5, h, 2, T_WELL);
    float kh = h * frac;
    if (kh < 10)
        kh = 10;
    float ky = y + (h - kh) * t;
    gfx_rrect(x, ky, 5, kh, 2, T_BRASS_DARK);
    gfx_rrect(x + 1, ky + 1, 3, kh - 2, 1, T_BRASS);
    gfx_rect(x + 1, ky + 2, 1, kh - 4, T_BRASS_LIGHT);
}

void ui_target_ring(float x, float y, float w, float h, bool strong)
{
    float a = strong ? 0.45f + 0.55f * ui_pulse(10) : 0.5f;
    gfx_rrect_line(x, y, w, h, 7, strong ? 2 : 1, with_alpha(strong ? T_BRASS_LIGHT : T_CREAM_DIM, a));
}


void ui_scrim(float w, float h)
{
    gfx_rect(0, 0, w, h, T_SCRIM);
}

void ui_dialog(float x, float y, float w, float h)
{
    ui_card(x, y, w, h, UI_ON_FELT);
    float cx = (int)(x + w / 2);
    gfx_circle(cx, y + 2, 13, T_SEAL_DARK);
    gfx_circle(cx, y + 2, 12, T_SEAL);
    gfx_circle(cx, y + 2, 9, T_SEAL_LIGHT);
    gfx_circle(cx, y + 2, 8, T_SEAL);
    // A little four-point star pressed into the wax
    gfx_triangle(cx, y - 4, cx - 2, y + 2, cx + 2, y + 2, T_SEAL_LIGHT);
    gfx_triangle(cx, y + 8, cx - 2, y + 2, cx + 2, y + 2, T_SEAL_LIGHT);
    gfx_triangle(cx - 6, y + 2, cx, y, cx, y + 4, T_SEAL_LIGHT);
    gfx_triangle(cx + 6, y + 2, cx, y, cx, y + 4, T_SEAL_LIGHT);
}

// --- Weaving ---------------------------------------------------------------------------

void ui_textbox(int id, float x, float y, float w, float h, const char* text, bool placeholder)
{
    x = (int)x, y = (int)y, w = (int)w, h = (int)h;
    CtlState* c = track(id, x, y, w, h, false, true);
    float p = press_of(c);
    gfx_rrect(x, y + 1, w, h, T_R_SLOT, T_SHADOW_SOFT);
    gfx_rrect(x, y, w, h, T_R_SLOT, T_PARCH_RIM);
    gfx_rrect(x + 1, y + 1, w - 2, h - 2, T_R_SLOT - 1, lerp_color(T_PARCH, T_PARCH_EDGE, p * 0.6f));
    gfx_rect(x + T_R_SLOT, y + 1, w - 2 * T_R_SLOT, 2, T_PARCH_EDGE);
    gfx_text_wrap(x + 10, y + 6, 12, placeholder ? T_INK_DIM : T_INK, w - 20, text);
}

// Tool pictures, 10 x 10, drawn at 2x. Keys: k outline, w light, y yellow, p pink,
// b blue, g graphite; space is clear.
static const char* const GLYPHS[UI_GLYPH_COUNT][10] = {
    [UI_GLYPH_PENCIL] = {
        "       kk ",
        "      kppk",
        "     kyypk",
        "    kyyyk ",
        "   kyyyk  ",
        "  kyyyk   ",
        " kwyyk    ",
        " kwwk     ",
        " kgk      ",
        "  k       ",
    },
    [UI_GLYPH_ERASER] = {
        "          ",
        "          ",
        " kkkkkkkk ",
        "kppppbbbbk",
        "kppppbbbbk",
        "kppppbbbbk",
        "kppppbbbbk",
        " kkkkkkkk ",
        "          ",
        "          ",
    },
    [UI_GLYPH_FILL] = {
        "   kkk    ",
        "  k   k   ",
        " kkkkkkkk ",
        " kbbbbbbkb",
        " kwwwwwwkb",
        " kwwwwwwk ",
        "  kwwwwk b",
        "  kwwwwk  ",
        "   kkkk   ",
        "          ",
    },
    [UI_GLYPH_PICKER] = {
        "       kk ",
        "      kkkk",
        "     kkkkk",
        "    kwkkk ",
        "   kwwk   ",
        "  kwwk    ",
        " kwwk     ",
        " kbk      ",
        "  b       ",
        "  b       ",
    },
    [UI_GLYPH_UNDO] = {
        "          ",
        "   w      ",
        "  ww      ",
        " wwwwwww  ",
        "  ww    w ",
        "   w    w ",
        "        w ",
        "     www  ",
        "          ",
        "          ",
    },
};

void ui_glyph(int glyph, float x, float y, bool dim)
{
    bool mirror = glyph == UI_GLYPH_REDO;
    if (mirror)
        glyph = UI_GLYPH_UNDO;
    if (glyph < 0 || glyph >= UI_GLYPH_COUNT || !GLYPHS[glyph][0])
        return;
    x = (int)x, y = (int)y;
    for (int r = 0; r < 10; r++)
        for (int col = 0; col < 10; col++) {
            u32 c;
            switch (GLYPHS[glyph][r][col]) {
            case 'k': c = T_OUTLINE; break;
            case 'w': c = T_CREAM; break;
            case 'y': c = T_TOOL_YELLOW; break;
            case 'p': c = T_TOOL_PINK; break;
            case 'b': c = T_TOOL_BLUE; break;
            case 'g': c = T_TOOL_GRAPHITE; break;
            default:  continue;
            }
            if (dim)
                c = with_alpha(c, 0.35f);
            gfx_rect(x + 2 * (mirror ? 9 - col : col), y + 2 * r, 2, 2, c);
        }
}

void ui_swatch(int id, float x, float y, float size, u32 color, bool selected)
{
    x = (int)x, y = (int)y, size = (int)size;
    track(id, x, y, size, size, false, true);
    gfx_rect(x, y, size, size, T_OUTLINE);
    gfx_rect(x + 1, y + 1, size - 2, size - 2, color);
    if (selected) {
        gfx_rrect_line(x - 3, y - 3, size + 6, size + 6, 3, 2, T_BRASS_LIGHT);
        gfx_rrect_line(x - 1, y - 1, size + 2, size + 2, 1, 1, T_OUTLINE);
    }
}

void ui_checker(float x, float y, float w, float h, float cell)
{
    for (int r = 0; r * cell < h; r++)
        for (int c = 0; c * cell < w; c++) {
            float cw = (c + 1) * cell > w ? w - c * cell : cell, ch = (r + 1) * cell > h ? h - r * cell : cell;
            gfx_rect(x + c * cell, y + r * cell, cw, ch, (r + c) & 1 ? T_CHECK_DARK : T_CHECK_LIGHT);
        }
}

void ui_padlock(float cx, float cy)
{
    float x = (int)cx - 5, y = (int)cy - 6;
    gfx_rrect_line(x + 2, y, 6, 8, 3, 2, T_LOCK_DARK);  // shackle
    gfx_rrect(x, y + 5, 10, 8, 2, T_LOCK_DARK);         // body
    gfx_rrect(x + 1, y + 6, 8, 6, 1, T_LOCK);
    gfx_rect(x + 1, y + 6, 8, 1, T_LOCK_LIGHT);
    gfx_rect(x + 4, y + 8, 2, 3, T_LOCK_DARK);          // keyhole
}

void ui_map_picture(float x, float y)
{
    x = (int)x, y = (int)y;
    // three folded panels, the middle one in shade, with an inked outline
    gfx_rect(x, y + 1, 16, 11, T_INK);
    gfx_rect(x + 1, y + 2, 4, 9, T_PARCH);
    gfx_rect(x + 5, y + 1, 1, 11, T_INK);
    gfx_rect(x + 6, y + 1, 4, 9, T_PARCH_EDGE);
    gfx_rect(x + 10, y + 1, 1, 11, T_INK);
    gfx_rect(x + 11, y + 2, 4, 9, T_PARCH);
    gfx_rect(x + 5, y, 6, 1, T_INK);  // the middle panel stands up a little
    // a dotted route to a red mark
    gfx_rect(x + 2, y + 8, 1, 1, T_INK_RED);
    gfx_rect(x + 4, y + 7, 1, 1, T_INK_RED);
    gfx_rect(x + 7, y + 6, 1, 1, T_INK_RED);
    gfx_rect(x + 9, y + 7, 1, 1, T_INK_RED);
    gfx_rect(x + 12, y + 4, 1, 1, T_INK_RED);
    gfx_rect(x + 14, y + 4, 1, 1, T_INK_RED);
    gfx_rect(x + 13, y + 5, 1, 1, T_INK_RED);
    gfx_rect(x + 12, y + 6, 1, 1, T_INK_RED);
    gfx_rect(x + 14, y + 6, 1, 1, T_INK_RED);
}
