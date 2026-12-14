#include "lang.h"
#include "play.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "audio.h"
#include "battle.h"
#include "fx.h"
#include "palpage.h"
#include "ui.h"
#include "ui_top.h"
#include "visitor_ui.h"
#include "workspace.h"

#define TAP_SLOP       5.0f   // pointer movement (px) that still counts as a tap
#define SHAKE_TIME     0.35f
#define NUDGE          38.0f  // px a rejected item bounces away from its target
#define FLASH_TIME     1.6f

typedef struct {
    bool active;
    bool from_ws;      // picked up from the workspace (else from the tray)
    bool from_page;    // picked up on the Palette page
    bool moved;
    ElementId el;
    float x, y;        // item top-left
    float off_x, off_y;
    float orig_x, orig_y;
    float start_x, start_y;
} Drag;

static GameState* s_game;
static Workspace s_ws;
static Drag s_drag;
static Palette* s_palette;
static ElementId s_flash_el = ELEMENT_NONE;
static float s_flash_t;
static float s_time;
static touchPosition s_last_touch;

static bool s_dirty;
static bool s_palette_dirty;
static const HintState* s_hints;
static PlayAction s_action;
static WeaveRequest s_weave;      // the last pair that made nothing
static bool s_weave_pending;
static ElementId s_hidden = ELEMENT_NONE;  // a just-woven element, hidden until its reveal
static bool s_holding_visitor;    // the stylus is on the visitor
static int s_combos;              // combinations made (visitors come sooner)
static int s_fizzles;             // failed combinations (the tutorial counts them)
static bool s_spell_mode;         // on the Battlefield: a pair is a spell
static int s_energy;
static bool s_can_cast;
static char s_cant_cast[64];
static SpellRequest s_spell;
static bool s_spell_pending;

void play_init(GameState* g, const Workspace* ws, const HintState* hints, Palette* palette)
{
    s_game = g;
    s_palette = palette;
    s_hints = hints;
    if (ws)
        s_ws = *ws;
    else
        ws_clear(&s_ws);
    s_drag.active = false;
    s_flash_t = 0;
    s_dirty = false;
    fx_clear();
    s_weave_pending = false;
    s_hidden = ELEMENT_NONE;
}

void play_set_spell_mode(bool on)
{
    if (s_holding_visitor || s_drag.active)
        play_cancel();
    s_spell_mode = on;
    s_spell_pending = false;
    s_weave_pending = false;
}

bool play_spell_mode(void)
{
    return s_spell_mode;
}

void play_spell_status(int energy, bool can_cast, const char* why)
{
    s_energy = energy;
    s_can_cast = can_cast;
    snprintf(s_cant_cast, sizeof(s_cant_cast), tr("%s"), why ? why : "");
}

bool play_take_spell(SpellRequest* out)
{
    if (!s_spell_pending)
        return false;
    s_spell_pending = false;
    *out = s_spell;
    return true;
}

bool play_gift_element(ElementId e)
{
    float x, y;
    if (!ws_find_free_spot(&s_ws, &x, &y))
        return false;
    int i = ws_add(&s_ws, e, x, y);
    if (i < 0)
        return false;
    s_ws.items[i].pop = 1.0f;
    fx_burst(x + ICON_SIZE / 2, y + ICON_SIZE / 2, g_categories[game_element_category(s_game, e)].color, 16, 110);
    s_dirty = true;
    return true;
}

bool play_take_weave_request(WeaveRequest* out)
{
    if (!s_weave_pending)
        return false;
    s_weave_pending = false;
    *out = s_weave;
    return true;
}

// The item holding `el` nearest (x, y), or -1.
static int find_item(ElementId el, float x, float y)
{
    int best = -1;
    float best_d = 0;
    for (int i = 0; i < s_ws.count; i++) {
        if (s_ws.items[i].el != el)
            continue;
        float d = fabsf(s_ws.items[i].x - x) + fabsf(s_ws.items[i].y - y);
        if (best < 0 || d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return best;
}

void play_apply_weave(const WeaveRequest* r, ElementId result)
{
    int i = find_item(r->a, r->ax, r->ay);
    if (i >= 0)
        ws_remove(&s_ws, i);
    i = find_item(r->b, r->bx, r->by);
    if (i >= 0)
        ws_remove(&s_ws, i);
    i = ws_add(&s_ws, result, r->bx, r->by);
    s_hidden = i >= 0 ? result : ELEMENT_NONE;
    s_dirty = true;
}

void play_reveal_weave(void)
{
    if (s_hidden == ELEMENT_NONE)
        return;
    int i = find_item(s_hidden, -1000, -1000);
    if (i >= 0) {
        s_ws.items[i].pop = 1.0f;
        u32 color = g_categories[element_info(s_hidden)->category].color;
        fx_burst(s_ws.items[i].x + ICON_SIZE / 2, s_ws.items[i].y + ICON_SIZE / 2, color, 28, 150);
    }
    palette_on_discover(s_palette, s_hidden);
    s_flash_el = s_hidden;
    s_flash_t = FLASH_TIME;
    s_hidden = ELEMENT_NONE;
}

bool play_take_palette_dirty(void)
{
    bool d = s_palette_dirty;
    s_palette_dirty = false;
    return d;
}

int play_take_fizzles(void)
{
    int n = s_fizzles;
    s_fizzles = 0;
    return n;
}

bool play_busy(void)
{
    return s_drag.active || s_holding_visitor;
}

int play_ws_count(void)
{
    return s_ws.count;
}

int play_take_combos(void)
{
    int n = s_combos;
    s_combos = 0;
    return n;
}

bool play_take_dirty(void)
{
    bool d = s_dirty;
    s_dirty = false;
    return d;
}

void play_snapshot_workspace(Workspace* out)
{
    *out = s_ws;
    if (s_drag.active && s_drag.from_ws)
        ws_add(out, s_drag.el, s_drag.orig_x, s_drag.orig_y);
}

// --- Tray ----------------------------------------------------------------------
static float slot_x(int i)
{
    return BAR_X0 + i * BAR_STEP;
}

int toolbar_slot_at(float px, float py)
{
    if (py < TRAY_Y)
        return -1;
    for (int i = 0; i < BAR_SLOTS; i++)  // generous: the gaps between slots count too
        if (px >= slot_x(i) - (BAR_STEP - BAR_SLOT) / 2 && px < slot_x(i) + BAR_SLOT + (BAR_STEP - BAR_SLOT) / 2)
            return i;
    return -1;
}

// Element in the toolbar slot under (px, py), or ELEMENT_NONE.
static ElementId bar_element_at(float px, float py)
{
    int i = toolbar_slot_at(px, py);
    return i >= 0 && i < PALETTE_SLOTS ? s_palette->slot[i] : ELEMENT_NONE;
}

// --- Touch -------------------------------------------------
static bool in_rect(float px, float py, float x, float y, float w, float h)
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

static void drag_cancel(void);

static void drag_begin(ElementId el, float px, float py, float item_x, float item_y, bool from_ws)
{
    s_drag = (Drag){ .active = true, .from_ws = from_ws, .el = el,
                     .x = item_x, .y = item_y, .off_x = px - item_x, .off_y = py - item_y,
                     .orig_x = item_x, .orig_y = item_y, .start_x = px, .start_y = py };
    ui_top_on_touch(el);
    audio_play(SFX_PICK);
}

void play_begin_drag(ElementId e, float px, float py)
{
    if (s_drag.active)
        drag_cancel();
    drag_begin(e, px, py, px - ICON_SIZE / 2, py - ICON_SIZE / 2, false);
    s_drag.from_page = true;
    s_drag.moved = true;
}

bool play_page_drag_active(void)
{
    return s_drag.active && s_drag.from_page;
}

// The Clear button, a little larger as a drop target.
static bool over_clear(float px, float py)
{
    return in_rect(px, py, CLEAR_X - 4, 0, CLEAR_W + 8, BTN_ROW_Y + BTN_ROW_H + 6);
}

// Toolbar slot (0..4) a Palette-page element would go to if released at (px, py), or -1.
static int page_drop_slot(float px, float py)
{
    int slot = toolbar_slot_at(px, py);
    return slot >= 0 && slot < PALETTE_SLOTS ? slot : -1;
}

static void pointer_down(float px, float py)
{
    if (py >= TRAY_Y) {
        if (toolbar_slot_at(px, py) == BAR_PALETTE) {
            ui_press(UI_ID_SLOT0 + BAR_PALETTE);
            s_action = PLAY_OPEN_PALETTE;
            return;
        }
        ElementId e = bar_element_at(px, py);
        if (e != ELEMENT_NONE)
            drag_begin(e, px, py, px - ICON_SIZE / 2, py - ICON_SIZE / 2, false);
        return;
    }
    if (in_rect(px, py, MAP_BTN_X, BTN_ROW_Y, MAP_BTN_W, BTN_ROW_H)) {
        ui_press(UI_ID_MAP);
        s_action = PLAY_OPEN_MAP;
        return;
    }
    if (!s_spell_mode && in_rect(px, py, HINT_X, BTN_ROW_Y, HINT_W, BTN_ROW_H)) {
        ui_press(UI_ID_HINT);
        s_action = PLAY_USE_HINT;
        return;
    }
    if (s_ws.count > 0 && in_rect(px, py, CLEAR_X, BTN_ROW_Y, CLEAR_W, BTN_ROW_H)) {
        ui_press(UI_ID_CLEAR);
        for (int i = 0; i < s_ws.count; i++)
            fx_burst(s_ws.items[i].x + 16, s_ws.items[i].y + 16, T_RGB_DUST, 4, 60);
        ws_clear(&s_ws);
        audio_play(SFX_REMOVE);
        s_dirty = true;
        return;
    }
    if (!s_spell_mode && visitor_ui_hit(px, py)) {  // the visitor stands in front of the items
        visitor_ui_grab(px, py);
        s_holding_visitor = true;
        return;
    }
    int i = ws_item_at(&s_ws, px, py);
    if (i >= 0) {
        WsItem it = s_ws.items[i];
        ws_remove(&s_ws, i);
        drag_begin(it.el, px, py, it.x, it.y, true);
    }
}

static void pointer_move(float px, float py)
{
    if (s_holding_visitor)
        visitor_ui_move(px, py);
    if (!s_drag.active)
        return;
    s_drag.x = px - s_drag.off_x;
    s_drag.y = py - s_drag.off_y;
    float dx = px - s_drag.start_x, dy = py - s_drag.start_y;
    if (dx * dx + dy * dy > TAP_SLOP * TAP_SLOP)
        s_drag.moved = true;
}

static void drag_cancel(void)
{
    if (s_drag.active && s_drag.from_ws)
        ws_add(&s_ws, s_drag.el, s_drag.orig_x, s_drag.orig_y);
    s_drag.active = false;
}

void play_cancel(void)
{
    drag_cancel();
    if (s_holding_visitor) {
        visitor_ui_release(false);
        s_holding_visitor = false;
    }
}

// The palette is a catalog: an element taken from it (toolbar or Palette page) is paid for
// when it lands on the workspace. Bar slots, Clear and the page itself are free.
// True if the player can pay for `e`; if not, says so.
static bool can_take(ElementId e)
{
    if (game_can_afford(s_game, e))
        return true;
    char msg[64*3];
    snprintf(msg, sizeof(msg), tr("Not enough Aether: %s costs %d."), element_name(e), game_element_cost(s_game, e));
    ui_top_toast("%s", msg);
    palpage_message(msg);
    audio_play(SFX_FIZZLE);
    return false;
}

static bool place_new(ElementId el, float x, float y)
{
    int i = ws_add(&s_ws, el, x, y);
    if (i < 0) {
        ui_top_toast("The workspace is full. Drag something to Clear to remove it.");
        palpage_message("The workspace is full.");
        audio_play(SFX_FIZZLE);
        return false;
    }
    s_ws.items[i].pop = 1.0f;
    audio_play(SFX_DROP);
    return true;
}

bool play_place_element(ElementId e)
{
    if (!can_take(e))
        return false;
    float x, y;
    if (!ws_find_free_spot(&s_ws, &x, &y)) {
        x = WS_MAX_X / 2;
        y = WS_MAX_Y / 2;
    }
    s_dirty = true;
    if (!place_new(e, x, y))
        return false;
    game_buy(s_game, e);
    return true;
}

static void resolve_drop(void)
{
    Drag d = s_drag;
    s_drag.active = false;
    s_dirty = true;
    float cx = d.x + ICON_SIZE / 2, cy = d.y + ICON_SIZE / 2;
    float px = d.x + d.off_x, py = d.y + d.off_y;  // the pointer
    const char* name = element_name(d.el);
    char msg[64*3];

    if (!d.moved) {
        if (d.from_ws) {  // a tap on an item: put it back (on top)
            ws_add(&s_ws, d.el, d.orig_x, d.orig_y);
            audio_play(SFX_DROP);
            return;
        }
        play_place_element(d.el);  // a tap on the tray: spawn the element on the workspace
        return;
    }

    if (over_clear(px, py)) {  // dropped on Clear: just this element goes
        if (d.from_ws) {
            fx_burst(CLEAR_X + CLEAR_W / 2, BTN_ROW_Y + BTN_ROW_H / 2, T_RGB_DUST, 8, 70);
            audio_play(SFX_REMOVE);
        }
        return;
    }

    if (!s_spell_mode && visitor_ui_takes(px, py)) {  // given to the visitor: they keep a right answer
        // From the palette it's paid for only if they take it.
        if (!d.from_ws && visitor_ui_would_take(d.el)) {
            if (!can_take(d.el))
                return;
            game_buy(s_game, d.el);
        }
        VisitAnswer a = visitor_ui_give(d.el);
        if (a == VISIT_WRONG && d.from_ws)
            ws_add(&s_ws, d.el, d.orig_x, d.orig_y);
        // From the Palette page: a right answer stays on the workspace so their thanks are seen;
        // a wrong one goes back to the page to pick again.
        if (d.from_page && a == VISIT_WRONG)
            palpage_message("Not quite what they wanted.");
        else if (d.from_page)
            palpage_close();
        return;
    }

    int slot = d.from_page ? page_drop_slot(px, py) : -1;
    if (slot >= 0) {  // from the Palette page onto a toolbar slot: it goes there
        palette_assign(s_palette, slot, d.el);
        s_palette_dirty = true;
        audio_play(SFX_DROP);
        snprintf(msg, sizeof(msg), tr("%s is in slot %d."), name, slot + 1);
        palpage_message(msg);
        return;
    }

    if (cy >= TRAY_Y) {  // dropped on the toolbar: remove it
        if (d.from_ws) {
            fx_burst(cx, TRAY_Y - 4, T_RGB_DUST, 6, 70);
            audio_play(SFX_REMOVE);
        }
        return;
    }

    if (!d.from_ws && !can_take(d.el))
        return;  // from the palette, and the player can't pay for it
    int t = ws_item_at(&s_ws, cx, cy);
    if (t < 0) {
        if (place_new(d.el, d.x, d.y)) {
            if (!d.from_ws)
                game_buy(s_game, d.el);
            if (d.from_page) {
                snprintf(msg, sizeof(msg), tr("Added %s to the workspace."), name);
                palpage_message(msg);
            }
        }
        return;
    }
    if (!d.from_ws)
        game_buy(s_game, d.el);  // it landed on another item: it's on the workspace

    WsItem target = s_ws.items[t];
    if (s_spell_mode && s_can_cast) {  // the pair becomes a spell: both leave the workspace
        ws_remove(&s_ws, t);
        float bx = target.x + ICON_SIZE / 2, by = target.y + ICON_SIZE / 2;
        fx_burst(bx, by, g_categories[game_element_category(s_game, d.el)].color, 14, 120);
        fx_burst(bx, by, g_categories[game_element_category(s_game, target.el)].color, 14, 120);
        s_spell = (SpellRequest){ d.el, target.el, bx, by };
        s_spell_pending = true;
        if (d.from_page)
            palpage_close();
        return;
    }
    ElementId result = ELEMENT_NONE;
    CombineOutcome outcome = COMBINE_NOTHING;
    if (!s_spell_mode) {
        outcome = game_combine(s_game, d.el, target.el, &result);
        ui_top_on_combine(outcome, d.el, target.el, result);
    }

    if (outcome == COMBINE_NOTHING) {
        audio_play(SFX_FIZZLE);
        if (s_spell_mode) {
            ui_top_toast("%s", s_cant_cast);
            if (d.from_page)
                palpage_message(s_cant_cast);
        } else {
            s_fizzles++;
        }
        if (d.from_page && !s_spell_mode) {
            snprintf(msg, sizeof(msg), tr("%s and %s don't combine."), name, element_name(target.el));
            palpage_message(msg);
        }
        // Bounce the dropped item off to the side of the target so both stay visible.
        float nx = d.x >= target.x ? target.x + NUDGE : target.x - NUDGE;
        if (nx > WS_MAX_X)
            nx = target.x - NUDGE;
        if (nx < WS_MIN_X)
            nx = target.x + NUDGE;
        s_ws.items[t].shake = SHAKE_TIME;
        int i = ws_add(&s_ws, d.el, nx, d.y);
        if (i >= 0) {
            s_ws.items[i].shake = SHAKE_TIME;
            s_weave = (WeaveRequest){ d.el, target.el, s_ws.items[i].x, s_ws.items[i].y, target.x, target.y };
            s_weave_pending = !s_spell_mode;
        } else {
            ui_top_toast("The workspace is full. Drag something to Clear to remove it.");
        }
        return;
    }

    s_combos++;
    ws_remove(&s_ws, t);
    int i = ws_add(&s_ws, result, target.x, target.y);
    if (i >= 0)
        s_ws.items[i].pop = 1.0f;
    if (d.from_page) {
        snprintf(msg, sizeof(msg), tr("%s%s!"), tr(outcome == COMBINE_NEW ? "New: " : "Made "), element_name(result));
        palpage_message(msg);
    }
    u32 color = g_categories[element_info(result)->category].color;
    float bx = target.x + ICON_SIZE / 2, by = target.y + ICON_SIZE / 2;
    if (outcome == COMBINE_NEW) {
        fx_burst(bx, by, color, 28, 150);
        audio_play(SFX_DISCOVER);
        palette_on_discover(s_palette, result);
        s_flash_el = result;
        s_flash_t = FLASH_TIME;
    } else {
        fx_burst(bx, by, color, 10, 90);
        audio_play(SFX_COMBINE);
    }
}

// --- Input -----------------------------------------------------------------------
PlayAction play_input(u32 down, u32 held, u32 up)
{
    s_action = PLAY_NONE;
    if (down & KEY_R) {
        ui_press(UI_ID_SLOT0 + BAR_PALETTE);
        s_action = PLAY_OPEN_PALETTE;
        return s_action;
    }

    if (down & KEY_TOUCH) {
        if (s_drag.active)
            drag_cancel();
        hidTouchRead(&s_last_touch);
        pointer_down(s_last_touch.px, s_last_touch.py);
    } else if (held & KEY_TOUCH) {
        hidTouchRead(&s_last_touch);
        pointer_move(s_last_touch.px, s_last_touch.py);
    }
    // touch reads 0,0 on release: use the last position
    if ((up & KEY_TOUCH) && s_holding_visitor) {
        visitor_ui_release(over_clear(s_last_touch.px, s_last_touch.py));
        s_holding_visitor = false;
    }
    if ((up & KEY_TOUCH) && s_drag.active)
        resolve_drop();
    return s_action;
}

void play_update(float dt)
{
    s_time += dt;
    ws_update(&s_ws, dt);
    fx_update(dt);
    if (s_flash_t > 0)
        s_flash_t -= dt;
}

// --- Drawing ---------------------------------------------------------------------
static void draw_item(ElementId el, float x, float y, float shake, float pop, bool label)
{
    if (shake > 0)
        x += sinf(shake * 60.0f) * 3.0f * (shake / SHAKE_TIME);
    float scale = 1.0f + 0.35f * pop;
    gfx_icon_centered(el, (int)x + ICON_SIZE / 2, (int)y + ICON_SIZE / 2, scale);
    if (label)
        ui_text_shadow(x + ICON_SIZE / 2, y + ICON_SIZE + 1, 10, T_CREAM, TEXT_CENTER, "%s", element_name(el));
}

void play_draw_price(ElementId e, float right, float y)
{
    int cost = game_element_cost(s_game, e);
    if (cost > 0)  // the base elements are free: no tag
        ui_price(right, y, cost, s_game->aether >= cost);
}

void toolbar_draw(const Palette* p, int highlight, bool open)
{
    ui_shelf();
    for (int i = 0; i < PALETTE_SLOTS; i++) {
        float x = slot_x(i);
        ElementId e = p->slot[i];
        int flags = i == highlight ? UI_FOCUS : 0;
        if (e != ELEMENT_NONE && e == s_flash_el && s_flash_t > 0 && fmodf(s_flash_t, 0.4f) > 0.2f)
            flags |= UI_TARGET;
        ui_well(UI_ID_SLOT0 + i, x, BAR_SLOT_Y, BAR_SLOT, BAR_SLOT, flags);
        float dy = ui_well_offset(UI_ID_SLOT0 + i);
        if (e == ELEMENT_NONE) {
            gfx_text(x + BAR_SLOT / 2, BAR_SLOT_Y + 9 + dy, 18, T_WELL_LIP, TEXT_CENTER, "+");
        } else {
            gfx_icon(e, x + 4, BAR_SLOT_Y + 4 + dy, 1.0f);
            play_draw_price(e, x + BAR_SLOT + 2, BAR_SLOT_Y + BAR_SLOT - 9 + dy);
        }
    }
    // 6 px wider than a slot (3 px each side) so the label has room.
    ui_palette_plate(UI_ID_SLOT0 + BAR_PALETTE, slot_x(BAR_PALETTE) - 3, BAR_SLOT_Y, BAR_SLOT + 6, BAR_SLOT,
                     open, highlight == BAR_PALETTE ? UI_FOCUS : 0);
}

void play_draw(void)
{
    ui_mat();

    if (s_ws.count == 0 && !s_drag.active && s_spell_mode) {
        ui_text_shadow(160, 80, 13, T_CREAM_DIM, TEXT_CENTER, "Place two elements here, then drop");
        ui_text_shadow(160, 97, 13, T_CREAM_DIM, TEXT_CENTER, "one on the other to cast a spell.");
    } else if (s_ws.count == 0 && !s_drag.active) {
        ui_text_shadow(160, 80, 13, T_CREAM_DIM, TEXT_CENTER, "Drag elements up from the palette,");
        ui_text_shadow(160, 97, 13, T_CREAM_DIM, TEXT_CENTER, "or tap one to place it here.");
    }

    // Buttons along the top.
    bool dragging = s_drag.active && s_drag.moved;
    float dpx = s_drag.x + s_drag.off_x, dpy = s_drag.y + s_drag.off_y;  // the dragging pointer
    bool on_clear = dragging && over_clear(dpx, dpy);
    // The visitor held over Clear: they will be sent away
    bool visitor_on_clear = s_holding_visitor && visitor_ui_held() && over_clear(s_last_touch.px, s_last_touch.py);
    int on_slot = dragging && s_drag.from_page ? page_drop_slot(dpx, dpy) : -1;
    int hints = s_hints ? s_hints->banked : 0;
    if (s_spell_mode) {  // the Hint button's place shows the energy
        ui_energy(HINT_X, BTN_ROW_Y, HINT_W, BTN_ROW_H, s_energy, BATTLE_ENERGY_MAX);
    } else if (hints > 0 || !s_hints || !hints_for_sale(s_hints, s_game)) {
        char hint_label[24*3];
        snprintf(hint_label, sizeof(hint_label), tr("Hint: %d"), hints);
        ui_button(UI_ID_HINT, HINT_X, BTN_ROW_Y, HINT_W, BTN_ROW_H, hint_label, 12,
                  hints > 0 ? UI_ACCENT : UI_DISABLED);
    } else {  // none left: a hint is for sale
        bool afford = s_game->aether >= AETHER_HINT_COST;
        ui_button(UI_ID_HINT, HINT_X, BTN_ROW_Y, HINT_W, BTN_ROW_H, "", 12, afford ? 0 : UI_DISABLED);
        float dy = BTN_ROW_Y + (BTN_ROW_H - 11) / 2;
        gfx_text(HINT_X + 7, dy - 1, 12, afford ? T_CREAM : T_CREAM_FAINT, TEXT_LEFT, "Hint");
        ui_price(HINT_X + HINT_W - 4, dy, AETHER_HINT_COST, afford);
    }
    ui_button(UI_ID_CLEAR, CLEAR_X, BTN_ROW_Y, CLEAR_W, BTN_ROW_H, "Clear", 12,
              (s_ws.count > 0 || dragging || visitor_on_clear ? UI_DANGER : UI_DISABLED) |
              (on_clear || visitor_on_clear ? UI_FOCUS : 0));
    ui_button(UI_ID_MAP, MAP_BTN_X, BTN_ROW_Y, MAP_BTN_W, BTN_ROW_H, "", 12, 0);
    ui_map_picture(MAP_BTN_X + (MAP_BTN_W - 16) / 2, BTN_ROW_Y + (BTN_ROW_H - 12) / 2 + ui_well_offset(UI_ID_MAP));

    // Drop target highlight: the visitor, or an item to combine with
    bool on_visitor = dragging && !on_clear && on_slot < 0 && !s_spell_mode && visitor_ui_takes(dpx, dpy);
    int target = -1;
    if (dragging && !on_clear && on_slot < 0 && !on_visitor)
        target = ws_item_at(&s_ws, s_drag.x + ICON_SIZE / 2, s_drag.y + ICON_SIZE / 2);

    for (int i = 0; i < s_ws.count; i++) {
        const WsItem* it = &s_ws.items[i];
        if (it->el == s_hidden)
            continue;  // the weaving animation draws it
        if (i == target)
            ui_target_ring((int)it->x - 3, (int)it->y - 3, ICON_SIZE + 6, ICON_SIZE + 6, s_drag.active);
        draw_item(it->el, it->x, it->y, it->shake, it->pop, true);
    }

    if (!s_spell_mode)
        visitor_ui_draw(on_visitor);
    toolbar_draw(s_palette, on_slot, false);
    fx_draw();
    if (visitor_on_clear)
        ui_text_shadow(CLEAR_X - 6, BTN_ROW_Y + (BTN_ROW_H - 11) / 2, 11, T_GLOW, TEXT_RIGHT,
                       "Release to send them away");  // beside Clear: the visitor hangs below it

    if (s_drag.active) {
        float x = (int)s_drag.x, y = (int)s_drag.y;
        if (on_clear)
            ui_text_shadow(CLEAR_X + CLEAR_W / 2 - 30, BTN_ROW_Y + BTN_ROW_H + 6, 11, T_GLOW, TEXT_CENTER,
                           s_drag.from_ws ? "Release to remove" : "Release to discard");
        else if (on_slot >= 0)
            ui_text_shadow(160, TRAY_Y - 18, 11, T_GLOW, TEXT_CENTER, "Put it in slot %d", on_slot + 1);
        else if (target >= 0 && s_spell_mode)
            ui_text_shadow(160, TRAY_Y - 18, 11, s_can_cast ? T_GLOW : T_CREAM_DIM, TEXT_CENTER, "%s",
                           s_can_cast ? "Release to cast a spell" : s_cant_cast);
        else if (on_visitor)
            ui_text_shadow(VISITOR_HOME_X + VISITOR_W, TRAY_Y - 52, 11, T_GLOW, TEXT_RIGHT, "Give it to the %s",
                           visitor_ui_name());
        else if (dragging && y + ICON_SIZE / 2 >= TRAY_Y && s_drag.from_ws)
            ui_text_shadow(160, TRAY_Y - 18, 11, T_GLOW, TEXT_CENTER, "Release to remove");
        C2D_DrawEllipseSolid(x + 4, y + ICON_SIZE + 1, 0.5f, ICON_SIZE - 8, 6, T_SHADOW);
        gfx_icon(s_drag.el, x, y - 3, 1.0f);
    }
}
