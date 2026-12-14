#include "lang.h"
#include "weave.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "gfx.h"
#include "player.h"
#include "sprite.h"
#include "ui.h"
#include "ui_top.h"

typedef enum { ST_CLOSED, ST_PROMPT, ST_FORM, ST_TYPES, ST_EDIT, ST_ANIM } Stage;

// Controls (UI_ID_WEAVE0 + n)
enum {
    W_NO, W_YES,                                  // prompt
    W_NAME, W_DESC, W_CAT_L, W_CAT_R, W_CANCEL, W_NEXT,  // form
    W_TOOL0, W_SIZE0 = W_TOOL0 + 4, W_UNDO = W_SIZE0 + 3, W_REDO, W_BACK, W_WEAVE,  // editor
    W_TYPE0, W_TYPES_BACK = W_TYPE0 + TRAIT_COUNT, W_TYPES_NEXT,               // types
    W_COUNT
};
_Static_assert(W_COUNT <= UI_ID_SHARE0 - UI_ID_WEAVE0, "weave controls overlap the next screen's");
#define ID(n) (UI_ID_WEAVE0 + (n))

// Prompt dialog
#define P_X 30
#define P_Y 44
#define P_W 260
#define P_H 150
#define P_BTN_Y (P_Y + P_H - 36)
#define P_BTN_W 100
#define P_NO_X  (P_X + 22)
#define P_YES_X (P_X + P_W - 22 - P_BTN_W)

// Form (rows: name, description, category, then the Cancel / Next buttons)
#define F_X      22
#define F_W      276
#define F_NAME_Y 62
#define F_DESC_Y 104
#define F_DESC_H 36
#define F_CAT_Y  162
#define F_BTN_Y  206
#define F_CANCEL_X 22
#define F_CANCEL_W 96
#define F_NEXT_X 168
#define F_NEXT_W 130
enum { ROW_NAME, ROW_DESC, ROW_CAT, ROW_CANCEL, ROW_NEXT };

// Types: a grid of toggles, then Back / Next (s_sel: a type, or SEL_TYPES_BACK / _NEXT)
#define TY_COLS  4
#define TY_X     22
#define TY_Y     56
#define TY_W     64
#define TY_H     22
#define TY_DX    (TY_W + 6)
#define TY_DY    25
#define SEL_TYPES_BACK TRAIT_COUNT
#define SEL_TYPES_NEXT (TRAIT_COUNT + 1)
_Static_assert(TY_Y + (TRAIT_COUNT + TY_COLS - 1) / TY_COLS * TY_DY <= F_BTN_Y - 18, "the types fit above the buttons");

// Editor
#define CANVAS_X 4
#define CANVAS_Y 26
#define CELL     6
#define CANVAS_W (SPRITE_SIZE * CELL)
#define TOOL_X   202
#define TOOL_Y   26
#define TOOL_S   26
#define TOOL_DX  29
#define SIZE_Y   58
#define SIZE_W   36
#define SIZE_DX  39
#define UNDO_Y   86
#define UNDO_W   55
#define UNDO_DX  59
#define SW_Y     118
#define SW_S     12
#define SW_DX    14
#define SW_COLS  8
#define END_Y    194
#define BACK_W   50
#define WEAVE_X  256
#define WEAVE_W  60
enum { TOOL_PENCIL, TOOL_ERASER, TOOL_FILL, TOOL_PICKER, TOOL_COUNT };

// Animation
#define GATHER_T  1.5f   // the pair spirals together
#define REVEAL_T  1.65f  // flash peak: the element appears
#define END_T     2.1f

static Stage s_stage;
static GameState* s_game;
static WeaveRequest s_req;
static char s_name[TEXT_BUF(ELEMENT_NAME_MAX)];
static char s_desc[TEXT_BUF(ELEMENT_DESC_MAX)];
static int s_cat;
static uint32_t s_traits;       // the types picked (bit TRAIT_*)
static int s_sel;               // focused control (prompt: 0/1, form: ROW_*)
static char s_msg[64*3];          // validation message
static float s_msg_t;
static SpriteCanvas s_canvas;   // big: keep it off the stack
static int s_tool, s_size = 1, s_swatch;
static bool s_stroke;
static int s_lx, s_ly;          // last stroke pixel
static bool s_dirty_px;         // canvas changed: refresh the preview texture
static ElementId s_result = ELEMENT_NONE;
static float s_t;
static bool s_revealed;
static int s_kb_row = -1;       // a tapped text field: its keyboard opens when the stylus lifts

static int preview_slot(void)
{
    return s_result != ELEMENT_NONE ? woven_index(s_result) : s_game->woven_count;
}

void weave_open(GameState* g, const WeaveRequest* r)
{
    s_game = g;
    s_req = *r;
    s_stage = ST_PROMPT;
    s_sel = 1;  // Weave
    s_name[0] = s_desc[0] = '\0';
    s_cat = game_element_category(g, r->a);
    s_traits = 0;  // none to start: the pair's own types stay hidden
    s_msg_t = 0;
    s_kb_row = -1;
    s_result = ELEMENT_NONE;
    sprite_reset(&s_canvas);
    s_tool = TOOL_PENCIL;
    s_size = 1;
    s_swatch = 0;
    s_stroke = false;
    s_dirty_px = true;
    audio_play(SFX_CLICK);
}

bool weave_is_open(void)
{
    return s_stage != ST_CLOSED;
}

ElementId weave_result(void)
{
    return s_result;
}

const uint32_t* weave_pixels(void)
{
    return s_canvas.px;
}

const WeaveRequest* weave_request(void)
{
    return &s_req;
}

bool weave_full_bottom(void)
{
    return s_stage == ST_FORM || s_stage == ST_TYPES || s_stage == ST_EDIT;
}

bool weave_owns_top(void)
{
    return s_stage == ST_FORM || s_stage == ST_TYPES || s_stage == ST_EDIT || (s_stage == ST_ANIM && !s_revealed);
}

static void message(const char* text)
{
    snprintf(s_msg, sizeof(s_msg), tr("%s"), text);
    s_msg_t = 2.5f;
    audio_play(SFX_FIZZLE);
}

static bool hit(const touchPosition* t, float x, float y, float w, float h)
{
    return t->px >= x && t->px < x + w && t->py >= y && t->py < y + h;
}

static WeaveEvent close_flow(void)
{
    s_stage = ST_CLOSED;
    audio_play(SFX_CLICK);
    return WEAVE_CLOSED;
}

// --- Prompt -----------------------------------------------------------------------------
static WeaveEvent prompt_choose(int choice)
{
    ui_press(ID(choice ? W_YES : W_NO));
    if (!choice)
        return close_flow();
    audio_play(SFX_CLICK);
    s_stage = ST_FORM;
    s_sel = ROW_NAME;
    return WEAVE_NONE;
}

static WeaveEvent prompt_input(u32 down)
{
    if (down & (KEY_DLEFT | KEY_DRIGHT | KEY_CPAD_LEFT | KEY_CPAD_RIGHT)) {
        s_sel = !s_sel;
        audio_play(SFX_CLICK);
    }
    if (down & KEY_A)
        return prompt_choose(s_sel);
    if (down & KEY_B)
        return prompt_choose(0);
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (hit(&t, P_NO_X, P_BTN_Y, P_BTN_W, 24))
            return prompt_choose(0);
        if (hit(&t, P_YES_X, P_BTN_Y, P_BTN_W, 24))
            return prompt_choose(1);
    }
    return WEAVE_NONE;
}

// --- Form --------------------------------------------------------------------------------
// The system keyboard; it blocks until the player is done. Keeps dst if they cancel.
static void edit_text(char* dst, int max_len, const char* hint)
{
#ifdef HWTEST
    // Test builds: the PC can't type on the system keyboard, so a tap fills in sample text.
    (void)hint;
    game_clean_text(dst, max_len, max_len == ELEMENT_NAME_MAX ? "Ember Pie" : "Still glowing from the oven.");
    return;
#endif
    SwkbdState kb;
    char buf[ELEMENT_DESC_MAX * 4 + 1];
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, max_len);
    swkbdSetHintText(&kb, hint);
    swkbdSetInitialText(&kb, dst);
    swkbdSetButton(&kb, SWKBD_BUTTON_LEFT, "Cancel", false);
    swkbdSetButton(&kb, SWKBD_BUTTON_RIGHT, "OK", true);
    swkbdSetValidation(&kb, SWKBD_ANYTHING, 0, 0);
    buf[0] = '\0';
    if (swkbdInputText(&kb, buf, sizeof(buf)) == SWKBD_BUTTON_CONFIRM)
        game_clean_text(dst, max_len, buf);
}

static void step_category(int delta)
{
    s_cat = (s_cat + CATEGORY_COUNT + delta) % CATEGORY_COUNT;
    ui_press(ID(delta < 0 ? W_CAT_L : W_CAT_R));
    audio_play(SFX_CLICK);
}

static WeaveEvent form_next(void)
{
    ui_press(ID(W_NEXT));
    switch (game_weave_check(s_game, s_req.a, s_req.b, s_name, s_desc, s_cat)) {
    case WEAVE_OK:
        audio_play(SFX_CLICK);
        s_stage = ST_TYPES;
        s_sel = 0;
        s_msg_t = 0;
        return WEAVE_NONE;
    case WEAVE_NO_NAME:    message("Give it a name first."); s_sel = ROW_NAME; break;
    case WEAVE_NAME_TAKEN: message("That name is already taken."); s_sel = ROW_NAME; break;
    case WEAVE_NO_DESC:    message("Write a short description."); s_sel = ROW_DESC; break;
    default:               message("This pair can't be woven."); break;
    }
    return WEAVE_NONE;
}

static WeaveEvent form_activate(int row)
{
    switch (row) {
    case ROW_NAME:
        ui_press(ID(W_NAME));
        edit_text(s_name, ELEMENT_NAME_MAX, "Name your element");
        return WEAVE_NONE;
    case ROW_DESC:
        ui_press(ID(W_DESC));
        edit_text(s_desc, ELEMENT_DESC_MAX, "Describe it in a few words");
        return WEAVE_NONE;
    case ROW_CAT:    step_category(+1); return WEAVE_NONE;
    case ROW_CANCEL: ui_press(ID(W_CANCEL)); return close_flow();
    default:         return form_next();
    }
}

static WeaveEvent form_input(u32 down, u32 held)
{
    if (s_kb_row >= 0) {
        // Opening the keyboard mid-touch leaves the touch "held" afterwards, which swallows
        // the next tap; so wait for the release.
        if (held & KEY_TOUCH)
            return WEAVE_NONE;
        int row = s_kb_row;
        s_kb_row = -1;
        return form_activate(row);
    }
    static const int up[] = { ROW_NAME, ROW_NAME, ROW_DESC, ROW_CAT, ROW_CAT };
    static const int dn[] = { ROW_DESC, ROW_CAT, ROW_NEXT, ROW_CANCEL, ROW_NEXT };
    int before = s_sel;
    if (down & (KEY_DUP | KEY_CPAD_UP))
        s_sel = up[s_sel];
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN))
        s_sel = dn[s_sel];
    if (down & (KEY_DLEFT | KEY_CPAD_LEFT)) {
        if (s_sel == ROW_CAT)
            step_category(-1);
        else if (s_sel == ROW_NEXT)
            s_sel = ROW_CANCEL;
    }
    if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT)) {
        if (s_sel == ROW_CAT)
            step_category(+1);
        else if (s_sel == ROW_CANCEL)
            s_sel = ROW_NEXT;
    }
    if (s_sel != before)
        audio_play(SFX_CLICK);
    if (down & KEY_A)
        return form_activate(s_sel);
    if (down & KEY_B)
        return close_flow();
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (hit(&t, F_X, F_NAME_Y, F_W, 24)) {
            s_sel = s_kb_row = ROW_NAME;
        } else if (hit(&t, F_X, F_DESC_Y, F_W, F_DESC_H)) {
            s_sel = s_kb_row = ROW_DESC;
        } else if (hit(&t, F_X, F_CAT_Y, 30, 22)) {
            s_sel = ROW_CAT;
            step_category(-1);
        } else if (hit(&t, F_X + F_W - 30, F_CAT_Y, 30, 22)) {
            s_sel = ROW_CAT;
            step_category(+1);
        } else if (hit(&t, F_CANCEL_X, F_BTN_Y, F_CANCEL_W, 24)) {
            return close_flow();
        } else if (hit(&t, F_NEXT_X, F_BTN_Y, F_NEXT_W, 24)) {
            s_sel = ROW_NEXT;
            return form_next();
        }
    }
    return WEAVE_NONE;
}

// --- Types --------------------------------------------------------------------------------
static void types_toggle(int t)
{
    s_traits ^= 1u << t;
    ui_press(ID(W_TYPE0 + t));
    audio_play(SFX_CLICK);
}

static WeaveEvent types_back(void)
{
    ui_press(ID(W_TYPES_BACK));
    audio_play(SFX_CLICK);
    s_stage = ST_FORM;
    s_sel = ROW_NEXT;
    return WEAVE_NONE;
}

static WeaveEvent types_next(void)
{
    ui_press(ID(W_TYPES_NEXT));
    audio_play(SFX_CLICK);
    s_stage = ST_EDIT;
    s_msg_t = 0;
    return WEAVE_NONE;
}

static WeaveEvent types_input(u32 down)
{
    int before = s_sel;
    int rows = (TRAIT_COUNT + TY_COLS - 1) / TY_COLS;
    if (s_sel < TRAIT_COUNT) {
        int col = s_sel % TY_COLS, row = s_sel / TY_COLS;
        if ((down & (KEY_DLEFT | KEY_CPAD_LEFT)) && col > 0)
            s_sel--;
        if ((down & (KEY_DRIGHT | KEY_CPAD_RIGHT)) && col < TY_COLS - 1 && s_sel + 1 < TRAIT_COUNT)
            s_sel++;
        if ((down & (KEY_DUP | KEY_CPAD_UP)) && row > 0)
            s_sel -= TY_COLS;
        if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) {
            if (s_sel + TY_COLS < TRAIT_COUNT)
                s_sel += TY_COLS;
            else  // the last row: down to the button below
                s_sel = col < TY_COLS / 2 ? SEL_TYPES_BACK : SEL_TYPES_NEXT;
        }
    } else {
        if (down & (KEY_DLEFT | KEY_CPAD_LEFT))
            s_sel = SEL_TYPES_BACK;
        if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT))
            s_sel = SEL_TYPES_NEXT;
        if (down & (KEY_DUP | KEY_CPAD_UP))
            s_sel = (rows - 1) * TY_COLS + (s_sel == SEL_TYPES_BACK ? 0 : TY_COLS - 1);
        if (s_sel >= TRAIT_COUNT && s_sel != SEL_TYPES_BACK && s_sel != SEL_TYPES_NEXT)
            s_sel = TRAIT_COUNT - 1;
    }
    if (s_sel != before)
        audio_play(SFX_CLICK);
    if (down & KEY_A) {
        if (s_sel < TRAIT_COUNT)
            types_toggle(s_sel);
        else
            return s_sel == SEL_TYPES_BACK ? types_back() : types_next();
    }
    if (down & KEY_B)
        return types_back();
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        for (int i = 0; i < TRAIT_COUNT; i++)
            if (hit(&t, TY_X + (i % TY_COLS) * TY_DX, TY_Y + (i / TY_COLS) * TY_DY, TY_W, TY_H)) {
                s_sel = i;
                types_toggle(i);
            }
        if (hit(&t, F_CANCEL_X, F_BTN_Y, F_CANCEL_W, 24))
            return types_back();
        if (hit(&t, F_NEXT_X, F_BTN_Y, F_NEXT_W, 24))
            return types_next();
    }
    return WEAVE_NONE;
}

// --- Editor -------------------------------------------------------------------------------
static uint32_t paint_color(void)
{
    return s_tool == TOOL_ERASER ? SPRITE_CLEAR : g_sprite_swatches[s_swatch];
}

static void pick_color(int x, int y)
{
    uint32_t c = sprite_get(s_canvas.px, x, y);
    for (int i = 0; i < SPRITE_SWATCHES; i++)
        if (g_sprite_swatches[i] == c)
            s_swatch = i;
}

static void canvas_touch(int x, int y, bool first)
{
    if (x < 0 || y < 0 || x >= SPRITE_SIZE || y >= SPRITE_SIZE) {
        if (!first && s_stroke)
            sprite_line(s_canvas.px, s_lx, s_ly, x, y, s_size, paint_color());  // clipped
        return;
    }
    switch (s_tool) {
    case TOOL_FILL:
        if (first && sprite_get(s_canvas.px, x, y) != paint_color()) {
            sprite_checkpoint(&s_canvas);
            sprite_fill(s_canvas.px, x, y, paint_color());
            audio_play(SFX_DROP);
        }
        return;
    case TOOL_PICKER:
        pick_color(x, y);
        return;
    default:
        if (first) {
            sprite_checkpoint(&s_canvas);
            sprite_plot(s_canvas.px, x, y, s_size, paint_color());
        } else {
            sprite_line(s_canvas.px, s_lx, s_ly, x, y, s_size, paint_color());
        }
        s_stroke = true;
        break;
    }
    s_lx = x;
    s_ly = y;
}

static WeaveEvent edit_weave(void)
{
    ui_press(ID(W_WEAVE));
    if (sprite_blank(s_canvas.px)) {
        message("Draw your element first.");
        return WEAVE_NONE;
    }
    ElementId e = game_weave(s_game, s_req.a, s_req.b, s_name, s_desc, s_cat);
    if (e == ELEMENT_NONE) {
        message("This pair can't be woven.");
        return WEAVE_NONE;
    }
    game_set_woven_by(s_game, e, player_name());  // signed by the console owner
    game_set_woven_traits(s_game, e, s_traits);
    s_result = e;
    gfx_woven_set(woven_index(e), s_canvas.px);
    s_stage = ST_ANIM;
    s_t = 0;
    s_revealed = false;
    audio_play(SFX_HINT);
    return WEAVE_CREATED;
}

static WeaveEvent edit_input(u32 down, u32 held)
{
    if (down & KEY_L) {
        ui_press(ID(W_UNDO));
        s_dirty_px |= sprite_undo(&s_canvas);
    }
    if (down & KEY_R) {
        ui_press(ID(W_REDO));
        s_dirty_px |= sprite_redo(&s_canvas);
    }
    if (down & KEY_B) {
        audio_play(SFX_CLICK);
        s_stage = ST_TYPES;
        s_sel = SEL_TYPES_NEXT;
        return WEAVE_NONE;
    }
    if (!(held & KEY_TOUCH)) {
        if (s_stroke)
            audio_play(SFX_DROP);
        s_stroke = false;
        return WEAVE_NONE;
    }
    touchPosition t;
    hidTouchRead(&t);
    bool first = down & KEY_TOUCH;
    if (hit(&t, CANVAS_X, CANVAS_Y, CANVAS_W, CANVAS_W) || (!first && s_stroke)) {
        int x = ((int)t.px - CANVAS_X) / CELL, y = ((int)t.py - CANVAS_Y) / CELL;
        if ((int)t.px < CANVAS_X)
            x = -1;
        if ((int)t.py < CANVAS_Y)
            y = -1;
        canvas_touch(x, y, first);
        s_dirty_px = true;
        return WEAVE_NONE;
    }
    if (!first)
        return WEAVE_NONE;
    for (int i = 0; i < TOOL_COUNT; i++)
        if (hit(&t, TOOL_X + i * TOOL_DX, TOOL_Y, TOOL_S, TOOL_S)) {
            s_tool = i;
            audio_play(SFX_CLICK);
        }
    for (int i = 0; i < 3; i++)
        if (hit(&t, TOOL_X + i * SIZE_DX, SIZE_Y, SIZE_W, 22)) {
            s_size = i + 1;
            audio_play(SFX_CLICK);
        }
    if (hit(&t, TOOL_X, UNDO_Y, UNDO_W, 22) && sprite_undo(&s_canvas)) {
        s_dirty_px = true;
        audio_play(SFX_CLICK);
    }
    if (hit(&t, TOOL_X + UNDO_DX, UNDO_Y, UNDO_W, 22) && sprite_redo(&s_canvas)) {
        s_dirty_px = true;
        audio_play(SFX_CLICK);
    }
    for (int i = 0; i < SPRITE_SWATCHES; i++)
        if (hit(&t, TOOL_X + (i % SW_COLS) * SW_DX - 1, SW_Y + (i / SW_COLS) * SW_DX - 1, SW_DX, SW_DX)) {
            s_swatch = i;
            if (s_tool == TOOL_ERASER || s_tool == TOOL_PICKER)
                s_tool = TOOL_PENCIL;
            audio_play(SFX_CLICK);
        }
    if (hit(&t, TOOL_X, END_Y, BACK_W, 24)) {
        audio_play(SFX_CLICK);
        s_stage = ST_TYPES;
        s_sel = SEL_TYPES_NEXT;
    }
    if (hit(&t, WEAVE_X, END_Y, WEAVE_W, 24))
        return edit_weave();
    return WEAVE_NONE;
}

// --- Animation -------------------------------------------------------------------------
WeaveEvent weave_input(u32 down, u32 held, u32 up)
{
    (void)up;
    switch (s_stage) {
    case ST_PROMPT: return prompt_input(down);
    case ST_FORM:   return form_input(down, held);
    case ST_TYPES:  return types_input(down);
    case ST_EDIT:   return edit_input(down, held);
    case ST_ANIM:
        if ((down & (KEY_A | KEY_B | KEY_TOUCH)) && s_t < REVEAL_T - 0.05f)
            s_t = REVEAL_T - 0.05f;  // skip to the reveal
        return WEAVE_NONE;
    default: return WEAVE_NONE;
    }
}

WeaveEvent weave_update(float dt)
{
    if (s_msg_t > 0)
        s_msg_t -= dt;
    if (s_dirty_px && s_stage != ST_CLOSED && s_stage != ST_ANIM) {
        gfx_woven_set(preview_slot(), s_canvas.px);
        s_dirty_px = false;
    }
    if (s_stage != ST_ANIM)
        return WEAVE_NONE;
    s_t += dt;
    if (!s_revealed && s_t >= REVEAL_T) {
        s_revealed = true;
        audio_play(SFX_DISCOVER);
        return WEAVE_REVEALED;
    }
    if (s_t >= END_T)
        s_stage = ST_CLOSED;
    return WEAVE_NONE;
}

// --- Drawing ---------------------------------------------------------------------------
static float ease_in_out(float x)
{
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * x * (3 - 2 * x);
}

// The preview card on the top screen: picture, name, category, recipe and description.
void weave_draw_top(void)
{
    ui_top_draw_header();
    ui_card(TOP_CARD_X, TOP_CARD_Y, TOP_CARD_W, TOP_CARD_H, 0);
    float icx = 72, icy = 122;
    bool anim = s_stage == ST_ANIM;
    const char* heading = anim ? "WEAVING..." : s_stage == ST_EDIT ? "DRAW YOUR ELEMENT"
                      : s_stage == ST_TYPES                              ? "CHOOSE ITS TYPES"
                                                                         : "WEAVE A NEW ELEMENT";
    gfx_text(200, 44, 13, T_AETHER_INK, TEXT_CENTER, "%s", heading);
    float glow = anim ? 0.6f + 0.4f * ui_pulse(10) : 0.35f + 0.25f * ui_pulse(2.5f);
    gfx_circle(icx, icy, 44, T_AETHER_GLOW_A((u8)(90 * glow)));
    ui_icon_disc(icx, icy);
    if (sprite_blank(s_canvas.px))
        gfx_text(icx, icy - 16, 32, T_INK_DIM, TEXT_CENTER, "?");
    else
        gfx_icon_centered(woven_id(preview_slot()), icx, icy, 2.0f);

    float x = 124;
    if (s_name[0])
        gfx_text(x, 62, 24, T_INK, TEXT_LEFT, "%s", s_name);
    else
        gfx_text(x, 66, 16, T_INK_DIM, TEXT_LEFT, "(unnamed)");
    ui_chip(x, 94, s_cat);
    gfx_text(x, 114, 13, T_INK_RED, TEXT_LEFT, "%s + %s", game_element_name(s_game, s_req.a),
             game_element_name(s_game, s_req.b));
    if (s_desc[0])
        gfx_text_wrap(x, 136, 13, T_INK, 244, s_desc);
    else
        gfx_text(x, 136, 13, T_INK_DIM, TEXT_LEFT, "(no description yet)");

    const char* help = s_stage == ST_FORM    ? "Tap a field to type.   A: select   B: cancel"
                       : s_stage == ST_TYPES ? "Tap a type to add or remove it.   B: back"
                       : s_stage == ST_EDIT ? "Touch to draw.   L/R: undo/redo   B: back"
                                            : "A: skip";
    ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER, "%s", help);
}

static void draw_prompt(void)
{
    ui_scrim(BOTTOM_W, SCREEN_H);
    ui_dialog(P_X, P_Y, P_W, P_H);
    float cx = P_X + P_W / 2;
    gfx_text(cx, P_Y + 18, 13, T_INK_RED, TEXT_CENTER, "Nothing happens...");
    // the pair, and the unknown it could become
    float iy = P_Y + 54;
    gfx_icon_centered(s_req.a, cx - 70, iy, 1.0f);
    gfx_text(cx - 35, iy - 9, 16, T_INK_DIM, TEXT_CENTER, "+");
    gfx_icon_centered(s_req.b, cx, iy, 1.0f);
    gfx_text(cx + 35, iy - 9, 16, T_INK_DIM, TEXT_CENTER, "=");
    gfx_circle(cx + 70, iy, 15, T_AETHER_GLOW_A((u8)(120 + 80 * ui_pulse(3))));
    gfx_text(cx + 70, iy - 10, 18, T_AETHER_DARK, TEXT_CENTER, "?");
    gfx_text(cx, P_Y + 78, 12, T_INK, TEXT_CENTER, "Weave them into something new?");
    gfx_text(cx, P_Y + 94, 11, T_AETHER_INK, TEXT_CENTER, "Costs %d Aether (you have %d)", AETHER_WEAVE_COST,
             s_game->aether);
    ui_button(ID(W_NO), P_NO_X, P_BTN_Y, P_BTN_W, 24, "Not now", 13, s_sel == 0 ? UI_FOCUS : 0);
    ui_button(ID(W_YES), P_YES_X, P_BTN_Y, P_BTN_W, 24, "Weave", 13, UI_ACCENT | (s_sel == 1 ? UI_FOCUS : 0));
}

static void draw_form(void)
{
    ui_mat();
    ui_dialog(8, 10, 304, 222);
    gfx_text(160, 24, 13, T_INK_RED, TEXT_CENTER, "WEAVE A NEW ELEMENT");
    gfx_text(160, 40, 11, T_INK_DIM, TEXT_CENTER, "from %s + %s", game_element_name(s_game, s_req.a),
             game_element_name(s_game, s_req.b));

    gfx_text(F_X + 4, F_NAME_Y - 12, 11, s_sel == ROW_NAME ? T_INK_RED : T_INK_DIM, TEXT_LEFT, "Name");
    ui_field(ID(W_NAME), F_X, F_NAME_Y, F_W, 24, s_name[0] ? s_name : "Tap to name it", !s_name[0]);
    if (s_sel == ROW_NAME)
        gfx_rrect_line(F_X - 2, F_NAME_Y - 2, F_W + 4, 28, 14, 1, T_BRASS_DARK);

    gfx_text(F_X + 4, F_DESC_Y - 12, 11, s_sel == ROW_DESC ? T_INK_RED : T_INK_DIM, TEXT_LEFT, "Description");
    ui_textbox(ID(W_DESC), F_X, F_DESC_Y, F_W, F_DESC_H, s_desc[0] ? s_desc : "Tap to describe it", !s_desc[0]);
    if (s_sel == ROW_DESC)
        gfx_rrect_line(F_X - 2, F_DESC_Y - 2, F_W + 4, F_DESC_H + 4, T_R_SLOT + 2, 1, T_BRASS_DARK);

    gfx_text(F_X + 4, F_CAT_Y - 12, 11, s_sel == ROW_CAT ? T_INK_RED : T_INK_DIM, TEXT_LEFT, "Category");
    int focus = s_sel == ROW_CAT ? UI_FOCUS : 0;
    ui_button(ID(W_CAT_L), F_X, F_CAT_Y, 30, 22, "‹", 14, focus);
    ui_button(ID(W_CAT_R), F_X + F_W - 30, F_CAT_Y, 30, 22, "›", 14, focus);
    // centre the chip between the arrows
    float cw = gfx_text_width(11, g_categories[s_cat].name) + 13;
    ui_chip((int)(160 - cw / 2), F_CAT_Y + 5, s_cat);

    if (s_msg_t > 0)
        gfx_text(160, F_BTN_Y - 16, 11, T_INK_RED, TEXT_CENTER, "%s", s_msg);
    ui_button(ID(W_CANCEL), F_CANCEL_X, F_BTN_Y, F_CANCEL_W, 24, "Cancel", 13, s_sel == ROW_CANCEL ? UI_FOCUS : 0);
    ui_button(ID(W_NEXT), F_NEXT_X, F_BTN_Y, F_NEXT_W, 24, "Next: types", 13,
              UI_ACCENT | (s_sel == ROW_NEXT ? UI_FOCUS : 0));
}

static void draw_types(void)
{
    ui_mat();
    ui_dialog(8, 10, 304, 222);
    gfx_text(160, 24, 13, T_INK_RED, TEXT_CENTER, "What is %s like?", s_name);
    gfx_text(160, 40, 11, T_INK_DIM, TEXT_CENTER, "Pick any that fit. Visitors ask for these.");
    for (int i = 0; i < TRAIT_COUNT; i++) {
        bool on = (s_traits >> i) & 1;
        int flags = (on ? UI_ON : 0) | (s_sel == i ? UI_FOCUS : 0);
        ui_button(ID(W_TYPE0 + i), TY_X + (i % TY_COLS) * TY_DX, TY_Y + (i / TY_COLS) * TY_DY, TY_W, TY_H,
                  g_traits[i].name, 12, flags);
    }
    if (s_msg_t > 0)
        gfx_text(160, F_BTN_Y - 16, 11, T_INK_RED, TEXT_CENTER, "%s", s_msg);
    ui_button(ID(W_TYPES_BACK), F_CANCEL_X, F_BTN_Y, F_CANCEL_W, 24, "Back", 13,
              s_sel == SEL_TYPES_BACK ? UI_FOCUS : 0);
    ui_button(ID(W_TYPES_NEXT), F_NEXT_X, F_BTN_Y, F_NEXT_W, 24, "Next: draw it", 13,
              UI_ACCENT | (s_sel == SEL_TYPES_NEXT ? UI_FOCUS : 0));
}

static void draw_editor(void)
{
    ui_mat();
    ui_text_shadow(CANVAS_X + 2, 7, 12, T_CREAM, TEXT_LEFT, "Draw %s", s_name);

    // canvas: transparency checks, the picture (from the preview texture), a frame
    gfx_rect(CANVAS_X - 2, CANVAS_Y - 2, CANVAS_W + 4, CANVAS_W + 4, T_WELL_DEEP);
    ui_checker(CANVAS_X, CANVAS_Y, CANVAS_W, CANVAS_W, CELL * 4);
    gfx_icon(woven_id(preview_slot()), CANVAS_X, CANVAS_Y, (float)CELL);

    for (int i = 0; i < TOOL_COUNT; i++) {
        float x = TOOL_X + i * TOOL_DX;
        ui_button(ID(W_TOOL0 + i), x, TOOL_Y, TOOL_S, TOOL_S, "", 12, s_tool == i ? UI_ACCENT | UI_FOCUS : 0);
        ui_glyph(UI_GLYPH_PENCIL + i, x + 3, TOOL_Y + 3, false);
    }
    for (int i = 0; i < 3; i++) {
        float x = TOOL_X + i * SIZE_DX;
        ui_button(ID(W_SIZE0 + i), x, SIZE_Y, SIZE_W, 22, "", 12, s_size == i + 1 ? UI_ACCENT | UI_FOCUS : 0);
        int s = 2 * (i + 1);
        gfx_rect(x + SIZE_W / 2 - s / 2, SIZE_Y + 11 - s / 2, s, s, s_size == i + 1 ? T_GLOW : T_CREAM);
    }
    bool can_undo = s_canvas.n_undo > 0, can_redo = s_canvas.n_redo > 0;
    ui_button(ID(W_UNDO), TOOL_X, UNDO_Y, UNDO_W, 22, "", 12, can_undo ? 0 : UI_DISABLED);
    ui_glyph(UI_GLYPH_UNDO, TOOL_X + UNDO_W / 2 - 10, UNDO_Y + 1, !can_undo);
    ui_button(ID(W_REDO), TOOL_X + UNDO_DX, UNDO_Y, UNDO_W, 22, "", 12, can_redo ? 0 : UI_DISABLED);
    ui_glyph(UI_GLYPH_REDO, TOOL_X + UNDO_DX + UNDO_W / 2 - 10, UNDO_Y + 1, !can_redo);

    for (int i = 0; i < SPRITE_SWATCHES; i++) {
        float x = TOOL_X + (i % SW_COLS) * SW_DX, y = SW_Y + (i / SW_COLS) * SW_DX;
        uint32_t c = g_sprite_swatches[i];
        ui_swatch(UI_ID_NONE, x, y, SW_S, RGB(c >> 24, (c >> 16) & 0xFF, (c >> 8) & 0xFF),
                  i == s_swatch && s_tool != TOOL_ERASER);
    }

    ui_button(ID(W_BACK), TOOL_X, END_Y, BACK_W, 24, "Back", 12, 0);
    ui_button(ID(W_WEAVE), WEAVE_X, END_Y, WEAVE_W, 24, "Weave!", 13, UI_ACCENT);

    if (s_msg_t > 0)
        ui_text_shadow(CANVAS_X + 2, 224, 11, T_GLOW, TEXT_LEFT, "%s", s_msg);
    else
        ui_text_shadow(CANVAS_X + 2, 224, 11, T_CREAM_DIM, TEXT_LEFT, "Costs %d Aether   L/R: undo/redo   B: back",
                       AETHER_WEAVE_COST);
}

// The pair spirals together inside a turning circle of runes, a flash, and the new
// element is there (play reveals it on the workspace).
static void draw_anim(void)
{
    float mx = s_req.bx + ICON_SIZE / 2, my = s_req.by + ICON_SIZE / 2;  // where they meet
    float t = s_t;
    // rune circle: fades in, turns, and fades out after the flash
    float ring_a = t < 0.4f ? t / 0.4f : t < REVEAL_T ? 1 : 1 - (t - REVEAL_T) / (END_T - REVEAL_T);
    if (ring_a < 0)
        ring_a = 0;
    float rr = 34 + 4 * sinf(t * 3);
    for (int i = 0; i < 24; i++) {
        float ang = t * 1.3f + i * (float)M_PI * 2 / 24;
        gfx_circle(mx + cosf(ang) * rr, my + sinf(ang) * rr, 1.2f, T_WEAVE_THREAD_A((u8)(200 * ring_a)));
    }
    for (int i = 0; i < 6; i++) {  // runes: small diamonds turning the other way
        float ang = -t * 0.9f + i * (float)M_PI / 3;
        float rx = mx + cosf(ang) * (rr + 8), ry = my + sinf(ang) * (rr + 8);
        u32 c = T_WEAVE_THREAD_A((u8)(230 * ring_a));
        gfx_triangle(rx, ry - 4, rx - 3, ry, rx + 3, ry, c);
        gfx_triangle(rx, ry + 4, rx - 3, ry, rx + 3, ry, c);
    }

    if (t < REVEAL_T) {
        // the pair: lift to an orbit, then spiral in, leaving violet threads
        float g = ease_in_out(t / GATHER_T);
        float a0 = atan2f(s_req.ay - s_req.by, s_req.ax - s_req.bx);
        float lift = t < 0.3f ? t / 0.3f : 1;
        for (int k = 0; k < 2; k++) {
            ElementId el = k ? s_req.b : s_req.a;
            float sx = (k ? s_req.bx : s_req.ax) + ICON_SIZE / 2, sy = (k ? s_req.by : s_req.ay) + ICON_SIZE / 2;
            float base = a0 + (k ? (float)M_PI : 0);
            // the thread: points along the recent path
            for (int j = 6; j >= 0; j--) {
                float tj = t - j * 0.04f;
                if (tj < 0)
                    continue;
                float gj = ease_in_out(tj / GATHER_T), r = 30 * (1 - gj), ang = base + 9 * gj;
                float lj = tj < 0.3f ? tj / 0.3f : 1;
                float px = sx + (mx + cosf(ang) * r - sx) * lj, py = sy + (my + sinf(ang) * r - sy) * lj;
                gfx_circle(px, py, 2.5f - j * 0.3f, T_WEAVE_THREAD_A((u8)(180 - j * 22)));
            }
            float r = 30 * (1 - g), ang = base + 9 * g;
            float ox = mx + cosf(ang) * r, oy = my + sinf(ang) * r;
            float x = sx + (ox - sx) * lift, y = sy + (oy - sy) * lift;
            gfx_icon_fade(el, x, y, 1.0f - 0.5f * g, 1.0f - 0.6f * g);
        }
        // the glow gathering where they meet
        gfx_circle(mx, my, 6 + 16 * g, T_AETHER_GLOW_A((u8)(60 + 120 * g)));
    }

    // the flash: swells to the reveal, then fades
    float f = t < GATHER_T ? 0 : t < REVEAL_T ? (t - GATHER_T) / (REVEAL_T - GATHER_T)
                                              : 1 - (t - REVEAL_T) / (END_T - REVEAL_T);
    if (f > 0) {
        gfx_circle(mx, my, 20 + 40 * f, T_WEAVE_FLASH_A((u8)(200 * f)));
        gfx_circle(mx, my, 10 + 16 * f, T_WEAVE_FLASH_A((u8)(255 * f)));
    }
}

void weave_draw_bottom(void)
{
    switch (s_stage) {
    case ST_PROMPT: draw_prompt(); break;
    case ST_FORM:   draw_form(); break;
    case ST_TYPES:  draw_types(); break;
    case ST_EDIT:   draw_editor(); break;
    case ST_ANIM:   draw_anim(); break;
    default:        break;
    }
}
