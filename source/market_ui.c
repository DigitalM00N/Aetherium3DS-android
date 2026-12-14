#include "lang.h"
// The Market's screens: see market_ui.h.
#include "market_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "fx.h"
#include "gfx.h"
#include "layout.h"
#include "theme.h"
#include "ui.h"

// Bottom screen: three stalls side by side, then Close and Refresh. The confirm step is a
// dialog over them.
#define MK_STALL_W  96
#define MK_STALL_GAP 8
#define MK_STALL_X0 ((BOTTOM_W - 3 * MK_STALL_W - 2 * MK_STALL_GAP) / 2)
#define MK_STALL_Y  28
#define MK_STALL_H  158
#define MK_AWNING_H 16
#define MK_ICON_Y   (MK_STALL_Y + 56)   // centre of the element's icon
#define MK_NAME_Y   (MK_STALL_Y + 84)
#define MK_PAYS_Y   (MK_STALL_Y + 118)
#define MK_BTN_Y    198
#define MK_BTN_H    26
#define MK_BTN_W    120
#define MK_CLOSE_X  28
#define MK_REFRESH_X (BOTTOM_W - 28 - MK_BTN_W)
#define MK_DLG_X    40
#define MK_DLG_Y    48
#define MK_DLG_W    240
#define MK_DLG_H    140
#define MK_YES_W    92
#define MK_NO_X     (MK_DLG_X + 20)
#define MK_YES_X    (MK_DLG_X + MK_DLG_W - 20 - MK_YES_W)
#define MK_YES_Y    (MK_DLG_Y + MK_DLG_H - 40)
// Top card: the shopkeeper's portrait (gfx/ui/merchant.png, tools/make_merchant_portrait.py),
// 72 x 75 art pixels drawn 2x like the Mystic's, and his speech bubble beside it.
#define MERCHANT_W   144
#define MERCHANT_H   150
#define MERCHANT_X   (TOP_CARD_X + 12)
#define MERCHANT_Y   (TOP_CARD_Y + 10)
#define MERCHANT_PX  2
#define MK_BUBBLE_X  (MERCHANT_X + MERCHANT_W + 16)
#define MK_BUBBLE_R  (TOP_CARD_X + TOP_CARD_W - 12)
#define MK_BUBBLE_Y  (TOP_CARD_Y + 38)
#define MK_BUBBLE_H  (TOP_CARD_H - 50)

enum { C_CLOSE, C_REFRESH, C_NO, C_YES };  // ids: UI_ID_MARKET0 + control
#define ID(c) (UI_ID_MARKET0 + (c))

static bool s_open;
static GameState* s_game;
static MarketState* s_market;
static bool s_confirm;
static float s_t;
// The shopkeeper
static KeeperSay s_say;
static bool s_refreshed;  // he's telling of a refresh just bought

// What he should be saying now.
static void choose_line(void)
{
    KeeperSay say = market_keeper_say(s_market);
    if (s_confirm)
        say = KEEPER_ASK;
    else if (s_refreshed && say == KEEPER_RULES)
        say = KEEPER_REFRESHED;
    s_say = say;
}

int market_today(void)
{
    return (int)((long long)osGetTime() / MARKET_DAY_MS);
}

long long market_ms_to_tomorrow(void)
{
    return MARKET_DAY_MS - (long long)osGetTime() % MARKET_DAY_MS;
}

void market_ui_open(GameState* g, MarketState* m)
{
    s_game = g;
    s_market = m;
    s_open = true;
    s_confirm = false;
    s_t = 0;
    market_update(m, g, market_today());
    s_refreshed = false;
    choose_line();
    fx_clear();
}

bool market_ui_is_open(void)
{
    return s_open;
}

static MarketUiEvent leave(void)
{
    audio_play(SFX_CLICK);
    s_open = false;
    fx_clear();
    return MARKET_UI_CLOSED;
}

static void ask(void)
{
    ui_press(ID(C_REFRESH));
    if (market_can_refresh(s_market, s_game, market_today()) != REFRESH_OK) {
        audio_play(SFX_FIZZLE);
        return;
    }
    audio_play(SFX_CLICK);
    s_confirm = true;
}

static MarketUiEvent refresh(void)
{
    s_confirm = false;
    ui_press(ID(C_YES));
    if (market_refresh(s_market, s_game, market_today()) != REFRESH_OK) {
        audio_play(SFX_FIZZLE);
        return MARKET_UI_NONE;
    }
    audio_play(SFX_EARN);
    s_refreshed = true;
    for (int i = 0; i < MARKET_SLOTS; i++)
        if (market_stall(s_market, i) == STALL_IN_DEMAND)
            fx_burst(MK_STALL_X0 + i * (MK_STALL_W + MK_STALL_GAP) + MK_STALL_W / 2.0f, MK_ICON_Y, T_RGB_COIN_BURST,
                     10, 60);
    return MARKET_UI_REFRESHED;
}

static bool hit(const touchPosition* t, float x, float y, float w, float h)
{
    return t->px >= x && t->px < x + w && t->py >= y && t->py < y + h;
}

MarketUiEvent market_ui_input(u32 down)
{
    if (!s_open)
        return MARKET_UI_NONE;
    s_t += 1.0f / 60;
    fx_update(1.0f / 60);
    if (market_update(s_market, s_game, market_today())) {  // midnight while looking
        s_confirm = false;
        s_refreshed = false;
    }
    choose_line();

    touchPosition t = { 0, 0 };
    bool touch = down & KEY_TOUCH;
    if (touch)
        hidTouchRead(&t);

    if (s_confirm) {
        if ((down & KEY_A) || (touch && hit(&t, MK_YES_X, MK_YES_Y, MK_YES_W, MK_BTN_H)))
            return refresh();
        if ((down & (KEY_B | KEY_START)) || (touch && hit(&t, MK_NO_X, MK_YES_Y, MK_YES_W, MK_BTN_H))) {
            ui_press(ID(C_NO));
            audio_play(SFX_CLICK);
            s_confirm = false;
        }
        return MARKET_UI_NONE;
    }
    if (down & (KEY_B | KEY_START)) {
        ui_press(ID(C_CLOSE));
        return leave();
    }
    if (down & KEY_Y)
        ask();
    if (touch) {
        if (hit(&t, MK_CLOSE_X, MK_BTN_Y, MK_BTN_W, MK_BTN_H))
            return leave();
        if (hit(&t, MK_REFRESH_X, MK_BTN_Y, MK_BTN_W, MK_BTN_H))
            ask();
    }
    return MARKET_UI_NONE;
}

// --- Drawing ------------------------------------------------------------------------------
static void time_left(char* buf, size_t n)
{
    long long m = (market_ms_to_tomorrow() + 59999) / 60000;  // minutes, rounded up
    if (m >= 60)
        snprintf(buf, n, tr("%dh %dm"), (int)(m / 60), (int)(m % 60));
    else
        snprintf(buf, n, tr("%dm"), (int)m);
}

void market_ui_draw_top(void)
{
    ui_desk();
    char left[24], note[96];
    time_left(left, sizeof(left));
    snprintf(note, sizeof(note), tr("New demand in %s"), left);
    float day = 1 - (float)market_ms_to_tomorrow() / MARKET_DAY_MS;
    ui_header("MARKET", note, day);
    ui_aether(LAYOUT_AETHER_X, LAYOUT_RIBBON_Y + 2, s_game->aether, 0, 0, 0);
    ui_card(TOP_CARD_X, TOP_CARD_Y, TOP_CARD_W, TOP_CARD_H, 0);

    // The shopkeeper in a brass frame
    gfx_rrect(MERCHANT_X - 3, MERCHANT_Y - 3, MERCHANT_W + 6, MERCHANT_H + 6, 4, T_PARCH_RIM);
    gfx_rrect(MERCHANT_X - 2, MERCHANT_Y - 2, MERCHANT_W + 4, MERCHANT_H + 4, 3, T_BRASS_DARK);
    gfx_art(UI_ART_MERCHANT, MERCHANT_X, MERCHANT_Y);

    // His name, and his words in a bubble that points at him
    float bx = MK_BUBBLE_X, bw = MK_BUBBLE_R - MK_BUBBLE_X, by = MK_BUBBLE_Y;
    gfx_text(bx + 2, TOP_CARD_Y + 14, 16, T_INK_RED, TEXT_LEFT, "The Shopkeeper");
    gfx_text(MK_BUBBLE_R, TOP_CARD_Y + 17, 11, T_INK_DIM, TEXT_RIGHT, "%d / %d wanted", market_left(s_market),
             MARKET_SLOTS);
    float ty = by + 34;
    gfx_triangle(bx + 1, ty - 8, bx + 1, ty + 8, bx - 12, ty + 2, T_BUBBLE_RIM);
    gfx_rrect(bx, by, bw, MK_BUBBLE_H, 7, T_BUBBLE_RIM);
    gfx_rrect(bx + 1, by + 1, bw - 2, MK_BUBBLE_H - 2, 6, T_BUBBLE);
    gfx_triangle(bx + 2, ty - 6, bx + 2, ty + 6, bx - 9, ty + 2, T_BUBBLE);
    gfx_text_wrap(bx + (bw - KEEPER_TEXT_W) / 2, by + 9, KEEPER_TEXT_SIZE, T_INK, KEEPER_TEXT_W,
                  g_keeper_lines[s_say]);

    MarketRefresh r = market_can_refresh(s_market, s_game, market_today());
    const char* help = s_confirm             ? "A: refresh   B: cancel"
                       : r == REFRESH_OK     ? "Y: refresh (100 Aether)   B: back to the map"
                                             : "B: back to the map";
    ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER, "%s", help);
}

// A striped awning across the top of a stall, with a scalloped edge.
static void awning(float x, float y, u32 stripe)
{
    for (int i = 0; i * 12 < MK_STALL_W; i++) {
        float sx = x + i * 12, w = sx + 12 > x + MK_STALL_W ? x + MK_STALL_W - sx : 12;
        u32 c = i % 2 ? T_AWNING_CREAM : stripe;
        gfx_rect(sx, y, w, MK_AWNING_H - 4, c);
        gfx_circle(sx + 6, y + MK_AWNING_H - 5, 5, c);
    }
    gfx_rect(x, y + MK_AWNING_H - 6, MK_STALL_W, 1, T_SHADOW_SOFT);
}

static void stall(int i)
{
    u32 stripe = i == 1 ? T_AWNING_BLUE : T_AWNING_RED;  // like the map's stalls
    float x = MK_STALL_X0 + i * (MK_STALL_W + MK_STALL_GAP), cx = x + MK_STALL_W / 2.0f;
    StallState st = market_stall(s_market, i);
    ui_card(x, MK_STALL_Y, MK_STALL_W, MK_STALL_H, UI_ON_FELT);
    awning(x, MK_STALL_Y, stripe);

    if (st == STALL_OUT_OF_STOCK) {
        gfx_text(cx, MK_ICON_Y - 6, 13, T_INK_DIM, TEXT_CENTER, "Out of stock");
        gfx_text_wrap(x + 10, MK_NAME_Y, 11, T_INK_FAINT, MK_STALL_W - 20, "Nothing new can be made from what you've found.");
        return;
    }
    ElementId e = s_market->want[i];
    gfx_circle(cx, MK_ICON_Y, 23, T_PARCH_RIM);  // a small dish for the element
    gfx_circle(cx, MK_ICON_Y, 22, T_PARCH_EDGE);
    gfx_icon_centered(e, cx, MK_ICON_Y, 1.0f);
    const char* name = element_name(e);
    float size = gfx_text_width(13, name) <= MK_STALL_W - 8 ? 13 : 11;
    gfx_text(cx, MK_NAME_Y, size, T_INK, TEXT_CENTER, "%s", name);
    gfx_text(cx, MK_NAME_Y + 16, 11, T_INK_DIM, TEXT_CENTER, "%s", g_categories[g_elements[e].category].name);
    gfx_rect(x + 10, MK_PAYS_Y - 8, MK_STALL_W - 20, 1, T_PARCH_EDGE);
    gfx_text(cx, MK_PAYS_Y, 11, T_INK_DIM, TEXT_CENTER, st == STALL_SOLD ? "Paid" : "Pays");
    ui_aether(cx, MK_PAYS_Y + 14, market_payout(e), 0, 0, 0);

    if (st == STALL_SOLD) {  // a red stamp across the stall
        gfx_rect(x + 1, MK_STALL_Y + MK_AWNING_H, MK_STALL_W - 2, MK_STALL_H - MK_AWNING_H - 2, T_SOLD_VEIL);
        float sw = 78, sh = 22, sx = cx - sw / 2, sy = MK_ICON_Y + 6;
        gfx_rrect(sx, sy, sw, sh, 3, T_SEAL);
        gfx_rrect(sx + 2, sy + 2, sw - 4, sh - 4, 2, T_PARCH);
        gfx_text(cx, sy + 5, 13, T_SEAL, TEXT_CENTER, "SOLD OUT");
    }
}

void market_ui_draw_bottom(void)
{
    ui_mat();
    ui_text_shadow(BOTTOM_W / 2, 9, 13, T_GLOW, TEXT_CENTER, "%s", "In demand today");
    for (int i = 0; i < MARKET_SLOTS; i++)
        stall(i);

    MarketRefresh r = market_can_refresh(s_market, s_game, market_today());
    ui_button(ID(C_CLOSE), MK_CLOSE_X, MK_BTN_Y, MK_BTN_W, MK_BTN_H, "Close", 13, 0);
    char label[24*3];
    if (r == REFRESH_USED)
        snprintf(label, sizeof(label), "Refreshed today");
    else
        snprintf(label, sizeof(label), tr("Refresh: %d"), MARKET_REFRESH_COST);
    ui_button(ID(C_REFRESH), MK_REFRESH_X, MK_BTN_Y, MK_BTN_W, MK_BTN_H, label, 13, r == REFRESH_OK ? 0 : UI_DISABLED);
    fx_draw();

    if (s_confirm) {
        ui_scrim(BOTTOM_W, SCREEN_H);
        ui_dialog(MK_DLG_X, MK_DLG_Y, MK_DLG_W, MK_DLG_H);
        float cx = MK_DLG_X + MK_DLG_W / 2.0f;
        gfx_text(cx, MK_DLG_Y + 26, 13, T_INK_RED, TEXT_CENTER, "Refresh the Market");
        gfx_text(cx, MK_DLG_Y + 44, 13, T_INK, TEXT_CENTER, "for %d Aether?", MARKET_REFRESH_COST);
        gfx_text_wrap(MK_DLG_X + 18, MK_DLG_Y + 66, 11, T_INK_DIM, MK_DLG_W - 36,
                      "Stalls that haven't sold get new demand. You can do this once a day.");
        ui_button(ID(C_NO), MK_NO_X, MK_YES_Y, MK_YES_W, MK_BTN_H, "Cancel", 13, 0);
        ui_button(ID(C_YES), MK_YES_X, MK_YES_Y, MK_YES_W, MK_BTN_H, "Refresh", 13, UI_FOCUS);
    }
}
