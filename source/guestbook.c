#include "lang.h"
// Guestbook: see guestbook.h.
#include "guestbook.h"

#include <stdio.h>

#include "audio.h"
#include "elements.h"
#include "gfx.h"
#include "layout.h"
#include "theme.h"
#include "ui.h"
#include "ui_top.h"
#include "visitor_ui.h"
#include "visitors.h"

// Bottom screen: a 7 x 3 grid of wells, a Close button under it.
#define GB_COLS   7
#define GB_ROWS   3
#define GB_CELL_W 42
#define GB_CELL_H 50
#define GB_GAP    2
#define GB_X      ((BOTTOM_W - GB_COLS * (GB_CELL_W + GB_GAP) + GB_GAP) / 2)
#define GB_Y      30
#define GB_CLOSE_W 120
#define GB_CLOSE_H 24
#define GB_CLOSE_X ((BOTTOM_W - GB_CLOSE_W) / 2)
#define GB_CLOSE_Y (GB_Y + GB_ROWS * (GB_CELL_H + GB_GAP) + 8)
#define GB_FIG_SCALE 2      // grid figures: the workspace size
#define GB_BIG_SCALE 5      // the chosen visitor on the top screen

enum { C_CLOSE, C_CELL0 };  // ids: UI_ID_GUEST0 + control
#define ID(c) (UI_ID_GUEST0 + (c))

static bool s_open;
static int s_sel;
static const VisitState* s_visit;
static const GameState* s_game;

void guestbook_open(const VisitState* v, const GameState* g)
{
    s_visit = v;
    s_game = g;
    s_open = true;
    if (s_sel < 0 || s_sel >= VISITOR_COUNT)
        s_sel = 0;
}

bool guestbook_is_open(void)
{
    return s_open;
}

static void cell_pos(int i, float* x, float* y)
{
    *x = GB_X + (i % GB_COLS) * (GB_CELL_W + GB_GAP);
    *y = GB_Y + (i / GB_COLS) * (GB_CELL_H + GB_GAP);
}

static void close_book(void)
{
    audio_play(SFX_CLICK);
    s_open = false;
}

static void choose(int i)
{
    if (i == s_sel || i < 0 || i >= VISITOR_COUNT)
        return;
    s_sel = i;
    audio_play(SFX_CLICK);
}

void guestbook_input(u32 down, u32 held, u32 up)
{
    (void)held;
    (void)up;
    if (!s_open)
        return;
    if (down & (KEY_B | KEY_START)) {
        ui_press(ID(C_CLOSE));
        close_book();
        return;
    }
    int col = s_sel % GB_COLS, row = s_sel / GB_COLS;
    if (down & (KEY_DLEFT | KEY_CPAD_LEFT))
        choose(col > 0 ? s_sel - 1 : s_sel);
    if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT))
        choose(col < GB_COLS - 1 ? s_sel + 1 : s_sel);
    if (down & (KEY_DUP | KEY_CPAD_UP))
        choose(row > 0 ? s_sel - GB_COLS : s_sel);
    if ((down & (KEY_DDOWN | KEY_CPAD_DOWN)) && s_sel + GB_COLS < VISITOR_COUNT)
        choose(s_sel + GB_COLS);
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (t.px >= GB_CLOSE_X && t.px < GB_CLOSE_X + GB_CLOSE_W && t.py >= GB_CLOSE_Y &&
            t.py < GB_CLOSE_Y + GB_CLOSE_H) {
            close_book();
            return;
        }
        for (int i = 0; i < VISITOR_COUNT; i++) {
            float x, y;
            cell_pos(i, &x, &y);
            if (t.px >= x && t.px < x + GB_CELL_W && t.py >= y && t.py < y + GB_CELL_H)
                choose(i);
        }
    }
}

static int met_count(void)
{
    int n = 0;
    for (int i = 0; i < VISITOR_COUNT; i++)
        n += s_visit->helped[i] > 0;
    return n;
}

// The visitor's storyline (or -1).
static int chain_of(int visitor)
{
    for (int c = 0; c < CHAIN_COUNT; c++)
        if (g_chains[c].visitor == visitor)
            return c;
    return -1;
}

void guestbook_draw_top(void)
{
    ui_desk();
    char note[96];
    snprintf(note, sizeof(note), tr("%d of %d helped"), met_count(), VISITOR_COUNT);
    ui_header("GUESTBOOK", note, (float)met_count() / VISITOR_COUNT);
    ui_card(TOP_CARD_X, TOP_CARD_Y, TOP_CARD_W, TOP_CARD_H, 0);

    int i = s_sel;
    const VisitorInfo* vi = &g_visitors[i];
    bool known = visit_unlocked(s_game, i);

    // The visitor, large, on a parchment disc at the left of the card
    float fx = TOP_CARD_X + 70, floor = TOP_CARD_Y + TOP_CARD_H - 40;
    gfx_rrect(fx - 50, TOP_CARD_Y + 22, 100, TOP_CARD_H - 44, 10, ui_mix(T_PARCH, T_PARCH_RIM, 0.4f));
    visitor_ui_draw_figure(i, fx - 5 * GB_BIG_SCALE, floor, GB_BIG_SCALE, !known);

    float tx = TOP_CARD_X + 140, tw = TOP_CARD_X + TOP_CARD_W - 18 - tx, y = TOP_CARD_Y + 22;
    if (!known) {
        gfx_text(tx, y, 16, T_INK_DIM, TEXT_LEFT, "???");
        gfx_text_wrap(tx, y + 30, 13, T_INK, tw, "Not met yet.");
        char line[96*3];
        snprintf(line, sizeof(line), tr("Discover the %s and they may come to visit."), element_name(vi->job));
        gfx_text_wrap(tx, y + 50, 13, T_INK_DIM, tw, line);
    } else {
        gfx_text(tx, y, 16, T_INK_RED, TEXT_LEFT, "%s", vi->name);
        y += 30;
        int n = s_visit->helped[i];
        if (n == 0)
            gfx_text(tx, y, 13, T_INK, TEXT_LEFT, "Not helped yet.");
        else
            gfx_text(tx, y, 13, T_INK, TEXT_LEFT, "Helped %d time%s.", n, n == 1 ? "" : "s");
        y += 20;
        int c = chain_of(i);
        if (c >= 0) {
            int done = s_visit->chain_done[c], steps = g_chains[c].steps;
            if (done >= steps)
                gfx_text(tx, y, 13, T_INK, TEXT_LEFT, "Their story is complete!");
            else
                gfx_text(tx, y, 13, T_INK, TEXT_LEFT, "Their story: %d of %d", done, steps);
            ui_progress(tx, y + 18, tw, (float)done / steps);
            y += 34;
        }
        if (s_game->count < VISIT_MIN_DISCOVERIES)
            gfx_text_wrap(tx, y, 12, T_INK_DIM, tw, "Visitors start coming once you have made a few more discoveries.");
    }
    ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER, "%s", "D-Pad: choose   B: close");
}

void guestbook_draw_bottom(void)
{
    ui_mat();
    ui_text_shadow(BOTTOM_W / 2, 9, 13, T_GLOW, TEXT_CENTER, "%s", "Guestbook");
    for (int i = 0; i < VISITOR_COUNT; i++) {
        float x, y;
        cell_pos(i, &x, &y);
        bool known = visit_unlocked(s_game, i);
        ui_well(ID(C_CELL0 + i), x, y, GB_CELL_W, GB_CELL_H, UI_ON_FELT | (i == s_sel ? UI_FOCUS : 0));
        float off = ui_well_offset(ID(C_CELL0 + i));
        float fx = x + (GB_CELL_W - VISITOR_W) / 2;
        visitor_ui_draw_figure(i, fx, y + GB_CELL_H - 6 + off, GB_FIG_SCALE, !known);
    }
    ui_button(ID(C_CLOSE), GB_CLOSE_X, GB_CLOSE_Y, GB_CLOSE_W, GB_CLOSE_H, "Close", 13, 0);
}
