#include "lang.h"
// The Mystic's Shack: see shack.h.
#include "shack.h"

#include <math.h>
#include <stdio.h>

#include "audio.h"
#include "fx.h"
#include "gfx.h"
#include "layout.h"
#include "places.h"
#include "playcoin.h"
#include "theme.h"
#include "ui.h"

// Bottom screen: a card with the coins held, the Aether purse and the amount to give, then
// Close and Exchange. The confirm step is a dialog over it.
#define SK_CARD_X 16
#define SK_CARD_Y 28
#define SK_CARD_W (BOTTOM_W - 2 * SK_CARD_X)
#define SK_CARD_H 156
#define SK_ROW_X  (SK_CARD_X + 16)
#define SK_ROW_R  (SK_CARD_X + SK_CARD_W - 16)  // right edge of the rows
#define SK_COINS_Y (SK_CARD_Y + 14)
#define SK_PURSE_Y (SK_CARD_Y + 36)
#define SK_RULE_Y  (SK_CARD_Y + 60)
#define SK_STEP_Y  (SK_CARD_Y + 92)             // the - amount + All row
#define SK_STEP_H  24
#define SK_MINUS_X SK_ROW_X
#define SK_STEP_W  34
#define SK_PLUS_X  (SK_ROW_X + 128)
#define SK_ALL_X   (SK_PLUS_X + SK_STEP_W + 12)
#define SK_ALL_W   (SK_ROW_R - SK_ALL_X)
#define SK_GIVES_Y (SK_STEP_Y + SK_STEP_H + 10)
#define SK_FOR_W   56                           // Aether | Energy, right of "Coins to give"
#define SK_FOR_H   18
#define SK_FOR_Y   (SK_RULE_Y + 5)
#define SK_ENERGY_X (SK_ROW_R - SK_FOR_W)
#define SK_AETHER_X (SK_ENERGY_X - SK_FOR_W - 10)  // room for the chosen ring between
#define SK_BTN_Y   198
#define SK_BTN_H   26
#define SK_BTN_W   120
#define SK_CLOSE_X 28
#define SK_GO_X    (BOTTOM_W - 28 - SK_BTN_W)
// The confirm dialog
#define SK_DLG_X   40
#define SK_DLG_Y   48
#define SK_DLG_W   240
#define SK_DLG_H   140
#define SK_YES_W   92
#define SK_NO_X    (SK_DLG_X + 20)
#define SK_YES_X   (SK_DLG_X + SK_DLG_W - 20 - SK_YES_W)
#define SK_YES_Y   (SK_DLG_Y + SK_DLG_H - 40)

// The Mystic's portrait (gfx/ui/mystic.png, tools/make_mystic_portrait.py): 72 x 75 art pixels
// drawn 2x, at the left of the top card. Where the crystal and his eyes are, in art pixels:
#define MYSTIC_W         144
#define MYSTIC_H         150
#define MYSTIC_X         (TOP_CARD_X + 12)
#define MYSTIC_Y         (TOP_CARD_Y + 10)
#define MYSTIC_PX        2
#define MYSTIC_CRYSTAL_X 9.7f
#define MYSTIC_CRYSTAL_Y 16.1f
#define MYSTIC_EYE_Y     25
#define MYSTIC_EYE_L     36
#define MYSTIC_EYE_R     42
#define SK_GAIN_TIME    1.6f

enum { C_CLOSE, C_MINUS, C_PLUS, C_ALL, C_GO, C_NO, C_YES, C_AETHER, C_ENERGY };  // ids: UI_ID_SHACK0 + control
#define ID(c) (UI_ID_SHACK0 + (c))

// What the Mystic last said about (and what the screen shows)
typedef enum {
    SAY_GREET,     // coins to give
    SAY_NO_COINS,
    SAY_FULL,      // the Aether purse can't take any more
    SAY_ASK,       // the confirm dialog is up
    SAY_DONE,      // an exchange just went through
    SAY_FAILED,    // the coins couldn't be taken (nothing was)
    SAY_NO_SENSE,  // the Play Coins can't be read on this system
} Say;

static bool s_open;
static GameState* s_game;
static BattleState* s_battle;
static bool s_energy_ok;  // the Battlefield is revealed: coins can become energy
static bool s_for_energy; // ... and that's what they're for now (kept between visits)
static int s_last_energy; // energy from the last exchange
static bool s_known;     // the coin count could be read
static int s_coins;      // held
static int s_amount;     // to give
static bool s_confirm;
static Say s_say;
static int s_last_gain;  // Aether from the last exchange
static float s_t;        // seconds open
static float s_gain_t;

static int most(void)
{
    if (!s_known)
        return 0;
    if (s_for_energy)
        return playcoin_for_energy(s_coins, s_battle->energy, BATTLE_ENERGY_MAX);
    return playcoin_exchangeable(s_coins, s_game->aether);
}

// What n coins would give now: Aether, or energy (up to full)
static int gives(int n)
{
    if (!s_for_energy)
        return n * PLAYCOIN_AETHER;
    int room = BATTLE_ENERGY_MAX - s_battle->energy;
    int e = n * PLAYCOIN_ENERGY;
    return e < room ? e : room < 0 ? 0 : room;
}

static void settle(void)
{
    int m = most();
    if (s_amount > m)
        s_amount = m;
    if (s_amount < 1 && m > 0)
        s_amount = 1;
    if (m == 0)
        s_amount = 0;
}

static Say resting_say(void)
{
    if (!s_known)
        return SAY_NO_SENSE;
    if (s_coins == 0)
        return SAY_NO_COINS;
    if (most() == 0)
        return SAY_FULL;
    return SAY_GREET;
}

void shack_open(GameState* g, BattleState* b)
{
    s_game = g;
    s_battle = b;
    s_energy_ok = b && place_unlocked(g, PLACE_BATTLEFIELD);
    if (!s_energy_ok)
        s_for_energy = false;
    s_open = true;
    s_confirm = false;
    s_t = 0;
    s_gain_t = 0;
    s_known = playcoin_read(&s_coins);
    s_amount = most();  // all of them, to start
    settle();
    s_say = resting_say();
    fx_clear();
}

bool shack_is_open(void)
{
    return s_open;
}

static void leave(void)
{
    audio_play(SFX_CLICK);
    s_open = false;
    fx_clear();
}

static void step(int delta)
{
    int before = s_amount;
    s_amount += delta;
    int m = most();
    if (s_amount > m)
        s_amount = m;
    if (s_amount < (m > 0 ? 1 : 0))
        s_amount = m > 0 ? 1 : 0;
    if (s_amount != before)
        audio_play(SFX_CLICK);
}

static void choose(bool energy)
{
    if (!s_energy_ok || energy == s_for_energy)
        return;
    ui_press(ID(energy ? C_ENERGY : C_AETHER));
    audio_play(SFX_CLICK);
    s_for_energy = energy;
    s_amount = most();
    settle();
    s_say = resting_say();
}

static void ask(void)
{
    if (s_amount <= 0)
        return;
    ui_press(ID(C_GO));
    audio_play(SFX_CLICK);
    s_confirm = true;
    s_say = SAY_ASK;
}

static void cancel(void)
{
    audio_play(SFX_CLICK);
    s_confirm = false;
    s_say = resting_say();
}

// The coins go first: if they can't be taken, no Aether is made.
static bool exchange(void)
{
    s_confirm = false;
    int n = s_amount, left;
    ui_press(ID(C_YES));
    if (!playcoin_spend(n, &left)) {
        audio_play(SFX_FIZZLE);
        if (left >= 0)
            s_coins = left;
        else
            s_known = false;
        settle();
        s_say = s_known ? SAY_FAILED : SAY_NO_SENSE;
        return false;
    }
    s_coins = left;
    s_game->places.coins += n;
    if (s_for_energy) {
        s_last_energy = battle_add_energy(s_battle, gives(n));
        s_game->places.energy_coins += n;
        s_last_gain = 0;
    } else {
        s_last_gain = n * PLAYCOIN_AETHER;
        game_add_aether(s_game, s_last_gain);
    }
    s_gain_t = SK_GAIN_TIME;
    s_say = SAY_DONE;
    // the same amount again, if there are coins enough (settle trims it)
    settle();
    audio_play(SFX_EARN);
    float cx = BOTTOM_W / 2.0f, cy = SK_STEP_Y + SK_STEP_H / 2.0f;
    fx_burst(cx, cy, T_RGB_COIN_BURST, 18, 90);
    fx_burst(cx, cy, T_RGB_CRYSTAL, 12, 60);
    return true;
}

static bool hit(const touchPosition* t, float x, float y, float w, float h)
{
    return t->px >= x && t->px < x + w && t->py >= y && t->py < y + h;
}

bool shack_input(u32 down, u32 held, u32 up)
{
    (void)held;
    (void)up;
    if (!s_open)
        return false;
    s_t += 1.0f / 60;
    static unsigned refresh;
    if (++refresh % 60 == 0 && !s_confirm) {
        int balance;
        if (playcoin_read(&balance) && (!s_known || balance != s_coins)) {
            s_known = true;
            s_coins = balance;
            settle();
            s_say = resting_say();
        }
    }
    if (s_gain_t > 0)
        s_gain_t -= 1.0f / 60;
    fx_update(1.0f / 60);

    touchPosition t = { 0, 0 };
    bool touch = down & KEY_TOUCH;
    if (touch)
        hidTouchRead(&t);

    if (s_confirm) {
        if ((down & KEY_A) || (touch && hit(&t, SK_YES_X, SK_YES_Y, SK_YES_W, SK_BTN_H)))
            return exchange();
        if ((down & (KEY_B | KEY_START)) || (touch && hit(&t, SK_NO_X, SK_YES_Y, SK_YES_W, SK_BTN_H))) {
            ui_press(ID(C_NO));
            cancel();
        }
        return false;
    }

    if (down & (KEY_B | KEY_START)) {
        ui_press(ID(C_CLOSE));
        leave();
        return false;
    }
    if (down & (KEY_DLEFT | KEY_CPAD_LEFT))
        step(-1);
    if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT))
        step(+1);
    if (down & (KEY_DUP | KEY_CPAD_UP))
        step(+10);
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN))
        step(-10);
    if (down & KEY_Y)
        step(PLAYCOIN_MAX);
    if (down & KEY_X)
        choose(!s_for_energy);
    if (down & KEY_A)
        ask();
    if (touch) {
        if (hit(&t, SK_CLOSE_X, SK_BTN_Y, SK_BTN_W, SK_BTN_H))
            leave();
        else if (hit(&t, SK_GO_X, SK_BTN_Y, SK_BTN_W, SK_BTN_H))
            ask();
        else if (s_known && hit(&t, SK_MINUS_X, SK_STEP_Y, SK_STEP_W, SK_STEP_H))
            step(-1);
        else if (s_known && hit(&t, SK_PLUS_X, SK_STEP_Y, SK_STEP_W, SK_STEP_H))
            step(+1);
        else if (s_known && hit(&t, SK_ALL_X, SK_STEP_Y, SK_ALL_W, SK_STEP_H))
            step(PLAYCOIN_MAX);
        else if (s_known && s_energy_ok && hit(&t, SK_AETHER_X, SK_FOR_Y, SK_FOR_W, SK_FOR_H))
            choose(false);
        else if (s_known && s_energy_ok && hit(&t, SK_ENERGY_X, SK_FOR_Y, SK_FOR_W, SK_FOR_H))
            choose(true);
    }
    return false;
}

// --- Drawing ------------------------------------------------------------------------------
// A Play Coin: a gold disc with a rim and a glint.
static void coin(float cx, float cy, float r)
{
    gfx_circle(cx, cy, r, T_COIN_DARK);
    gfx_circle(cx, cy, r - 1, T_COIN);
    gfx_circle(cx, cy, r - 3, T_COIN_LIGHT);
    gfx_circle(cx, cy, r - 4, T_COIN);
    gfx_rect((int)(cx - r / 2), (int)(cy - r / 2), 2, 2, T_SHEEN_A(230));
}

static const char* mystic_line(char* buf, size_t n)
{
    switch (s_say) {
    case SAY_GREET:
        if (s_for_energy)
            snprintf(buf, n,
                     tr("%d Play Coin%s... On the Battlefield, each one is worth %d energy, "
                     "if you will part with it."),
                     s_coins, s_coins == 1 ? "" : "s", PLAYCOIN_ENERGY);
        else
            snprintf(buf, n,
                     tr("Ahh... I sense %d Play Coin%s in your pocket. Each one becomes %d Aether, "
                     "if you will part with it."),
                     s_coins, s_coins == 1 ? "" : "s", PLAYCOIN_AETHER);
        break;
    case SAY_NO_COINS:
        snprintf(buf, n,
                 "Your pockets are quiet. Come back tomorrow "
                 "for 10 more Play Coins.");
        break;
    case SAY_FULL:
        if (s_for_energy)
            snprintf(buf, n, "Your energy is already full. Go and spend it on the Battlefield first.");
        else
            snprintf(buf, n, "Your Aether can grow no larger. Spend some, then come back to me.");
        break;
    case SAY_ASK:
        snprintf(buf, n, tr("%d coin%s for %d %s. Shall I?"), s_amount, s_amount == 1 ? "" : "s", gives(s_amount),
                 tr(s_for_energy ? "energy" : "Aether"));
        break;
    case SAY_DONE:
        if (s_for_energy)
            snprintf(buf, n, tr("It is done. %d energy, crackling and ready. Go and fight."), s_last_energy);
        else
            snprintf(buf, n, tr("It is done. %d Aether, drawn fresh from the coins."), s_last_gain);
        break;
    case SAY_FAILED:
        snprintf(buf, n, "The coins slipped through my fingers... Nothing was taken. Try again?");
        break;
    case SAY_NO_SENSE:
        snprintf(buf, n, "The mists are thick today. I cannot sense this system's Play Coins.");
        break;
    }
    return buf;
}

void shack_draw_top(void)
{
    ui_desk();
    char note[96];
    if (s_known)
        snprintf(note, sizeof(note), tr("%d / %d Play Coins"), s_coins, PLAYCOIN_MAX);
    else
        snprintf(note, sizeof(note), "Play Coins unknown");
    ui_header("MYSTIC'S SHACK", note, s_known ? (float)s_coins / PLAYCOIN_MAX : 0);
    float g = s_gain_t > 0 ? s_gain_t / SK_GAIN_TIME : 0;
    ui_aether(LAYOUT_AETHER_X, LAYOUT_RIBBON_Y + 2, s_game->aether, g > 0.6f ? (g - 0.6f) / 0.4f : 0,
              s_last_gain, g);
    ui_card(TOP_CARD_X, TOP_CARD_Y, TOP_CARD_W, TOP_CARD_H, 0);

    // The Mystic's portrait in a brass frame. His crystal breathes light; his eyes kindle while
    // he weighs an offer and blaze as the coins turn to Aether.
    gfx_rrect(MYSTIC_X - 3, MYSTIC_Y - 3, MYSTIC_W + 6, MYSTIC_H + 6, 4, T_PARCH_RIM);
    gfx_rrect(MYSTIC_X - 2, MYSTIC_Y - 2, MYSTIC_W + 4, MYSTIC_H + 4, 3, T_BRASS_DARK);
    gfx_art(UI_ART_MYSTIC, MYSTIC_X, MYSTIC_Y);
    float glow = 0.5f + 0.5f * sinf(s_t * 1.8f);
    if (g > 0)
        glow = 1 + g;
    float gx = MYSTIC_X + MYSTIC_CRYSTAL_X * MYSTIC_PX, gy = MYSTIC_Y + MYSTIC_CRYSTAL_Y * MYSTIC_PX;
    gfx_circle(gx, gy, 9 + 4 * glow, T_CRYSTAL_GLOW_A((u8)(24 + 30 * glow)));
    gfx_circle(gx, gy, 4 + 2 * glow, T_CRYSTAL_CORE_A((u8)(20 + 40 * glow)));
    float eyes = g > 0 ? g : s_confirm ? 0.35f + 0.15f * sinf(s_t * 3) : 0;
    if (eyes > 0) {
        u8 a = (u8)(255 * (eyes > 1 ? 1 : eyes));
        float ey = MYSTIC_Y + MYSTIC_EYE_Y * MYSTIC_PX;
        for (int i = 0; i < 2; i++) {
            float ex = MYSTIC_X + (i ? MYSTIC_EYE_R : MYSTIC_EYE_L) * MYSTIC_PX;
            gfx_circle(ex + 2, ey + 1, 5, T_MYSTIC_EYES_A((u8)(a / 4)));
            gfx_rect(ex, ey, 2 * MYSTIC_PX, MYSTIC_PX, T_MYSTIC_EYES_A(a));
        }
    }

    float tx = MYSTIC_X + MYSTIC_W + 14, tw = TOP_CARD_X + TOP_CARD_W - 18 - tx, y = TOP_CARD_Y + 22;
    gfx_text(tx, y, 16, T_INK_RED, TEXT_LEFT, "The Mystic");
    char line[192*3];
    gfx_text_wrap(tx, y + 30, 13, T_INK, tw, mystic_line(line, sizeof(line)));
    char rate[48*3];
    if (s_for_energy)
        snprintf(rate, sizeof(rate), tr("1 Play Coin = %d energy"), PLAYCOIN_ENERGY);
    else
        snprintf(rate, sizeof(rate), tr("1 Play Coin = %d Aether"), PLAYCOIN_AETHER);
    coin(tx + 7, TOP_CARD_Y + TOP_CARD_H - 30, 7);
    gfx_text(tx + 20, TOP_CARD_Y + TOP_CARD_H - 37, 13, T_INK_DIM, TEXT_LEFT, "%s", rate);

    const char* help = s_confirm                 ? "A: exchange   B: cancel"
                       : s_energy_ok && most() > 0 ? "D-Pad: how many   Y: all   X: for what   A: exchange"
                       : s_energy_ok               ? "X: Aether or energy   B: close"
                       : most() > 0                ? "D-Pad: how many   Y: all   A: exchange   B: close"
                                                   : "B: close";
    ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER, "%s", help);
}

void shack_draw_bottom(void)
{
    ui_mat();
    ui_text_shadow(BOTTOM_W / 2, 9, 13, T_GLOW, TEXT_CENTER, "%s", "Mystic's Shack");
    ui_card(SK_CARD_X, SK_CARD_Y, SK_CARD_W, SK_CARD_H, UI_ON_FELT);

    if (!s_known) {
        coin(BOTTOM_W / 2, SK_CARD_Y + 40, 12);
        gfx_text_wrap(SK_ROW_X, SK_CARD_Y + 66, 13, T_INK, SK_ROW_R - SK_ROW_X,
                      "This system's Play Coins can't be read, so none can be exchanged.");
        ui_button(ID(C_CLOSE), SK_CLOSE_X, SK_BTN_Y, SK_BTN_W, SK_BTN_H, "Close", 13, 0);
        ui_button(ID(C_GO), SK_GO_X, SK_BTN_Y, SK_BTN_W, SK_BTN_H, "Exchange", 13, UI_DISABLED);
        fx_draw();
        return;
    }

    coin(SK_ROW_X + 7, SK_COINS_Y + 8, 7);
    gfx_text(SK_ROW_X + 20, SK_COINS_Y, 14, T_INK, TEXT_LEFT, "Play Coins");
    gfx_text(SK_ROW_R, SK_COINS_Y, 14, T_INK, TEXT_RIGHT, "%d / %d", s_coins, PLAYCOIN_MAX);
    if (s_for_energy) {
        ui_bolt(SK_ROW_X + 7, SK_PURSE_Y + 7, 1.0f);
        gfx_text(SK_ROW_X + 20, SK_PURSE_Y, 14, T_INK, TEXT_LEFT, "Energy");
        gfx_text(SK_ROW_R, SK_PURSE_Y, 14, T_INK, TEXT_RIGHT, "%d / %d", s_battle->energy, BATTLE_ENERGY_MAX);
    } else {
        gfx_text(SK_ROW_X + 20, SK_PURSE_Y, 14, T_INK, TEXT_LEFT, "Aether");
        ui_aether(SK_ROW_R - 30, SK_PURSE_Y, s_game->aether, 0, 0, 0);
    }
    gfx_rect(SK_ROW_X, SK_RULE_Y, SK_ROW_R - SK_ROW_X, 1, T_PARCH_EDGE);

    gfx_text(SK_ROW_X, SK_RULE_Y + 8, 12, T_INK_DIM, TEXT_LEFT, s_energy_ok ? "Give coins for" : "Coins to give");
    if (s_energy_ok) {
        ui_button(ID(C_AETHER), SK_AETHER_X, SK_FOR_Y, SK_FOR_W, SK_FOR_H, "Aether", 12, 0);
        ui_button(ID(C_ENERGY), SK_ENERGY_X, SK_FOR_Y, SK_FOR_W, SK_FOR_H, "Energy", 12, 0);
        ui_chosen(s_for_energy ? SK_ENERGY_X : SK_AETHER_X, SK_FOR_Y, SK_FOR_W, SK_FOR_H);
    }
    int m = most();
    int dis = m > 0 ? 0 : UI_DISABLED;
    ui_button(ID(C_MINUS), SK_MINUS_X, SK_STEP_Y, SK_STEP_W, SK_STEP_H, "-", 16,
              s_amount > 1 ? 0 : UI_DISABLED);
    ui_button(ID(C_PLUS), SK_PLUS_X, SK_STEP_Y, SK_STEP_W, SK_STEP_H, "+", 16, s_amount < m ? 0 : UI_DISABLED);
    ui_button(ID(C_ALL), SK_ALL_X, SK_STEP_Y, SK_ALL_W, SK_STEP_H, "All", 13, s_amount < m ? 0 : UI_DISABLED);
    float mid = (SK_MINUS_X + SK_STEP_W + SK_PLUS_X) / 2.0f;
    char amt[8];
    snprintf(amt, sizeof(amt), tr("%d"), s_amount);
    float aw = gfx_text_width(16, amt) + 18;
    coin(mid - aw / 2 + 6, SK_STEP_Y + SK_STEP_H / 2, 6);
    gfx_text(mid - aw / 2 + 18, SK_STEP_Y + 4, 16, m > 0 ? T_INK : T_INK_DIM, TEXT_LEFT, "%s", amt);

    if (m > 0 && s_for_energy) {
        gfx_text(SK_ROW_X, SK_GIVES_Y, 13, T_INK_DIM, TEXT_LEFT, "You receive");
        ui_bolt(SK_ROW_R - 40, SK_GIVES_Y + 6, 1.0f);
        gfx_text(SK_ROW_R, SK_GIVES_Y - 1, 14, T_INK, TEXT_RIGHT, "%d", gives(s_amount));
    } else if (m > 0) {
        gfx_text(SK_ROW_X, SK_GIVES_Y, 13, T_INK_DIM, TEXT_LEFT, "You receive");
        ui_aether(SK_ROW_R - 30, SK_GIVES_Y - 1, s_amount * PLAYCOIN_AETHER, 0, 0, 0);
    } else {
        gfx_text(BOTTOM_W / 2, SK_GIVES_Y, 12, T_INK_DIM, TEXT_CENTER, "%s",
                 s_coins == 0 ? "No coins to give yet." : s_for_energy ? "Your energy is full." : "Your Aether is full.");
    }

    ui_button(ID(C_CLOSE), SK_CLOSE_X, SK_BTN_Y, SK_BTN_W, SK_BTN_H, "Close", 13, 0);
    ui_button(ID(C_GO), SK_GO_X, SK_BTN_Y, SK_BTN_W, SK_BTN_H, "Exchange", 13, dis | (dis ? 0 : UI_FOCUS));
    fx_draw();

    if (s_confirm) {
        ui_scrim(BOTTOM_W, SCREEN_H);
        ui_dialog(SK_DLG_X, SK_DLG_Y, SK_DLG_W, SK_DLG_H);
        float cx = SK_DLG_X + SK_DLG_W / 2.0f;
        gfx_text(cx, SK_DLG_Y + 26, 13, T_INK_RED, TEXT_CENTER, "Give %d Play Coin%s", s_amount,
                 s_amount == 1 ? "" : "s");
        gfx_text(cx, SK_DLG_Y + 44, 13, T_INK, TEXT_CENTER, "for %d %s?", gives(s_amount),
                 tr(s_for_energy ? "energy" : "Aether"));
        gfx_text_wrap(SK_DLG_X + 18, SK_DLG_Y + 66, 11, T_INK_DIM, SK_DLG_W - 36,
                      "You get 10 coins daily. Trades are final.");
        ui_button(ID(C_NO), SK_NO_X, SK_YES_Y, SK_YES_W, SK_BTN_H, "Cancel", 13, 0);
        ui_button(ID(C_YES), SK_YES_X, SK_YES_Y, SK_YES_W, SK_BTN_H, "Exchange", 13, UI_FOCUS);
    }
}
