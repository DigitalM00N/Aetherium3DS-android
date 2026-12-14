#include "lang.h"
#include "visitor_ui.h"

#include <math.h>
#include <string.h>

#include "audio.h"
#include "fx.h"
#include "gfx.h"
#include "ui.h"
#include "visitor_art.h"

#define SCALE        2.0f
#define WALK_SPEED   34.0f   // px/s
#define WALK_FRAME   0.12f   // s per walk frame
#define GRAVITY      900.0f  // px/s^2
#define LAND_TIME    0.18f
#define HAPPY_TIME   1.1f
#define SHAKE_TIME   0.8f
#define SHRUG_TIME   0.6f
#define SAY_TIME     4.0f    // the request stays up this long
#define REPLY_TIME   2.6f
#define FADE_TIME    0.45f
#define TAP_SLOP     5.0f
#define HIT_PAD      4.0f
#define OFF_RIGHT    (BOTTOM_W + 6.0f)

typedef enum { A_GONE, A_ENTER, A_STAND, A_HELD, A_FALL, A_LAND, A_RETURN, A_HAPPY, A_SHAKE, A_SHRUG, A_LEAVE } Act;

static VisitState* s_visit;
static GameState* s_game;
static Act s_act = A_GONE;
static int s_who = -1;          // g_visitors index on screen
static float s_x, s_y;          // left edge; y = feet (TRAY_Y on the floor)
static float s_vy;
static float s_t;               // time in the current act
static float s_anim;            // free-running, for idle and walking
static bool s_face_right;
static bool s_leaving;          // after landing: shrug and go (dismissed)
static float s_grab_dx, s_grab_dy, s_grab_x0, s_grab_y0;
static bool s_grab_moved;
static char s_say[100*3];         // the bubble's text
static float s_say_t;           // seconds left to show it
static VisitorEvent s_event;
static int s_aether;

void visitor_ui_init(VisitState* v, GameState* g)
{
    s_visit = v;
    s_game = g;
    s_act = A_GONE;
    s_who = -1;
    s_say_t = 0;
    s_event = VISITOR_EV_NONE;
}

VisitorEvent visitor_ui_take_event(void)
{
    VisitorEvent e = s_event;
    s_event = VISITOR_EV_NONE;
    return e;
}

int visitor_ui_last_aether(void)
{
    return s_aether;
}

static void say(const char* text, float secs)
{
    strncpy(s_say, text, sizeof(s_say) - 1);
    s_say[sizeof(s_say) - 1] = '\0';
    s_say_t = secs;
}

static void enter(void)
{
    s_who = visit_visitor(s_visit);
    s_act = A_ENTER;
    s_x = OFF_RIGHT;
    s_y = TRAY_Y;
    s_t = 0;
    s_face_right = false;
    s_leaving = false;
    s_say_t = 0;
}

static void leave(void)
{
    s_act = A_LEAVE;
    s_face_right = true;
    s_t = 0;
}

// Leaves (unhelped): the setting was turned off, or dropped on Clear.
static void send_away(void)
{
    visit_dismiss(s_visit);
    s_event = VISITOR_EV_DISMISSED;
}

void visitor_ui_update(float dt, bool play, int combos, bool enabled)
{
    s_anim += dt;
    if (s_say_t > 0)
        s_say_t -= dt;

    if (!enabled && s_visit->request >= 0 && s_act != A_HELD) {
        send_away();
        if (s_act != A_GONE)
            leave();
    }
    if (enabled && s_act == A_GONE && s_visit->request >= 0)
        enter();  // a visitor saved from last time comes back
    if (enabled && play && s_act == A_GONE && visit_update(s_visit, s_game, dt, combos)) {
        enter();
        s_event = VISITOR_EV_ARRIVED;
    }

    s_t += dt;
    float home = VISITOR_HOME_X;
    switch (s_act) {
    case A_GONE:
    case A_HELD:
        break;
    case A_ENTER:
    case A_RETURN:
        s_face_right = s_x < home;
        s_x += (s_face_right ? 1 : -1) * WALK_SPEED * dt;
        if ((s_face_right && s_x >= home) || (!s_face_right && s_x <= home)) {
            s_x = home;
            bool first = s_act == A_ENTER;
            s_act = A_STAND;
            s_t = 0;
            if (first && s_visit->request >= 0)
                say(g_requests[s_visit->request].text, SAY_TIME);
        }
        break;
    case A_STAND:
        break;
    case A_FALL:
        s_vy += GRAVITY * dt;
        s_y += s_vy * dt;
        if (s_y >= TRAY_Y) {
            s_y = TRAY_Y;
            s_act = A_LAND;
            s_t = 0;
            audio_play(SFX_DROP);
        }
        break;
    case A_LAND:
        if (s_t >= LAND_TIME) {
            s_t = 0;
            s_act = s_leaving ? A_SHRUG : A_RETURN;
        }
        break;
    case A_SHRUG:
        if (s_t >= SHRUG_TIME)
            leave();
        break;
    case A_HAPPY:
        if (s_t >= HAPPY_TIME)
            leave();
        break;
    case A_SHAKE:
        if (s_t >= SHAKE_TIME) {
            s_act = A_STAND;
            s_t = 0;
        }
        break;
    case A_LEAVE:
        s_x += WALK_SPEED * 1.4f * dt;
        if (s_x >= OFF_RIGHT) {
            s_act = A_GONE;
            s_who = -1;
        }
        break;
    }
}

// --- Touch ---------------------------------------------------------------------------
// Only at home: once dropped, the visitor can't be picked up or answered until it has fallen,
// landed and walked all the way back to its spot.
static bool interactive(void)
{
    return s_who >= 0 && s_visit->request >= 0 && (s_act == A_STAND || s_act == A_SHAKE || s_act == A_HELD);
}

// The visitor's box: the sprite's width, from the hat's top to the feet.
static bool in_box(float px, float py, float pad)
{
    float top = s_y - 16 * SCALE;
    return px >= s_x - pad && px < s_x + VISITOR_W + pad && py >= top - pad && py < s_y + pad;
}

bool visitor_ui_hit(float px, float py)
{
    return interactive() && s_act != A_HELD && in_box(px, py, HIT_PAD);
}

void visitor_ui_grab(float px, float py)
{
    s_grab_x0 = px;
    s_grab_y0 = py;
    s_grab_dx = px - s_x;
    s_grab_dy = py - s_y;
    s_grab_moved = false;
    s_act = A_HELD;
    s_t = 0;
}

void visitor_ui_move(float px, float py)
{
    if (s_act != A_HELD)
        return;
    float dx = px - s_grab_x0, dy = py - s_grab_y0;
    if (dx * dx + dy * dy > TAP_SLOP * TAP_SLOP) {
        if (!s_grab_moved)
            audio_play(SFX_PICK);
        s_grab_moved = true;
    }
    if (!s_grab_moved)
        return;
    s_x = px - VISITOR_W / 2;  // held by the hood: hangs below the stylus
    s_y = py + 15 * SCALE;
    if (s_x < -4)
        s_x = -4;
    if (s_x > BOTTOM_W - VISITOR_W + 4)
        s_x = BOTTOM_W - VISITOR_W + 4;
    if (s_y > TRAY_Y)
        s_y = TRAY_Y;
}

bool visitor_ui_held(void)
{
    return s_act == A_HELD;
}

const char* visitor_ui_name(void)
{
    return tr(s_who >= 0 ? g_visitors[s_who].name : "visitor");
}

void visitor_ui_release(bool on_clear)
{
    if (s_act != A_HELD)
        return;
    if (!s_grab_moved) {  // a tap: say it again
        s_act = A_STAND;
        s_t = 0;
        say(g_requests[s_visit->request].text, SAY_TIME);
        audio_play(SFX_CLICK);
        return;
    }
    s_act = A_FALL;
    s_vy = 0;
    s_t = 0;
    s_say_t = 0;
    if (on_clear) {
        s_leaving = true;
        fx_burst(CLEAR_X + CLEAR_W / 2, BTN_ROW_Y + BTN_ROW_H / 2, T_RGB_DUST, 8, 70);
        audio_play(SFX_REMOVE);
        send_away();
    }
}

bool visitor_ui_takes(float px, float py)
{
    return interactive() && s_act != A_HELD && in_box(px, py, HIT_PAD + 6);
}

bool visitor_ui_would_take(ElementId e)
{
    return visit_accepts(s_game, s_visit->request, e);
}

VisitAnswer visitor_ui_give(ElementId e)
{
    int r = s_visit->request;
    VisitAnswer a = visit_answer(s_visit, s_game, e, &s_aether);
    if (a == VISIT_WRONG) {
        s_act = A_SHAKE;
        s_t = 0;
        say(visit_wrong_line(s_visit, s_game, e), REPLY_TIME);
        audio_play(SFX_FIZZLE);
        return a;
    }
    s_act = A_HAPPY;
    s_t = 0;
    say(visit_thanks_line(s_visit, r, a), REPLY_TIME + 0.6f);
    s_event = a == VISIT_BEST ? VISITOR_EV_HELPED_BEST : VISITOR_EV_HELPED;
    u32 col = gfx_rgb24(g_visitors[s_who].scarf);
    fx_burst(s_x + VISITOR_W / 2, s_y - 16, col, a == VISIT_BEST ? 26 : 14, 120);
    audio_play(SFX_DISCOVER);
    return a;
}

// --- Drawing ---------------------------------------------------------------------------
static VisPose pose(void)
{
    switch (s_act) {
    case A_ENTER:
    case A_RETURN:
    case A_LEAVE: {
        static const VisPose walk[4] = { VIS_WALK1, VIS_WALK2, VIS_WALK3, VIS_WALK2 };
        return walk[(int)(s_anim / WALK_FRAME) & 3];
    }
    case A_HELD:
        return s_grab_moved ? VIS_HELD : VIS_IDLE;
    case A_FALL:
        return VIS_HELD;
    case A_LAND:
        return VIS_BOB;
    case A_HAPPY:
        return VIS_HAPPY;
    case A_SHAKE:
        return ((int)(s_t / 0.13f) & 1) ? VIS_LOOK_LEFT : VIS_LOOK_RIGHT;
    case A_SHRUG:
        return VIS_SHRUG;
    default: {
        // Idle: a slow bob, a glance around now and then, the odd blink.
        float c = fmodf(s_anim, 7.0f);
        if (c > 3.0f && c < 3.7f)
            return VIS_LOOK_LEFT;
        if (c > 5.2f && c < 5.8f)
            return VIS_LOOK_RIGHT;
        if (fmodf(s_anim, 3.3f) < 0.12f)
            return VIS_BLINK;
        return ((int)(s_anim / 0.55f) & 1) ? VIS_BOB : VIS_IDLE;
    }
    }
}

static u32 colour_of(char ch, int who, bool silhouette)
{
    if (silhouette)
        return T_SILHOUETTE;
    if (ch == 'R')
        return gfx_rgb24(g_visitors[who].scarf);
    return gfx_rgb24(g_vis_colours[(unsigned char)ch & 127]);
}

// One row of pixel letters as runs of rectangles; `flip` mirrors it.
static void draw_row(const char* row, float x, float y, float s, bool flip, int who, bool silhouette)
{
    for (int i = 0; i < VIS_W;) {
        char ch = row[i];
        int j = i + 1;
        while (j < VIS_W && row[j] == ch)
            j++;
        if (ch != '.') {
            float rx = flip ? x + (VIS_W - j) * s : x + i * s;
            gfx_rect(rx, y, (j - i) * s, s, colour_of(ch, who, silhouette));
        }
        i = j;
    }
}

// Pose `p` of visitor `who`, with the sprite's bottom row on `floor`.
static void draw_sprite(int who, VisPose p, float x, float floor, float s, bool flip, bool silhouette)
{
    const VisFrame* f = &g_vis_frames[p];
    float top = floor - (VIS_H - 1) * s;  // row VIS_H - 2 holds the feet; the last row is for hops
    for (int r = 0; r < VIS_H; r++)
        draw_row(f->rows[r], x, top + r * s, s, flip, who, silhouette);
    const char* const* hat = g_vis_hats[who];
    if (hat[0])
        for (int r = 0; r < VIS_HAT_ROWS; r++)
            draw_row(hat[r], x, top + (f->head_y - (VIS_HAT_ROWS - 1) + r) * s, s, flip, who, silhouette);
}

void visitor_ui_draw_figure(int visitor, float x, float floor, float scale, bool silhouette)
{
    VisPose p = ((int)(s_anim / 0.55f) & 1) ? VIS_BOB : VIS_IDLE;
    draw_sprite(visitor, silhouette ? VIS_IDLE : p, x, floor, scale, false, silhouette);
}

static void draw_bubble(void)
{
    if (s_say_t <= 0 || s_who < 0)
        return;
    float a = s_say_t < FADE_TIME ? s_say_t / FADE_TIME : 1.0f;
    float x = VISIT_BUBBLE_X, y = TRAY_Y - 3 - VISIT_BUBBLE_H, w = VISIT_BUBBLE_W, h = VISIT_BUBBLE_H;
    u32 paper = ui_mix(T_FELT, T_PARCH, a), rim = ui_mix(T_FELT, T_PARCH_RIM, a);
    u32 ink = ui_mix(T_FELT, T_INK, a);
    gfx_rrect(x + 1, y + 2, w, h, 6, ui_mix(T_FELT, T_BUBBLE_SHADOW, a));  // shadow
    gfx_rrect(x - 1, y - 1, w + 2, h + 2, 7, rim);
    gfx_rrect(x, y, w, h, 6, paper);
    // The tail points at the visitor (towards their head, whichever way they stand).
    float tx = x + w - 1, ty = y + h / 2;
    gfx_triangle(tx - 1, ty - 6, tx - 1, ty + 4, tx + 6, ty + 1, rim);
    gfx_triangle(tx - 2, ty - 5, tx - 2, ty + 3, tx + 4, ty + 1, paper);
    // Two lines at most (tests/test_visitors.c checks every line fits); one line sits centred.
    float lines = gfx_text_width(VISIT_TEXT_SIZE, s_say) > VISIT_BUBBLE_TEXT_W ? 2 : 1;
    float ty0 = y + (h - lines * VISIT_TEXT_SIZE) / 2 - 1;
    gfx_text_wrap(x + VISIT_BUBBLE_PAD, ty0, VISIT_TEXT_SIZE, ink, VISIT_BUBBLE_TEXT_W, s_say);
}

void visitor_ui_draw(bool target)
{
    if (s_act == A_GONE || s_who < 0)
        return;
    bool flip = s_face_right;
    VisPose p = pose();
    float x = (int)s_x, y = (int)s_y;
    if (s_act == A_HAPPY)  // a little hop for joy
        y -= (int)(fabsf(sinf(s_t * 9.0f)) * 5.0f);
    if (s_act == A_LAND)
        y += 1;
    if (s_act == A_HELD || s_act == A_FALL)  // a shadow on the floor below
        C2D_DrawEllipseSolid(x + 2, TRAY_Y - 3, 0.5f, VISITOR_W - 4, 5, T_SHADOW);
    if (target)
        ui_target_ring(x - 6, y - 16 * SCALE - 4, VISITOR_W + 12, 16 * SCALE + 8, true);
    draw_sprite(s_who, p, x, y, SCALE, flip, false);
    draw_bubble();
}
