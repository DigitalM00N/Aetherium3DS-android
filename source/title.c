#include "title.h"

#include <math.h>

#include "audio.h"
#include "ui.h"

#ifndef APP_VERSION
#define APP_VERSION "1.2.1"
#endif

#define TAU 6.2831853f

static const GameState* s_game;
static bool s_continuing;
static float s_t;

void title_init(const GameState* g, bool continuing)
{
    s_game = g;
    s_continuing = continuing;
    s_t = 0;
}

TitleAction title_input(u32 down)
{
    if (s_t < 0.4f)  // ignore presses left over from the Homebrew Launcher
        return TITLE_NONE;
    if (down & KEY_START)
        return TITLE_QUIT;
    if (down & (KEY_A | KEY_TOUCH)) {
        ui_press(UI_ID_TITLE_GO);
        audio_play(SFX_DISCOVER);
        return TITLE_START;
    }
    return TITLE_NONE;
}

void title_update(float dt)
{
    s_t += dt;
}

static float ease_out_cubic(float x)
{
    if (x >= 1)
        return 1;
    float t = 1 - x;
    return 1 - t * t * t;
}

static void draw_orb(float cx, float cy, float pulse)
{
    // Candle-warm glow: translucent discs, largest first.
    for (int i = 5; i >= 1; i--) {
        float r = (10 + i * 7) * (1 + 0.04f * pulse);
        gfx_circle(cx, cy, r, T_CANDLE_A((u8)(16 + (6 - i) * 10)));
    }
    gfx_circle(cx, cy, 9 + pulse, T_CANDLE_CORE);
}

// The brass track the elements ride on, as studs round the tilted ring.
static void draw_track(float cx, float cy, float r, bool front)
{
    for (int i = 0; i < 64; i++) {
        float a = i * TAU / 64;
        if ((sinf(a) >= 0) != front)
            continue;
        float x = cx + cosf(a) * r, y = cy + sinf(a) * r * 0.32f;
        gfx_rect((int)x, (int)y, front ? 2 : 1, 1, front ? T_BRASS : T_BRASS_DARK);
    }
}

void title_draw_top(void)
{
    ui_desk();
    float intro = ease_out_cubic(s_t / 1.2f);

    float cx = 200, cy = 150;  // low enough that the back of the orbit clears the subtitle
    float pulse = sinf(s_t * 2.2f);
    float r = 120 * intro;

    // The four base elements orbit the glowing orb on a tilted ring. Their size follows
    // their depth smoothly (1x at the back, 2x at the front), and they are drawn back to
    // front with the orb in between.
    static const ElementId base[] = { EL_FIRE, EL_WATER, EL_EARTH, EL_AIR };
    float px[4], py[4], depth[4];
    int order[4];
    float spin = s_t * 0.45f;
    for (int i = 0; i < 4; i++) {
        float ang = spin + i * TAU / 4;
        px[i] = cx + cosf(ang) * r;
        py[i] = cy + sinf(ang) * r * 0.32f;
        depth[i] = sinf(ang);  // -1 back .. 1 front
        order[i] = i;
    }
    for (int i = 1; i < 4; i++)  // insertion sort, back to front
        for (int j = i; j > 0 && depth[order[j]] < depth[order[j - 1]]; j--) {
            int t = order[j];
            order[j] = order[j - 1];
            order[j - 1] = t;
        }
    draw_track(cx, cy, r, false);
    bool orb_drawn = false;
    for (int k = 0; k < 4; k++) {
        int i = order[k];
        if (!orb_drawn && depth[i] >= 0) {
            draw_orb(cx, cy, pulse);
            draw_track(cx, cy, r, true);
            orb_drawn = true;
        }
        float f = (depth[i] + 1) * 0.5f;     // 0 back .. 1 front
        float scale = 1.0f + f * f * (3 - 2 * f);  // smoothstep 1..2
        gfx_icon_centered(base[i], floorf(px[i]), floorf(py[i]), scale);
    }
    if (!orb_drawn) {
        draw_orb(cx, cy, pulse);
        draw_track(cx, cy, r, true);
    }

    // Logo: the hand-drawn script (tools/gen_logo.py, shadow baked in), drifting down into place
    float logo_y = 1 - 50 * (1 - intro);
    float lh = gfx_logo(0, 200, logo_y);
    ui_text_shadow(200, logo_y + (lh > 0 ? lh : 60) - 3, 13, T_CREAM, TEXT_CENTER,
                   "Combine the elements. Discover the world.");
}

void title_draw_bottom(void)
{
    ui_mat();
    ui_card(50, 64, 220, 118, UI_ON_FELT);
    ui_button(UI_ID_TITLE_GO, 72, 78, 176, 32, s_continuing ? "Continue" : "Begin", 20, UI_FOCUS);
    gfx_text(160, 116, 12, T_INK_DIM, TEXT_CENTER, "Tap or press A");

    if (s_continuing) {
        ui_progress(80, 138, 160, (float)s_game->count / ELEMENT_COUNT);
        gfx_text(160, 148, 13, T_INK, TEXT_CENTER, "%d of %d elements discovered", s_game->count, ELEMENT_COUNT);
    } else {
        gfx_text(160, 142, 13, T_INK, TEXT_CENTER, "Start with Fire, Water, Earth and Air.");
    }

    ui_text_shadow(10, 222, 11, T_CREAM_FAINT, TEXT_LEFT, "v" APP_VERSION);
    ui_text_shadow(310, 222, 11, T_CREAM_FAINT, TEXT_RIGHT, "START: quit");
}
