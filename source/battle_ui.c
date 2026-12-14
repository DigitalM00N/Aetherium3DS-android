#include "lang.h"
// The Battlefield's top screen: see battle_ui.h.
#include "battle_ui.h"

#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "gfx.h"
#include "layout.h"
#include "spell_fx.h"
#include "theme.h"
#include "ui.h"
#include "ui_top.h"

// The stage: the creature on its ground, under the header
#define STAGE_X     8
#define STAGE_Y     34
#define STAGE_W     384
#define STAGE_H     178
#define GROUND_Y    176                   // where the ground starts
#define FOOT_Y      204                   // the creature stands here
#define CREATURE_CX 200

#define HP_X 18
#define HP_Y 58
#define HP_W 150
#define HP_H 8

#define INTRO_TIME   4.5f   // the lore stays up this long on arrival
#define ARRIVE_TIME  0.6f
#define FLINCH_TIME  0.35f
#define FLASH_TIME   0.25f
#define BEATEN_TIME  3.2f   // from the beating spell until the next creature
#define FADE_TIME    0.9f   // the beaten creature fading away
#define HIT_TIME     1.3f
// Corvin's welcome
#define GHOST_IN     0.9f   // fading in (A waits for it)
#define GHOST_OUT    0.9f   // fading away, then the creature comes
#define GHOST_FOOT   200    // the bottom of his robes, give or take his bobbing
#define GHOST_CRYSTAL_X 50  // the crystal on his staff, in his picture
#define GHOST_CRYSTAL_Y 37
#define GH_DLG_X 14
#define GH_DLG_Y 26
#define GH_DLG_W (BOTTOM_W - 2 * GH_DLG_X)
#define GH_DLG_H 180
#define GH_BTN_W 112
#define GH_BTN_H 24
#define GH_BTN_X ((BOTTOM_W - GH_BTN_W) / 2)
#define GH_BTN_Y (GH_DLG_Y + GH_DLG_H - GH_BTN_H - 12)

typedef enum { PH_IDLE, PH_FLYING, PH_BEATEN } Phase;
typedef enum { GH_NONE, GH_IN, GH_TALK, GH_OUT } GhostPhase;

typedef struct {
    char text[16];
    u32 color;
    float x, y, t, size;
} HitText;

static bool s_open;
static const GameState* s_game;
static const BattleState* s_b;
static Phase s_phase;
static float s_t;         // time in the phase
static ElementId s_sa = ELEMENT_NONE, s_sb = ELEMENT_NONE;
static float s_shown_hp;  // the bar's front (drops at once on a hit)
static float s_lost_hp;   // the bar's light part (drains after it)
static float s_intro, s_arrive, s_flinch, s_flash;
static float s_drain_wait;  // until the bar's lost part starts to drain
static HitText s_hits[3];
static int s_rew_aether, s_rew_n;
static ElementId s_rew[BATTLE_REWARDS_MAX];
static bool s_rew_new[BATTLE_REWARDS_MAX];
static float s_time;
static GhostPhase s_ghost;
static float s_ghost_t;   // in its phase
static int s_page;
static float s_mote_t;    // until the next mote drifts off him

static void sync_hp(void)
{
    s_shown_hp = s_lost_hp = (float)s_b->hp;
}

void battle_ui_open(const GameState* g, const BattleState* b, bool ghost)
{
    s_ghost = ghost ? GH_IN : GH_NONE;
    s_ghost_t = 0;
    s_page = 0;
    s_mote_t = 0;
    if (ghost)
        audio_play(SFX_HINT);
    s_open = true;
    s_game = g;
    s_b = b;
    s_phase = PH_IDLE;
    s_t = 0;
    sync_hp();
    s_intro = INTRO_TIME;
    s_arrive = ARRIVE_TIME;
    s_flinch = s_flash = 0;
    memset(s_hits, 0, sizeof(s_hits));
    spell_fx_clear();
}

void battle_ui_close(void)
{
    s_open = false;
    spell_fx_clear();
}

bool battle_ui_is_open(void)
{
    return s_open;
}

void battle_ui_cast(ElementId a, ElementId b)
{
    int w, h;
    gfx_creature_size(s_b->creature, &w, &h);
    s_sa = a;
    s_sb = b;
    s_phase = PH_FLYING;
    s_t = 0;
    s_intro = s_intro > 0.4f ? 0.4f : s_intro;  // the lore makes way
    spell_fx_start(s_game, a, b, CREATURE_CX, FOOT_Y - h * 0.5f);
}

void battle_ui_spell(ElementId* a, ElementId* b)
{
    *a = s_sa;
    *b = s_sb;
}

static void add_hit(int i, const char* text, u32 color, float x, float y, float size, float delay)
{
    HitText* h = &s_hits[i];
    snprintf(h->text, sizeof(h->text), tr("%s"), text);
    h->color = color;
    h->x = x;
    h->y = y;
    h->size = size;
    h->t = -delay;
}

void battle_ui_hit(const SpellResult* r, int aether, const ElementId* rewards, int n)
{
    int w, h;
    gfx_creature_size(s_b->creature, &w, &h);
    float top = FOOT_Y - h;
    char buf[16];
    snprintf(buf, sizeof(buf), tr("%d"), r->damage);
    memset(s_hits, 0, sizeof(s_hits));
    add_hit(0, buf, T_HIT_INK, CREATURE_CX, top + 10, 30, 0);
    if (r->weak)
        add_hit(1, "WEAK", T_HIT_WEAK, CREATURE_CX - 58, top + 30, 16, 0.12f);
    if (r->resist)
        add_hit(2, "RESIST", T_HIT_RESIST, CREATURE_CX + 58, top + 30, 16, 0.2f);
    s_shown_hp = (float)s_b->hp;  // s_lost_hp drains down to it
    s_drain_wait = 0.4f;
    s_flinch = FLINCH_TIME;
    s_flash = FLASH_TIME;
    s_sa = s_sb = ELEMENT_NONE;
    if (r->defeated) {
        s_phase = PH_BEATEN;
        s_t = 0;
        s_rew_aether = aether;
        s_rew_n = n < 0 ? 0 : n > BATTLE_REWARDS_MAX ? BATTLE_REWARDS_MAX : n;
        for (int i = 0; i < s_rew_n; i++) {
            s_rew[i] = rewards[i];
            s_rew_new[i] = false;
        }
    } else {
        s_phase = PH_IDLE;
    }
}

void battle_ui_arrive(void)
{
    s_phase = PH_IDLE;
    s_t = 0;
    sync_hp();
    s_intro = INTRO_TIME;
    s_arrive = ARRIVE_TIME;
    s_flinch = s_flash = 0;
    memset(s_hits, 0, sizeof(s_hits));
}

bool battle_ui_busy(const char** why)
{
    const char* w = NULL;
    if (s_ghost != GH_NONE)
        w = "Corvin is still talking.";
    else if (s_phase == PH_FLYING)
        w = "Wait for the spell to land.";
    else if (s_phase == PH_BEATEN || s_b->creature == CREATURE_NONE)
        w = "The next creature is on its way.";
    if (why)
        *why = w;
    return w != NULL;
}

BattleUiEvent battle_ui_update(float dt)
{
    if (!s_open)
        return BATTLE_UI_NONE;
    s_time += dt;
    s_t += dt;
    if (s_intro > 0)
        s_intro -= dt;
    if (s_arrive > 0)
        s_arrive -= dt;
    if (s_flinch > 0)
        s_flinch -= dt;
    if (s_flash > 0)
        s_flash -= dt;
    for (int i = 0; i < 3; i++)
        if (s_hits[i].text[0])
            s_hits[i].t += dt;
    if (s_drain_wait > 0)
        s_drain_wait -= dt;
    else if (s_lost_hp > s_shown_hp) {  // after a beat, the lost part drains
        s_lost_hp -= (s_b->max_hp > 0 ? s_b->max_hp : 1) * 0.6f * dt;
        if (s_lost_hp < s_shown_hp)
            s_lost_hp = s_shown_hp;
    }
    if (s_ghost != GH_NONE) {
        s_ghost_t += dt;
        if (s_ghost == GH_IN && s_ghost_t >= GHOST_IN) {
            s_ghost = GH_TALK;
            s_ghost_t = 0;
        } else if (s_ghost == GH_OUT && s_ghost_t >= GHOST_OUT) {
            s_ghost = GH_NONE;
            battle_ui_arrive();
        }
        s_mote_t -= dt;
        if (s_mote_t <= 0 && s_ghost != GH_OUT) {  // motes drift up off him
            spell_fx_dust(CREATURE_CX, GHOST_FOOT - 50, 110, 90, T_RGB_GHOST_MOTE, 1);
            s_mote_t = 0.12f;
        }
        s_intro = INTRO_TIME;  // the lore waits for the creature
        s_arrive = ARRIVE_TIME;
    }
    BattleUiEvent ev = BATTLE_UI_NONE;
    if (spell_fx_update(dt) && s_phase == PH_FLYING)
        ev = BATTLE_UI_LANDED;
    if (s_phase == PH_BEATEN) {
        static bool dusted;
        if (s_t < dt * 1.5f)
            dusted = false;
        if (!dusted && s_t > 0.3f) {
            int w, h;
            gfx_creature_size(s_b->creature, &w, &h);
            spell_fx_dust(CREATURE_CX, FOOT_Y - h / 2.0f, w * 0.8f, h * 0.8f, 0xB8A890, 40);
            dusted = true;
        }
        if (s_t >= BEATEN_TIME)
            ev = BATTLE_UI_NEXT;
    }
    return ev;
}

// --- Drawing ----------------------------------------------------------------------------------
static void draw_stage(void)
{
    float x = STAGE_X, y = STAGE_Y, w = STAGE_W, h = STAGE_H;
    gfx_rrect(x + 1, y + T_SHADOW_Y, w, h, T_R_CARD, T_SHADOW);
    gfx_rrect(x, y, w, h, T_R_CARD, T_PARCH_RIM);
    // Dusk over the clearing, then the scorched ground
    gfx_vgradient(x + 2, y + 2, w - 4, GROUND_Y - y - 2, T_STAGE_SKY, T_STAGE_HAZE);
    gfx_vgradient(x + 2, GROUND_Y, w - 4, y + h - 2 - GROUND_Y, T_STAGE_GROUND, T_STAGE_SOIL);
    gfx_rect(x + 2, GROUND_Y, w - 4, 1, T_STAGE_SOIL);
    // The crater's rim, broken stones and old weapons
    C2D_DrawEllipseSolid(CREATURE_CX - 120, FOOT_Y - 12, 0.5f, 240, 22, T_STAGE_SOIL);
    C2D_DrawEllipseSolid(CREATURE_CX - 110, FOOT_Y - 9, 0.5f, 220, 16, RGBA(30, 20, 14, 255));
    static const float stones[][3] = { { 40, 196, 7 }, { 58, 202, 4 }, { 336, 194, 8 }, { 360, 203, 5 }, { 296, 206, 3 } };
    for (int i = 0; i < 5; i++) {
        float sx = stones[i][0], sy = stones[i][1], r = stones[i][2];
        gfx_triangle(sx - r, sy, sx + r, sy, sx + r * 0.3f, sy - r * 1.2f, RGB(92, 80, 70));
        gfx_triangle(sx - r, sy, sx + r * 0.3f, sy - r * 1.2f, sx - r * 0.6f, sy - r * 0.7f, RGB(120, 106, 92));
    }
    // A sword and a spear left standing
    C2D_DrawLine(70, 200, RGB(150, 156, 164), 78, 166, RGB(190, 196, 204), 2, 0.5f);
    gfx_rect(70, 178, 12, 2, RGB(96, 70, 40));
    C2D_DrawLine(330, 204, RGB(96, 70, 40), 318, 150, RGB(96, 70, 40), 2, 0.5f);
    gfx_triangle(316, 152, 320, 152, 317, 140, RGB(170, 176, 184));
}

static float chip(float right, float y, const char* text, u32 fill)
{
    float w = (int)gfx_text_width(11, text) + 10;
    float x = right - w;
    gfx_rrect(x, y, w, 13, 6, fill);
    gfx_text(x + w / 2, y + 1, 11, T_CREAM, TEXT_CENTER, "%s", text);
    return w;
}

// "Weak to" / "Resists" and a chip per type: its name once found, else "?"
static void draw_types(float y, const char* label, uint32_t all, uint32_t known, u32 fill)
{
    float right = STAGE_X + STAGE_W - 8;
    for (int t = TRAIT_COUNT - 1; t >= 0; t--) {
        if (!(all & (1u << t)))
            continue;
        bool k = known & (1u << t);
        right -= chip(right, y, k ? g_traits[t].name : "?", k ? fill : RGBA(0, 0, 0, 120)) + 3;
    }
    ui_text_shadow(right - 2, y + 1, 11, T_CREAM_DIM, TEXT_RIGHT, "%s", label);
}

static void draw_info(void)
{
    const CreatureInfo* c = &g_creatures[s_b->creature];
    ui_text_shadow(HP_X, 39, 16, T_CREAM, TEXT_LEFT, "%s", c->name);
    // Hit points: the bar, its just-lost part, and the numbers
    float max = s_b->max_hp > 0 ? (float)s_b->max_hp : 1;
    gfx_rrect(HP_X - 1, HP_Y - 1, HP_W + 2, HP_H + 2, 4, T_HP_BACK);
    float lw = HP_W * s_lost_hp / max, fw = HP_W * s_shown_hp / max;
    if (lw >= 2)
        gfx_rrect(HP_X, HP_Y, lw, HP_H, 3, T_HP_LOST);
    if (fw >= 2) {
        gfx_rrect(HP_X, HP_Y, fw, HP_H, 3, T_HP);
        gfx_rect(HP_X + 2, HP_Y + 1, fw - 4, 2, T_HP_LIGHT);
    }
    ui_text_shadow(HP_X + HP_W + 6, HP_Y - 2, 11, T_CREAM, TEXT_LEFT, "%d / %d", (int)(s_shown_hp + 0.5f), s_b->max_hp);
    draw_types(40, "Weak to", c->weak, s_b->weak_known, T_WEAK_CHIP);
    draw_types(56, "Resists", c->resist, s_b->resist_known, T_RESIST_CHIP);
}

// The Lantern Ghoul's flame, in its picture (gfx/creatures/ghoul.png)
#define GHOUL_LANTERN_X 12
#define GHOUL_LANTERN_Y 86

static void draw_creature(void)
{
    int w, h;
    gfx_creature_size(s_b->creature, &w, &h);
    float alpha = 1, sx = 1, sy = 1, dx = 0;
    if (s_arrive > 0)
        alpha = 1 - s_arrive / ARRIVE_TIME;
    if (s_flinch > 0) {
        float k = s_flinch / FLINCH_TIME;
        dx = sinf(s_flinch * 70) * 4 * k;
        sx = 1 + 0.06f * k;
        sy = 1 - 0.06f * k;
    }
    if (s_phase == PH_BEATEN) {
        float k = (s_t - 0.25f) / FADE_TIME;
        alpha = k <= 0 ? 1 : k >= 1 ? 0 : 1 - k;
    }
    // Its shadow, then the creature breathing a little
    float breathe = s_phase == PH_BEATEN ? 0 : sinf(s_time * 2.2f) * 0.012f;
    C2D_DrawEllipseSolid(CREATURE_CX - w * 0.4f, FOOT_Y - 5, 0.5f, w * 0.8f, 10, RGBA(0, 0, 0, (u8)(90 * alpha)));
    float flash = s_flash > 0 ? s_flash / FLASH_TIME : 0;
    if (s_phase == PH_BEATEN && s_t < 0.3f)
        flash = 1;
    gfx_creature(s_b->creature, CREATURE_CX + dx, FOOT_Y, sx, sy + breathe, alpha, T_CREATURE_FLASH, flash * 0.85f);
    if (s_b->creature == CREATURE_GHOUL) {  // its lantern's light (the picture lost its glow with the backdrop)
        float lx = CREATURE_CX + dx + (GHOUL_LANTERN_X - w / 2.0f) * sx;
        float ly = FOOT_Y - (h - GHOUL_LANTERN_Y) * (sy + breathe);
        float k = 0.75f + 0.15f * sinf(s_time * 9.0f) + 0.1f * sinf(s_time * 23.0f);  // a flicker
        gfx_circle(lx, ly, 15 + 3 * k, T_LANTERN_GLOW_A((u8)(34 * k * alpha)));
        gfx_circle(lx, ly, 9 + 2 * k, T_LANTERN_GLOW_A((u8)(46 * k * alpha)));
        gfx_circle(lx, ly, 4 + k, T_LANTERN_CORE_A((u8)(60 * k * alpha)));
    }
}

static void outlined(float x, float y, float size, u32 color, u32 edge, const char* s)
{
    static const int off[][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { 1, 1 }, { 2, 2 } };
    int step = size > 28 ? 3 : size > 16 ? 2 : 1;  // the font's pixel at this size
    for (int i = 0; i < 6; i++)
        gfx_text(x + off[i][0] * step, y + off[i][1] * step, size, edge, TEXT_CENTER, "%s", s);
    gfx_text(x, y, size, color, TEXT_CENTER, "%s", s);
}

static u32 fade_to(u32 c, float a)
{
    if (a < 0)
        a = 0;
    if (a > 1)
        a = 1;
    return (c & 0x00FFFFFF) | ((u32)(((c >> 24) & 0xFF) * a) << 24);
}

static void draw_hits(void)
{
    for (int i = 0; i < 3; i++) {
        const HitText* h = &s_hits[i];
        if (!h->text[0] || h->t < 0 || h->t >= HIT_TIME)
            continue;
        float k = h->t / HIT_TIME;
        float rise = 34 * (1 - (1 - k) * (1 - k));
        float pop = h->t < 0.1f ? 0.5f + 5 * h->t : 1;  // a jump as it appears
        float a = k > 0.7f ? (1 - k) / 0.3f : 1;
        float y = h->y - rise - (pop < 1 ? (1 - pop) * 8 : 0);
        outlined(h->x, y, h->size, fade_to(h->color, a), fade_to(T_HIT_EDGE, a), h->text);
    }
}

static void draw_intro(void)
{
    if (s_intro <= 0 || s_phase == PH_BEATEN)
        return;
    float a = s_intro < 0.5f ? s_intro / 0.5f : s_intro > INTRO_TIME - 0.4f ? (INTRO_TIME - s_intro) / 0.4f : 1;
    gfx_rect(STAGE_X + 2, 168, STAGE_W - 4, 38, RGBA(0, 0, 0, (u8)(150 * a)));
    gfx_text_wrap(200 - CREATURE_LORE_W / 2, 172, CREATURE_LORE_SIZE, fade_to(T_CREAM, a), CREATURE_LORE_W,
                  g_creatures[s_b->creature].lore);
}

static void draw_beaten(void)
{
    if (s_phase != PH_BEATEN || s_t < 0.7f)
        return;
    float k = (s_t - 0.7f) / 0.25f;
    float y = 74 + (k < 1 ? (1 - k) * 10 : 0);
    float cw = 220, ch = 118, cx = 200 - cw / 2;
    ui_card(cx, y, cw, ch, 0);
    gfx_text(200, y + 10, 16, T_INK_RED, TEXT_CENTER, "DEFEATED!");
    gfx_text(200, y + 30, 13, T_AETHER_INK, TEXT_CENTER, "+%d Aether", s_rew_aether);
    if (s_rew_n == 0) {
        gfx_text(200, y + 62, 12, T_INK_DIM, TEXT_CENTER, "It left nothing else.");
        return;
    }
    float step = 64, x0 = 200 - step * (s_rew_n - 1) / 2;
    for (int i = 0; i < s_rew_n; i++) {
        float x = x0 + step * i;
        gfx_icon_centered(s_rew[i], x, y + 66, 1.0f);
        gfx_text(x, y + 84, 10, T_INK, TEXT_CENTER, "%s", game_element_name(s_game, s_rew[i]));
    }
    gfx_text(200, y + 100, 11, T_INK_DIM, TEXT_CENTER, "On your workbench");
}

// --- Corvin ------------------------------------------------------------------------------------
bool battle_ui_ghost_active(void)
{
    return s_open && s_ghost != GH_NONE;
}

static bool ghost_leave(void)
{
    if (s_ghost == GH_OUT || s_ghost == GH_NONE)
        return false;
    s_ghost = GH_OUT;
    s_ghost_t = 0;
    return true;
}

bool battle_ui_ghost_input(u32 down)
{
    if (!battle_ui_ghost_active() || s_ghost == GH_OUT)
        return false;
    if (down & (KEY_B | KEY_START)) {
        audio_play(SFX_CLICK);
        return ghost_leave();
    }
    bool next = down & KEY_A;
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        next |= t.px >= GH_BTN_X && t.px < GH_BTN_X + GH_BTN_W && t.py >= GH_BTN_Y && t.py < GH_BTN_Y + GH_BTN_H;
    }
    if (!next || s_ghost != GH_TALK)
        return false;  // he has to finish appearing first
    ui_press(UI_ID_GHOST);
    audio_play(SFX_CLICK);
    if (s_page + 1 < GHOST_PAGES) {
        s_page++;
        return false;
    }
    return ghost_leave();
}

static void draw_ghost(void)
{
    int w, h;
    gfx_creature_size(GFX_GHOST, &w, &h);
    float a = s_ghost == GH_IN ? s_ghost_t / GHOST_IN : s_ghost == GH_OUT ? 1 - s_ghost_t / GHOST_OUT : 1;
    if (a < 0)
        a = 0;
    float rise = s_ghost == GH_IN ? (1 - a) * 14 : s_ghost == GH_OUT ? -(1 - a) * 18 : 0;  // up in, up out
    float foot = GHOST_FOOT + sinf(s_time * 1.6f) * 3 + rise;
    // His crystal's light (the picture lost its glow with the backdrop)
    float gx = CREATURE_CX - w / 2.0f + GHOST_CRYSTAL_X, gy = foot - h + GHOST_CRYSTAL_Y;
    float glow = 0.6f + 0.4f * sinf(s_time * 2.4f);
    gfx_circle(gx, gy, 11 + 4 * glow, T_CRYSTAL_GLOW_A((u8)((30 + 40 * glow) * a)));
    gfx_circle(gx, gy, 5 + 2 * glow, T_CRYSTAL_CORE_A((u8)((40 + 60 * glow) * a)));
    gfx_creature(GFX_GHOST, CREATURE_CX, foot, 1, 1, a * 0.92f, T_CREATURE_FLASH, 0);
}

void battle_ui_draw_bottom(void)
{
    if (!battle_ui_ghost_active())
        return;
    float a = s_ghost == GH_IN ? s_ghost_t / GHOST_IN : s_ghost == GH_OUT ? 1 - s_ghost_t / GHOST_OUT : 1;
    if (a <= 0.02f)
        return;
    ui_scrim(BOTTOM_W, SCREEN_H);
    if (s_ghost != GH_TALK)
        return;  // the words only while he's all there
    ui_dialog(GH_DLG_X, GH_DLG_Y, GH_DLG_W, GH_DLG_H);
    gfx_text(BOTTOM_W / 2, GH_DLG_Y + 14, 13, T_INK_RED, TEXT_CENTER, "%s", GHOST_NAME);
    gfx_text_wrap((BOTTOM_W - GHOST_TEXT_W) / 2, GH_DLG_Y + 38, GHOST_TEXT_SIZE, T_INK, GHOST_TEXT_W,
                  g_ghost_lines[s_page]);
    for (int i = 0; i < GHOST_PAGES; i++)  // which page
        gfx_circle(BOTTOM_W / 2 + (i - (GHOST_PAGES - 1) / 2.0f) * 10, GH_BTN_Y - 12, 2.5f,
                   i == s_page ? T_INK_RED : T_PARCH_EDGE);
    ui_button(UI_ID_GHOST, GH_BTN_X, GH_BTN_Y, GH_BTN_W, GH_BTN_H,
              s_page + 1 < GHOST_PAGES ? "Next" : "To battle!", 13, UI_FOCUS);
}

void battle_ui_draw_top(void)
{
    char note[96];
    int e = s_b->energy;
    if (e >= BATTLE_ENERGY_MAX) {
        snprintf(note, sizeof(note), tr("Energy %d (full)"), e);
    } else {
        long long ms = (long long)osGetTime();
        int left = 60 - (int)((ms / 1000) % 60);  // the next whole minute by the clock
        snprintf(note, sizeof(note), tr("Energy %d, +1 in 0:%02d"), e, left >= 60 ? 0 : left);
    }
    ui_top_draw_header_as("BATTLEFIELD", note, (float)e / BATTLE_ENERGY_MAX);

    draw_stage();
    if (s_ghost != GH_NONE) {
        draw_ghost();
    } else if (s_b->creature != CREATURE_NONE) {
        draw_creature();
        draw_info();
        draw_intro();
    }
    spell_fx_draw();
    draw_hits();
    draw_beaten();

    if (s_ghost != GH_NONE)
        ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER, "A: next   B: skip");
    else if (!ui_top_draw_toast()) {
        if (e < BATTLE_CAST_ENERGY)
            ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_ENERGY_LOW, TEXT_CENTER,
                           "Out of energy: 1 more each minute, or see the Mystic");
        else
            ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER,
                           "Drop one element on another to cast (%d energy)   B: Map", BATTLE_CAST_ENERGY);
    }
}
