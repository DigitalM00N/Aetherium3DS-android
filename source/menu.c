#include "lang.h"
#include "menu.h"

#include "audio.h"
#include "ui.h"

#define PANEL_X 50
#define PANEL_Y 12
#define PANEL_W 220
#define PANEL_H 224
#define BTN_X   70
#define BTN_W   180
#define BTN_H   16
#define BTN_Y0  40
#define BTN_DY  17

typedef enum { ITEM_ACTION, ITEM_MUSIC, ITEM_SOUNDS, ITEM_WEAVE, ITEM_VISITORS, ITEM_OUTLINE, ITEM_LANG } ItemKind;

typedef struct {
    const char* label;
    ItemKind kind;
    MenuAction action;
} MenuItem;

static const MenuItem MAIN_ITEMS[] = {
    { "Resume", ITEM_ACTION, MENU_RESUME },
    { "Info", ITEM_ACTION, MENU_INFO },
    { "Guestbook", ITEM_ACTION, MENU_GUESTBOOK },
    { "Language", ITEM_LANG, MENU_NONE },
    { "Music", ITEM_MUSIC, MENU_NONE },
    { "Sounds", ITEM_SOUNDS, MENU_NONE },
    { "Weave prompt", ITEM_WEAVE, MENU_NONE },
    { "Visitors", ITEM_VISITORS, MENU_NONE },
    { "Icon outline", ITEM_OUTLINE, MENU_NONE },
    { "Start over", ITEM_ACTION, MENU_NEW_GAME },
    { "Save & quit", ITEM_ACTION, MENU_QUIT },
};
static const MenuItem CONFIRM_ITEMS[] = {
    { "Cancel", ITEM_ACTION, MENU_RESUME },
    { "Erase and start over", ITEM_ACTION, MENU_NEW_GAME },
};
#define MAIN_COUNT    ((int)(sizeof(MAIN_ITEMS) / sizeof(MAIN_ITEMS[0])))
#define CONFIRM_COUNT ((int)(sizeof(CONFIRM_ITEMS) / sizeof(CONFIRM_ITEMS[0])))
#define START_OVER    9  // index of "Start over" in MAIN_ITEMS

static bool s_open;
static bool s_confirm;
static int s_sel;
static Settings* s_settings;

void menu_open(Settings* settings)
{
    s_open = true;
    s_confirm = false;
    s_sel = 0;
    s_settings = settings;
    audio_play(SFX_CLICK);
}

bool menu_is_open(void)
{
    return s_open;
}

static int item_count(void)
{
    return s_confirm ? CONFIRM_COUNT : MAIN_COUNT;
}

static const MenuItem* items(void)
{
    return s_confirm ? CONFIRM_ITEMS : MAIN_ITEMS;
}

static float btn_y(int i)
{
    return BTN_Y0 + (s_confirm ? 40 : 0) + i * BTN_DY;
}

static int* volume_of(const MenuItem* it)
{
    if (it->kind == ITEM_MUSIC)
        return &s_settings->music_vol;
    if (it->kind == ITEM_SOUNDS)
        return &s_settings->sfx_vol;
    return NULL;
}

// Steps a volume row by delta (in VOLUME_STEP units); wrap lets A cycle 100 -> 0.
// Any step flips a toggle (Weave prompt, Visitors, Icon outline).
static int* toggle_of(const MenuItem* it)
{
    return it->kind == ITEM_LANG ? &russian : it->kind == ITEM_WEAVE      ? &s_settings->weave_prompt
           : it->kind == ITEM_VISITORS ? &s_settings->visitors
           : it->kind == ITEM_OUTLINE  ? &s_settings->white_outline
                                       : NULL;
}

static MenuAction adjust(int i, int delta, bool wrap)
{
    int* toggle = toggle_of(&items()[i]);
    if (toggle) {
        *toggle = !*toggle;
        if(toggle==&russian) language_save();
        audio_play(SFX_CLICK);
        return MENU_SETTINGS;
    }
    int* v = volume_of(&items()[i]);
    if (!v)
        return MENU_NONE;
    int n = *v + delta * VOLUME_STEP;
    if (wrap && n > VOLUME_MAX)
        n = 0;
    n = settings_clamp_volume(n < 0 ? 0 : n);
    if (n == *v)
        return MENU_NONE;
    *v = n;
    return MENU_SETTINGS;  // main applies the volume, then the click below is heard at the new level
}

static MenuAction choose(int i)
{
    const MenuItem* it = &items()[i];
    if (it->kind != ITEM_ACTION)
        return adjust(i, +1, true);
    ui_press(UI_ID_MENU0 + i);
    audio_play(SFX_CLICK);
    MenuAction a = it->action;
    if (a == MENU_NEW_GAME && !s_confirm) {
        s_confirm = true;
        s_sel = 0;  // default to the safe choice
        return MENU_NONE;
    }
    if (a == MENU_RESUME && s_confirm) {
        s_confirm = false;
        s_sel = START_OVER;
        return MENU_NONE;
    }
    s_open = false;
    return a;
}

static void move(int delta)
{
    int n = item_count();
    s_sel = (s_sel + n + delta) % n;
    audio_play(SFX_CLICK);
}

MenuAction menu_input(u32 down)
{
    if (!s_open)
        return MENU_NONE;
    if (down & (KEY_DUP | KEY_CPAD_UP))
        move(-1);
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN))
        move(+1);
    if (down & (KEY_DLEFT | KEY_CPAD_LEFT))
        return adjust(s_sel, -1, false);
    if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT))
        return adjust(s_sel, +1, false);
    if (down & KEY_A)
        return choose(s_sel);
    if (down & (KEY_B | KEY_START)) {
        audio_play(SFX_CLICK);
        if (s_confirm) {
            s_confirm = false;
            s_sel = START_OVER;
            return MENU_NONE;
        }
        s_open = false;
        return MENU_RESUME;
    }
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        for (int i = 0; i < item_count(); i++) {
            if (t.px < BTN_X || t.px >= BTN_X + BTN_W || t.py < btn_y(i) || t.py >= btn_y(i) + BTN_H)
                continue;
            s_sel = i;
            if (items()[i].kind != ITEM_ACTION)  // left half quieter, right half louder
                return adjust(i, t.px < BTN_X + BTN_W / 2 ? -1 : +1, false);
            return choose(i);
        }
    }
    return MENU_NONE;
}

// Focus for the setting rows, which sit on the paper rather than being buttons.
static void draw_row(float y, bool sel)
{
    if (!sel)
        return;
    gfx_rrect(BTN_X, y, BTN_W, BTN_H, BTN_H / 2, T_PARCH_EDGE);
    gfx_rrect_line(BTN_X, y, BTN_W, BTN_H, BTN_H / 2, 1, T_BRASS_DARK);
}

static void draw_volume(float y, bool sel, const char* label, int vol)
{
    draw_row(y, sel);
    gfx_text(BTN_X + 10, y + 3, 13, sel ? T_INK : T_INK_DIM, TEXT_LEFT, "%s", label);
    u32 arrow = sel ? T_INK_RED : T_INK_DIM;
    gfx_text(BTN_X + 66, y + 3, 13, arrow, TEXT_LEFT, "\u2039");
    gfx_text(BTN_X + BTN_W - 8, y + 3, 13, arrow, TEXT_RIGHT, "\u203a");
    ui_slider(BTN_X + 78, y + 7, BTN_W - 98, (float)vol / VOLUME_MAX, sel);
}

// A two-way switch; on_text/off_text name the two sides (On/Off, or White/Dark).
static void draw_toggle(float y, bool sel, const char* label, bool on, const char* on_text, const char* off_text)
{
    draw_row(y, sel);
    gfx_text(BTN_X + 10, y + 3, 13, sel ? T_INK : T_INK_DIM, TEXT_LEFT, "%s", label);
    // A small brass switch: the knob sits right when on.
    float sx = BTN_X + BTN_W - 42, sy = y + 3;
    gfx_rrect(sx, sy, 30, 12, 6, on ? T_BRASS_DARK : T_WELL_LIP);
    gfx_rrect(sx + 1, sy + 1, 28, 10, 5, on ? T_BRASS : T_WELL);
    gfx_circle(on ? sx + 23 : sx + 7, sy + 6, 5, sel ? T_BRASS_LIGHT : T_PARCH);
    gfx_text(sx - 6, y + 3, 12, sel ? T_INK_RED : T_INK_DIM, TEXT_RIGHT, "%s", on ? on_text : off_text);
}

void menu_draw(void)
{
    if (!s_open)
        return;
    ui_scrim(BOTTOM_W, SCREEN_H);
    ui_dialog(PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
    if (s_confirm) {
        gfx_text(160, PANEL_Y + 30, 13, T_INK_RED, TEXT_CENTER, "Start over?");
        gfx_text(160, PANEL_Y + 52, 12, T_INK, TEXT_CENTER, "All your discoveries will be lost.");
    } else {
        gfx_text(160, PANEL_Y + 14, 13, T_INK_RED, TEXT_CENTER, "PAUSED");
    }
    for (int i = 0; i < item_count(); i++) {
        const MenuItem* it = &items()[i];
        bool sel = i == s_sel;
        float y = btn_y(i);
        int* v = volume_of(it);
        if (v) {
            draw_volume(y, sel, it->label, *v);
        } else if(it->kind==ITEM_LANG){
            draw_toggle(y,sel,it->label,russian,"Русский","English");
        } else if (toggle_of(it)) {
            bool outline = it->kind == ITEM_OUTLINE;
            draw_toggle(y, sel, it->label, *toggle_of(it), outline ? "White" : "On", outline ? "Dark" : "Off");
        } else {
            int flags = (sel ? UI_FOCUS : 0) | (it->action == MENU_NEW_GAME ? UI_DANGER : 0);
            ui_button(UI_ID_MENU0 + i, BTN_X, y, BTN_W, BTN_H, it->label, 14, flags);
        }
    }
}
