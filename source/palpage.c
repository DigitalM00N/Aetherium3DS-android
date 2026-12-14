#include "lang.h"
#include "palpage.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "codex.h"
#include "play.h"
#include "ui.h"
#include "ui_top.h"

// Header
#define SEARCH_X  4
#define SEARCH_W  178
#define HEAD_Y    4
#define HEAD_H    20
#define SORT_X    186
#define SORT_W    78
#define CLOSE_X   268
#define CLOSE_W   48
// Grid
#define COLS      7
#define CELL      40
#define GRID_X    16
#define GRID_Y    30
#define GRID_ROWS 4
#define GRID_H    (GRID_ROWS * CELL)  // ends at y 190
#define BAR_ZONE_X (GRID_X + COLS * CELL)  // right of the grid: touch here to scroll
#define DRAG_SLOP 5.0f
#define MSG_TIME  2.2f

static const GameState* s_game;
static Palette* s_pal;
static bool s_open;
static CodexSort s_sort = SORT_FOUND;
static char s_query[TEXT_BUF(PALETTE_QUERY_MAX)];
static ElementId s_list[ELEMENT_TOTAL];
static int s_count;
static int s_sel;  // index into s_list
static float s_scroll;
static char s_msg[64*3];
static float s_msg_t;

// Touch
static bool s_touching, s_scrolling, s_bar;
static float s_touch_x0, s_touch_y0, s_scroll0;
static int s_touch_cell;
static touchPosition s_touch;

// Dragging an element towards the toolbar (touch), or choosing a slot (buttons)
static bool s_resume;  // hidden while an element picked up here is dragged on the workspace
static int s_slot_pick = -1;  // >= 0 while choosing a slot with the buttons

void palpage_init(const GameState* g, Palette* p)
{
    s_game = g;
    s_pal = p;
}

static int total_rows(void)
{
    return (s_count + COLS - 1) / COLS;
}

static float max_scroll(void)
{
    float m = total_rows() * CELL - GRID_H;
    return m > 0 ? m : 0;
}

static void clamp_scroll(void)
{
    if (s_scroll > max_scroll()) s_scroll = max_scroll();
    if (s_scroll < 0) s_scroll = 0;
}

static void scroll_to_selection(void)
{
    float top = (s_sel / COLS) * CELL;
    if (top < s_scroll)
        s_scroll = top;
    if (top + CELL > s_scroll + GRID_H)
        s_scroll = top + CELL - GRID_H;
    clamp_scroll();
}

static ElementId selected(void)
{
    return s_count > 0 ? s_list[s_sel] : ELEMENT_NONE;
}

static void rebuild(ElementId keep)
{
    ElementId all[ELEMENT_TOTAL];
    int n = codex_build(s_game, s_sort, all);
    s_count = palette_filter(all, n, s_game, s_query, s_list);
    s_sel = 0;
    for (int i = 0; i < s_count; i++)
        if (s_list[i] == keep)
            s_sel = i;
    clamp_scroll();
    scroll_to_selection();
}

void palpage_open(void)
{
    s_open = true;
    s_resume = false;
    s_touching = s_scrolling = s_bar = false;
    s_slot_pick = -1;
    s_msg_t = 0;
    s_scroll = 0;
    rebuild(ELEMENT_NONE);
    audio_play(SFX_CLICK);
}

bool palpage_is_open(void)
{
    return s_open;
}

void palpage_close(void)
{
    s_open = false;
    s_resume = false;
    s_touching = false;
    s_slot_pick = -1;
}

bool palpage_wants_resume(void)
{
    return s_resume;
}

// Back after a pick-up: same sort, search, selection and scroll; new discoveries join the list.
void palpage_resume(void)
{
    s_open = true;
    s_resume = false;
    s_touching = s_scrolling = s_bar = false;
    float scroll = s_scroll;
    rebuild(selected());
    s_scroll = scroll;
    clamp_scroll();
    scroll_to_selection();
}

void palpage_message(const char* msg)
{
    snprintf(s_msg, sizeof(s_msg), tr("%s"), msg);
    s_msg_t = MSG_TIME;
}

static bool in_rect(float px, float py, float x, float y, float w, float h)
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

static int cell_at(float px, float py)
{
    if (!in_rect(px, py, GRID_X, GRID_Y, COLS * CELL, GRID_H))
        return -1;
    int i = (int)((py - GRID_Y + s_scroll) / CELL) * COLS + (int)((px - GRID_X) / CELL);
    return i < s_count ? i : -1;
}

static PalPageAction close_page(void)
{
    ui_press(UI_ID_PAL_CLOSE);
    s_open = false;
    audio_play(SFX_CLICK);
    return PALPAGE_CLOSE;
}

// Picking an element up hides the page; play.c carries the drag on the workspace,
// and main.c brings the page back when it is released.
static PalPageAction pick_up(int cell, ElementId* added)
{
    *added = s_list[cell];
    s_touching = false;
    s_open = false;
    s_resume = true;
    return PALPAGE_PICKUP;
}

static void select_cell(int i)
{
    if (i != s_sel)
        audio_play(SFX_CLICK);
    s_sel = i;
    ui_top_on_touch(s_list[i]);  // the workspace's top screen shows it after the page closes
}

// Touching the strip right of the grid scrolls straight to that point.
static void bar_scroll_to(float py)
{
    float t = (py - GRID_Y - 10) / (GRID_H - 20);
    s_scroll = (t < 0 ? 0 : t > 1 ? 1 : t) * max_scroll();
}

static PalPageAction assign(int slot, ElementId e)
{
    palette_assign(s_pal, slot, e);
    audio_play(SFX_DROP);
    char msg[64*3];
    snprintf(msg, sizeof(msg), tr("%s is in slot %d."), element_name(e), slot + 1);
    palpage_message(msg);
    return PALPAGE_CHANGED;
}

static void cycle_sort(void)
{
    ui_press(UI_ID_PAL_SORT);
    s_sort = (CodexSort)((s_sort + 1) % SORT_COUNT);
    rebuild(selected());
    audio_play(SFX_CLICK);
}

static void open_search(void)
{
    SwkbdState kb;
    char buf[TEXT_BUF(PALETTE_QUERY_MAX)];
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 3, PALETTE_QUERY_MAX);
    swkbdSetHintText(&kb, "Search elements");
    swkbdSetInitialText(&kb, s_query);
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, "Cancel", false);
    swkbdSetButton(&kb, SWKBD_BUTTON_MIDDLE, "Clear", true);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "Search", true);
    SwkbdButton b = swkbdInputText(&kb, buf, sizeof(buf));
    if (b == SWKBD_BUTTON_RIGHT)
        snprintf(s_query, sizeof(s_query), tr("%s"), buf);
    else if (b == SWKBD_BUTTON_MIDDLE)
        s_query[0] = '\0';
    else
        return;
    s_scroll = 0;
    rebuild(selected());
}

static void move_sel(int delta)
{
    if (s_count == 0)
        return;
    int n = s_sel + delta;
    if (n < 0) n = 0;
    if (n >= s_count) n = s_count - 1;
    if (n != s_sel)
        audio_play(SFX_CLICK);
    s_sel = n;
    scroll_to_selection();
}

// Buttons: choosing a toolbar slot for the selected element.
static PalPageAction slot_pick_input(u32 down)
{
    if (down & (KEY_DLEFT | KEY_CPAD_LEFT) && s_slot_pick > 0) {
        s_slot_pick--;
        audio_play(SFX_CLICK);
    }
    if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT) && s_slot_pick < PALETTE_SLOTS - 1) {
        s_slot_pick++;
        audio_play(SFX_CLICK);
    }
    if (down & KEY_A) {
        int slot = s_slot_pick;
        s_slot_pick = -1;
        return assign(slot, selected());
    }
    if (down & (KEY_B | KEY_X)) {
        s_slot_pick = -1;
        audio_play(SFX_CLICK);
    }
    return PALPAGE_NONE;
}

static PalPageAction touch_input(u32 down, u32 held, u32 up, ElementId* added)
{
    if (down & KEY_TOUCH) {
        hidTouchRead(&s_touch);
        float px = s_touch.px, py = s_touch.py;
        if (py < GRID_Y - 2) {  // header
            if (in_rect(px, py, SEARCH_X + SEARCH_W - 20, HEAD_Y, 20, HEAD_H) && s_query[0]) {
                s_query[0] = '\0';  // the x in the search box
                rebuild(selected());
                audio_play(SFX_CLICK);
            } else if (in_rect(px, py, SEARCH_X, HEAD_Y, SEARCH_W, HEAD_H)) {
                audio_play(SFX_CLICK);
                open_search();
            } else if (in_rect(px, py, SORT_X, HEAD_Y, SORT_W, HEAD_H)) {
                cycle_sort();
            } else if (in_rect(px, py, CLOSE_X, HEAD_Y, CLOSE_W, HEAD_H)) {
                return close_page();
            }
            return PALPAGE_NONE;
        }
        if (py >= TRAY_Y) {  // toolbar: the Palette button closes the page
            if (toolbar_slot_at(px, py) == BAR_PALETTE)
                return close_page();
            return PALPAGE_NONE;
        }
        s_touching = true;
        s_scrolling = false;
        s_touch_x0 = px;
        s_touch_y0 = py;
        s_scroll0 = s_scroll;
        s_bar = px >= BAR_ZONE_X && max_scroll() > 0;
        s_touch_cell = s_bar ? -1 : cell_at(px, py);
        if (s_bar)
            bar_scroll_to(py);
        else if (s_touch_cell >= 0)
            select_cell(s_touch_cell);  // a tap selects; moving it picks it up
        return PALPAGE_NONE;
    }
    if ((held & KEY_TOUCH) && s_touching) {
        hidTouchRead(&s_touch);
        float dx = s_touch.px - s_touch_x0, dy = s_touch.py - s_touch_y0;
        if (s_bar) {
            bar_scroll_to(s_touch.py);
        } else if (fabsf(dy) + fabsf(dx) > DRAG_SLOP || s_scrolling) {
            if (s_touch_cell >= 0) {  // picked up straight away, no hold
                return pick_up(s_touch_cell, added);
            } else {  // the gaps between and beside the cells scroll the list
                s_scrolling = true;
                s_scroll = s_scroll0 - dy;
                clamp_scroll();
            }
        }
        return PALPAGE_NONE;
    }
    if ((up & KEY_TOUCH) && s_touching)
        s_touching = false;
    return PALPAGE_NONE;
}

PalPageAction palpage_input(u32 down, u32 held, u32 up, ElementId* added)
{
    if (!s_open)
        return PALPAGE_NONE;
    if (s_slot_pick >= 0)
        return slot_pick_input(down);
    if (!s_touching) {
        if (down & (KEY_B | KEY_R | KEY_START))
            return close_page();
        if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT)) move_sel(+1);
        if (down & (KEY_DLEFT | KEY_CPAD_LEFT))   move_sel(-1);
        if (down & (KEY_DDOWN | KEY_CPAD_DOWN))   move_sel(+COLS);
        if (down & (KEY_DUP | KEY_CPAD_UP))       move_sel(-COLS);
        if (down & KEY_Y)
            cycle_sort();
        if (down & KEY_SELECT) {
            ui_press(UI_ID_PAL_SEARCH);
            open_search();
        }
        if ((down & KEY_A) && s_count > 0) {
            *added = selected();
            return PALPAGE_ADD;  // main.c puts it on the workspace; the page stays open
        }
        if ((down & KEY_X) && s_count > 0) {
            int cur = palette_slot_of(s_pal, selected());
            s_slot_pick = cur >= 0 ? cur : 0;
            audio_play(SFX_PICK);
            return PALPAGE_NONE;
        }
    }
    return touch_input(down, held, up, added);
}

void palpage_update(float dt)
{
    if (s_msg_t > 0)
        s_msg_t -= dt;
}

// --- Top screen --------------------------------------------------------------------
#define PAL_CARD_H 128

void palpage_draw_top(void)
{
    ui_desk();
    char note[96];
    snprintf(note, sizeof(note), tr("%d / %d discovered"), s_game->count, ELEMENT_COUNT);
    ui_header("PALETTE", note, (float)s_game->count / ELEMENT_COUNT);
    ui_aether(LAYOUT_AETHER_X, LAYOUT_RIBBON_Y + 2, s_game->aether, 0, 0, 0);

    ui_card(TOP_CARD_X, TOP_CARD_Y, TOP_CARD_W, PAL_CARD_H, 0);
    ElementId e = selected();
    if (e != ELEMENT_NONE) {
        const ElementInfo* info = element_info(e);
        ui_icon_disc(72, 98);
        gfx_icon_centered(e, 72, 98, 2.0f);
        gfx_text(124, 48, 24, T_INK, TEXT_LEFT, "%s", info->name);
        ui_chip(124, 80, info->category);
        int slot = palette_slot_of(s_pal, e);
        if (slot >= 0)
            gfx_text(370, 80, 12, T_INK_RED, TEXT_RIGHT, "In toolbar slot %d", slot + 1);
        int cost = game_element_cost(s_game, e);
        if (cost > 0)
            gfx_text(370, 144, 12, s_game->aether >= cost ? T_AETHER_INK : T_INK_RED, TEXT_RIGHT,
                     "Costs %d Aether", cost);
        else
            gfx_text(370, 144, 12, T_AETHER_INK, TEXT_RIGHT, "Free");
        gfx_text_wrap(124, 100, 13, T_INK, 244, info->description);
        const char* by = game_woven_by(s_game, e);
        if (by)
            gfx_text(124, 144, 12, T_AETHER_INK, TEXT_LEFT, "Woven by %s", by);
    } else {
        gfx_text(200, 94, 14, T_INK_DIM, TEXT_CENTER, "No elements match \"%s\".", s_query);
    }

    float my = TOP_CARD_Y + PAL_CARD_H + 10;
    if (s_slot_pick >= 0)
        ui_text_shadow(200, my, 14, T_GLOW, TEXT_CENTER, "Choose a toolbar slot: Left / Right, then A");
    else if (s_msg_t > 0)
        ui_text_shadow(200, my, 14, T_GLOW_A((u8)(s_msg_t < 0.4f ? 255 * s_msg_t / 0.4f : 255)), TEXT_CENTER,
                       "%s", s_msg);
    else
        ui_text_shadow(200, my, 13, T_CREAM, TEXT_CENTER, "Drag an element onto the workspace, toolbar or Clear.");

    ui_text_shadow(200, TOP_FOOTER_Y - 14, 11, T_CREAM_DIM, TEXT_CENTER,
                   "D-pad: browse   A: add to workspace   X: put in toolbar   Y: sort");
    ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER, "SELECT: search   B: close");
}

// --- Bottom screen -----------------------------------------------------------------
void palpage_draw_bottom(void)
{
    ui_mat();

    for (int i = 0; i < s_count; i++) {
        float x = GRID_X + (i % COLS) * CELL;
        float y = GRID_Y + (i / COLS) * CELL - s_scroll;
        if (y + CELL <= GRID_Y || y >= GRID_Y + GRID_H)
            continue;
        ElementId e = s_list[i];
        int flags = 0;
        if (i == s_sel)
            flags |= UI_FOCUS;
        if (palette_slot_of(s_pal, e) >= 0)
            flags |= UI_MARKER;  // the element is on the toolbar
        ui_well(UI_ID_NONE, x + 2, y + 2, CELL - 4, CELL - 4, flags);
        gfx_icon(e, x + 4, y + 4, 1.0f);
        play_draw_price(e, x + CELL - 1, y + CELL - 10);
    }
    if (s_count == 0)
        ui_text_shadow(160, 100, 13, T_CREAM_DIM, TEXT_CENTER, "No elements match \"%s\".", s_query);

    // Cover the rows scrolled past the edges with the mat again, then the controls
    ui_mat_part(0, 0, BOTTOM_W, GRID_Y);
    ui_mat_part(0, GRID_Y + GRID_H, BOTTOM_W, TRAY_Y - GRID_Y - GRID_H);

    ui_field(UI_ID_PAL_SEARCH, SEARCH_X, HEAD_Y, SEARCH_W, HEAD_H, s_query[0] ? s_query : "Search...", !s_query[0]);
    if (s_query[0])
        gfx_text(SEARCH_X + SEARCH_W - 11, HEAD_Y + 3, 13, T_INK_RED, TEXT_CENTER, "x");
    char sort_label[24*3];
    snprintf(sort_label, sizeof(sort_label), tr("Sort: %s"), tr(codex_sort_name(s_sort)));
    ui_button(UI_ID_PAL_SORT, SORT_X, HEAD_Y, SORT_W, HEAD_H, sort_label, 12, 0);
    ui_button(UI_ID_PAL_CLOSE, CLOSE_X, HEAD_Y, CLOSE_W, HEAD_H, "Close", 12, 0);

    if (max_scroll() > 0)
        ui_scrollbar(BOTTOM_W - 15, GRID_Y, GRID_H, s_scroll / max_scroll(), GRID_ROWS / (float)total_rows());

    toolbar_draw(s_pal, s_slot_pick, true);
}
