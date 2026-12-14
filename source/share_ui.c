#include "lang.h"
#include "share_ui.h"

#include <citro2d.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "audio.h"
#include "gfx.h"
#include "save.h"
#include "share.h"
#include "share_qr.h"
#include "sprite.h"
#include "ui.h"
#include "ui_top.h"

typedef enum {
    ST_CLOSED,
    ST_HOME,          // Send / Receive / Back
    ST_PICK,          // choose an element to send
    ST_SEND_CONFIRM,
    ST_SENT,          // its code on the top screen
    ST_SCAN,          // the camera is looking for a code
    ST_RECV_CONFIRM,  // add the element that was found?
} Stage;

// Controls (ui ids UI_ID_SHARE0 + n)
enum {
    C_SEND, C_RECEIVE, C_BACK,  // home
    C_PICK_BACK, C_PICK_SHARE,  // pick
    C_NO, C_YES,                // dialogs
    C_DONE,                     // sent
    C_SCAN_CANCEL,              // scan
    C_ROW0,                     // pick rows: C_ROW0 + visible row
};
#define ID(n) (UI_ID_SHARE0 + (n))

// Bottom-screen dialog
#define D_X     30
#define D_Y     30
#define D_W     260
#define D_H     180
#define D_BTN_W 180
#define D_BTN_X (D_X + (D_W - D_BTN_W) / 2)
// Home: Send and Receive, then Back a little apart, all inside the dialog with a margin.
#define HOME_BTN_Y(i) (D_Y + 66 + (i) * 32 + ((i) == 2 ? 6 : 0))
// Yes/no dialog buttons
#define Q_BTN_W 96
#define Q_BTN_Y (D_Y + D_H - 40)
#define Q_NO_X  (D_X + 22)
#define Q_YES_X (D_X + D_W - 22 - Q_BTN_W)
// Pick list
#define L_X      10
#define L_Y      32
#define L_W      284
#define L_ROW_H  34
#define L_ROWS   5
#define FOOT_Y   210
#define FOOT_W   96
#define FOOT_H   24

// Camera: VGA from the outer camera; the preview shows every second pixel
#define CAM_W     640
#define CAM_H     480
#define PREV_W    320
#define PREV_H    240
#define CAM_BYTES (CAM_W * CAM_H * 2)
#define CAM_BUFS  3  // one filling, one newest, one being read

static Stage s_stage = ST_CLOSED;
static GameState* s_game;
static char s_save_path[200];
static char s_dir[200];  // the save's folder
static int s_sel;        // focused control or list row
static char s_msg[96*3];
static float s_msg_t;
static float s_t;

// Send
static int s_list[WOVEN_MAX];  // shareable woven indices
static int s_list_n, s_top;
static int s_sent;              // woven index of the code being shown
static uint32_t s_px[SPRITE_PIXELS];
static ShareQr s_qr;
static char s_file[320];      // where the PNG went (for the message)


// Receive
static SharedElement s_in;
static ElementId s_imported = ELEMENT_NONE;
static bool s_found;
static uint8_t s_found_buf[SHARE_MAX_BYTES];
static size_t s_found_len;
static char s_last_bad[16];  // the last code rejected, so its message isn't repeated every frame

// --- Helpers ------------------------------------------------------------------------------------
static void message(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void message(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_msg, sizeof(s_msg), tr(fmt), ap);
    va_end(ap);
    s_msg_t = 4.0f;
}

static bool hit(const touchPosition* t, float x, float y, float w, float h)
{
    return t->px >= x && t->px < x + w && t->py >= y && t->py < y + h;
}

// Offset of texel (x, y) in a tiled GPU texture `tex_w` wide (8x8 tiles, Morton order inside).

static const char* pair_name(ElementId e)
{
    return game_has(s_game, e) ? game_element_name(s_game, e) : "?";
}

// --- Opening and closing -----------------------------------------------------------------------
void share_open(GameState* g, const char* save_path)
{
    s_game = g;
    snprintf(s_save_path, sizeof(s_save_path), tr("%s"), save_path);
    const char* slash = strrchr(save_path, '/');
    snprintf(s_dir, sizeof(s_dir), tr("%.*s"), slash ? (int)(slash - save_path) : 0, save_path);
    s_stage = ST_HOME;
    s_sel = 0;
    s_msg_t = 0;
    s_imported = ELEMENT_NONE;
    audio_play(SFX_CLICK);
}

bool share_is_open(void)
{
    return s_stage != ST_CLOSED;
}

static void camera_stop(void);

void share_close(void)
{
    camera_stop();
    s_stage = ST_CLOSED;
}

static ShareEvent close_flow(void)
{
    share_close();
    audio_play(SFX_CLICK);
    return SHARE_CLOSED;
}

static void go_home(int sel)
{
    camera_stop();
    s_stage = ST_HOME;
    s_sel = sel;
}

// --- Send -------------------------------------------------------------------------------------------
static void open_pick(void)
{
    s_list_n = 0;
    for (int i = 0; i < s_game->woven_count; i++)
        if (share_can_send(s_game, i))
            s_list[s_list_n++] = i;
    s_stage = ST_PICK;
    s_sel = 0;
    s_top = 0;
    audio_play(SFX_CLICK);
}

static void pick_move(int delta)
{
    if (s_list_n == 0)
        return;
    s_sel = (s_sel + s_list_n + delta) % s_list_n;
    if (s_sel < s_top)
        s_top = s_sel;
    if (s_sel >= s_top + L_ROWS)
        s_top = s_sel - L_ROWS + 1;
    audio_play(SFX_CLICK);
}

static void load_sprite(int index, uint32_t* px)
{
    char path[256];
    if (!save_sprite_path(path, sizeof(path), s_save_path, index) || !save_read_sprite(path, px))
        sprite_placeholder(px, index);
}

// The file name: the element's name with only letters, digits, '-' and '_' kept.
static void file_name(char* out, size_t cap, const char* name)
{
    size_t n = 0;
    for (const char* c = name; *c && n + 5 < cap; c++) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' ||
            *c == '_')
            out[n++] = *c;
        else if (*c == ' ' && n > 0 && out[n - 1] != '_')
            out[n++] = '_';
    }
    if (n == 0)
        n = (size_t)snprintf(out, cap, "element");
    snprintf(out + n, cap - n, ".png");
}

// Shows the code on the top screen: one texel per module, quiet zone included.
static void qr_texture(void){}
// True once the QR code is made (and counted).
static bool send_selected(void)
{
    int index = s_list[s_sel];
    const WovenDef* d = &s_game->woven[index];
    static uint8_t code[SHARE_MAX_BYTES];
    size_t len;
    load_sprite(index, s_px);
    SharePack p = share_pack(s_game, index, s_px, code, sizeof(code), &len);
    if (p == SHARE_PACK_TOO_MANY_COLORS) {
        message("Its picture has too many colours to share.");
        audio_play(SFX_FIZZLE);
        s_stage = ST_PICK;
        return false;
    }
    if (p != SHARE_PACK_OK || !share_qr_make(code, len, &s_qr)) {
        message("%s can't be shared.", d->name);
        audio_play(SFX_FIZZLE);
        s_stage = ST_PICK;
        return false;
    }
    qr_texture();

    char dir[240], name[40], path[300];
    snprintf(dir, sizeof(dir), tr("%s/Shared"), s_dir);
    mkdir(dir, 0777);
    file_name(name, sizeof(name), d->name);
    snprintf(path, sizeof(path), tr("%s/%s"), dir, name);
    const char* shown = strncmp(path, "sdmc:", 5) == 0 ? path + 5 : path;
    if (share_png_write(path, &s_qr, s_px, d->name, d->by)) {
        snprintf(s_file, sizeof(s_file), tr("%s"), shown);
        audio_play(SFX_EARN);
    } else {
        snprintf(s_file, sizeof(s_file), "Could not save it to the SD card.");
        audio_play(SFX_FIZZLE);
    }
    s_sent = index;
    s_stage = ST_SENT;
    s_game->places.shared++;
    return true;
}

// --- Receive: camera and QR reader ------------------------------------------------------------
static void camera_stop(void){}
static void camera_poll(void){}
extern bool choose_qr(u8*,size_t,size_t*);
static void found_code(void);
static void open_scan(void){
 s_last_bad[0]=0;
 if(choose_qr(s_found_buf,sizeof s_found_buf,&s_found_len))found_code();
 else message("No QR code read. Choose a clear picture.");
}
static void found_code(void)
{
    static uint8_t code[SHARE_MAX_BYTES];
    size_t len = s_found_len;
    memcpy(code, s_found_buf, len);
    __sync_synchronize();
    s_found = false;

    char key[16];
    snprintf(key, sizeof(key), tr("%08lx%zu"), (unsigned long)save_crc32(code, len), len);
    bool repeat = strcmp(key, s_last_bad) == 0;
    const char* why = NULL;
    switch (share_unpack(code, len, &s_in)) {
    case SHARE_READ_OK:         break;
    case SHARE_READ_NOT_OURS:   why = "That isn't an Aetherium element code."; break;
    case SHARE_READ_NEWER:      why = "That code needs a newer version of Aetherium."; break;
    case SHARE_READ_UNKNOWN:    why = "That element needs a different version of Aetherium."; break;
    default:                    why = "That code is damaged. Try again."; break;
    }
    if (!why) {
        switch (share_import_check(s_game, &s_in)) {
        case WEAVE_OK:
            break;
        case WEAVE_HAS_RESULT: {
            ElementId w = game_woven_for(s_game, s_in.a, s_in.b);
            if (w != ELEMENT_NONE && strcmp(game_element_name(s_game, w), s_in.name) == 0)
                why = "You already have this element.";
            else
                why = "Its two ingredients already make something.";
            break;
        }
        case WEAVE_NAME_TAKEN: why = "An element with that name already exists."; break;
        case WEAVE_FULL:       why = "You can't hold any more woven elements."; break;
        default:               why = "That code is damaged. Try again."; break;
        }
    }
    if (why) {
        if (!repeat) {
            message("%s", why);
            audio_play(SFX_FIZZLE);
            snprintf(s_last_bad, sizeof(s_last_bad), tr("%s"), key);
        } else {
            s_msg_t = 4.0f;  // still in view: keep the message up
        }
        return;
    }
    // Preview it in the next free woven slot (the one it will take).
    gfx_woven_set(s_game->woven_count, s_in.px);
    camera_stop();
    s_stage = ST_RECV_CONFIRM;
    s_sel = 1;
    audio_play(SFX_DISCOVER);
}

static ShareEvent add_received(void)
{
    ElementId e = share_import(s_game, &s_in);
    if (e == ELEMENT_NONE) {
        message("It couldn't be added.");
        audio_play(SFX_FIZZLE);
        go_home(1);
        return SHARE_NONE;
    }
    s_imported = e;
    s_game->places.scryed++;
    memcpy(s_px, s_in.px, sizeof(s_px));
    message("%s joined your collection!", s_in.name);
    go_home(1);
    return SHARE_IMPORTED;
}

ElementId share_imported(void)
{
    return s_imported;
}

const uint32_t* share_imported_pixels(void)
{
    return s_px;
}

// --- Input ------------------------------------------------------------------------------------------
static ShareEvent home_choose(int i)
{
    ui_press(ID(C_SEND + i));
    if (i == 0) {
        open_pick();
    } else if (i == 1) {
        open_scan();
    } else {
        return close_flow();
    }
    return SHARE_NONE;
}

static ShareEvent home_input(u32 down)
{
    if (down & (KEY_DUP | KEY_CPAD_UP)) {
        s_sel = (s_sel + 2) % 3;
        audio_play(SFX_CLICK);
    }
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) {
        s_sel = (s_sel + 1) % 3;
        audio_play(SFX_CLICK);
    }
    if (down & KEY_A)
        return home_choose(s_sel);
    if (down & (KEY_B | KEY_START))
        return close_flow();
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        for (int i = 0; i < 3; i++)
            if (hit(&t, D_BTN_X, HOME_BTN_Y(i), D_BTN_W, 26)) {
                s_sel = i;
                return home_choose(i);
            }
    }
    return SHARE_NONE;
}

static void pick_share(void)
{
    if (s_list_n == 0)
        return;
    ui_press(ID(C_PICK_SHARE));
    audio_play(SFX_CLICK);
    s_stage = ST_SEND_CONFIRM;
    s_msg_t = 0;
}

static ShareEvent pick_input(u32 down)
{
    if (down & (KEY_DUP | KEY_CPAD_UP))
        pick_move(-1);
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN))
        pick_move(+1);
    if (down & KEY_A)
        pick_share();
    if (down & KEY_B) {
        audio_play(SFX_CLICK);
        go_home(0);
    }
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (hit(&t, L_X, FOOT_Y, FOOT_W, FOOT_H)) {
            ui_press(ID(C_PICK_BACK));
            audio_play(SFX_CLICK);
            go_home(0);
        } else if (hit(&t, BOTTOM_W - L_X - FOOT_W, FOOT_Y, FOOT_W, FOOT_H)) {
            pick_share();
        } else {
            for (int r = 0; r < L_ROWS && s_top + r < s_list_n; r++)
                if (hit(&t, L_X, L_Y + r * L_ROW_H, L_W, L_ROW_H - 2)) {
                    if (s_sel == s_top + r) {
                        pick_share();  // a second tap shares it
                    } else {
                        s_sel = s_top + r;
                        audio_play(SFX_CLICK);
                    }
                }
        }
    }
    return SHARE_NONE;
}

// Yes/no dialogs: s_sel 0 = no, 1 = yes. Returns -1 (nothing), 0 or 1.
static int question_input(u32 down)
{
    if (down & (KEY_DLEFT | KEY_DRIGHT | KEY_CPAD_LEFT | KEY_CPAD_RIGHT)) {
        s_sel = !s_sel;
        audio_play(SFX_CLICK);
    }
    int choice = -1;
    if (down & KEY_A)
        choice = s_sel;
    if (down & KEY_B)
        choice = 0;
    if (down & KEY_TOUCH) {
        touchPosition t;
        hidTouchRead(&t);
        if (hit(&t, Q_NO_X, Q_BTN_Y, Q_BTN_W, 26))
            choice = 0;
        else if (hit(&t, Q_YES_X, Q_BTN_Y, Q_BTN_W, 26))
            choice = 1;
    }
    if (choice >= 0) {
        ui_press(ID(choice ? C_YES : C_NO));
        audio_play(SFX_CLICK);
    }
    return choice;
}

ShareEvent share_input(u32 down, u32 held, u32 up)
{
    (void)held;
    (void)up;
    switch (s_stage) {
    case ST_HOME:
        return home_input(down);
    case ST_PICK:
        return pick_input(down);
    case ST_SEND_CONFIRM: {
        int c = question_input(down);
        if (c == 1 && send_selected())
            return SHARE_SENT;
        if (c == 0)
            s_stage = ST_PICK;
        break;
    }
    case ST_SENT: {
        bool tap = false;
        if (down & KEY_TOUCH) {
            touchPosition t;
            hidTouchRead(&t);
            tap = hit(&t, D_BTN_X, D_Y + D_H - 40, D_BTN_W, 26);
        }
        if (tap || (down & (KEY_A | KEY_B))) {
            ui_press(ID(C_DONE));
            audio_play(SFX_CLICK);
            s_stage = ST_PICK;
        }
        break;
    }
    case ST_SCAN: {
        bool tap = false;
        if (down & KEY_TOUCH) {
            touchPosition t;
            hidTouchRead(&t);
            tap = hit(&t, D_BTN_X, D_Y + D_H - 40, D_BTN_W, 26);
        }
        if (tap || (down & KEY_B)) {
            ui_press(ID(C_SCAN_CANCEL));
            audio_play(SFX_CLICK);
            go_home(1);
        }
        break;
    }
    case ST_RECV_CONFIRM: {
        int c = question_input(down);
        if (c == 1)
            return add_received();
        if (c == 0)
            go_home(1);
        break;
    }
    default:
        break;
    }
    return SHARE_NONE;
}

ShareEvent share_update(float dt)
{
    if (s_stage == ST_CLOSED)
        return SHARE_NONE;
    s_t += dt;
    if (s_msg_t > 0)
        s_msg_t -= dt;
    if (s_stage == ST_SCAN) {
        camera_poll();
        if (s_found)
            found_code();
    }
    return SHARE_NONE;
}

// --- Drawing: top screen ----------------------------------------------------------------------------
// An element card: picture, name, category, recipe, description and creator ("" = not known).
static void element_card(ElementId icon, const char* heading, const char* name, int category, ElementId a,
                         ElementId b, const char* desc, const char* by)
{
    ui_card(TOP_CARD_X, TOP_CARD_Y, TOP_CARD_W, TOP_CARD_H, 0);
    float icx = 72, icy = 122;
    gfx_text(200, 44, 13, T_AETHER_INK, TEXT_CENTER, "%s", heading);
    gfx_circle(icx, icy, 44, T_AETHER_GLOW_A((u8)(70 + 40 * ui_pulse(2.5f))));
    ui_icon_disc(icx, icy);
    gfx_icon_centered(icon, icx, icy, 2.0f);
    float x = 124;
    gfx_text(x, 62, 24, T_INK, TEXT_LEFT, "%s", name);
    ui_chip(x, 94, category);
    gfx_text(x, 114, 13, T_INK_RED, TEXT_LEFT, "%s + %s", pair_name(a), pair_name(b));
    gfx_text_wrap(x, 136, 13, T_INK, 244, desc);
    gfx_text(x, 186, 12, T_AETHER_INK, TEXT_LEFT, "Woven by %s", by[0] ? by : "a friend");
}

static void draw_qr_top(void)
{
    int side = s_qr.size + 8;
    int scale = (SCREEN_H - 8) / side;
    if (scale < 1)
        scale = 1;
    float px = (float)side * scale;
    float x = (TOP_W - px) / 2, y = (SCREEN_H - px) / 2;
    gfx_rect(x - 3, y - 3, px + 6, px + 6, T_BRASS_DARK);
    gfx_rect(x - 1, y - 1, px + 2, px + 2, T_QR_PAPER);
gfx_rect(x,y,px,px,0xffffffff);
 for(int j=0;j<side;j++) for(int i=0;i<side;i++) if(share_qr_dark(&s_qr,i-4,j-4)) gfx_rect(x+i*scale,y+j*scale,scale,scale,0xff000000);
    // the element beside its code
    const WovenDef* d = &s_game->woven[s_sent];
    float lx = x / 2;
    gfx_circle(lx, 104, 22, T_AETHER_GLOW_A(90));
    gfx_icon_centered(woven_id(s_sent), lx, 104, 1.0f);
    ui_text_shadow(lx, 132, 12, T_CREAM, TEXT_CENTER, "%s", d->name);
    ui_text_shadow(lx, 148, 11, T_CREAM_DIM, TEXT_CENTER, "by %s", d->by[0] ? d->by : "a friend");
    ui_text_shadow((TOP_W + x + px) / 2, 98, 11, T_CREAM_DIM, TEXT_CENTER, "Scan with");
    ui_text_shadow((TOP_W + x + px) / 2, 112, 11, T_CREAM_DIM, TEXT_CENTER, "Receive");
}

static void draw_camera_top(void){}
void share_draw_top(void)
{
    switch (s_stage) {
    case ST_SENT:
        ui_desk();
        draw_qr_top();
        return;
    case ST_SCAN:
        draw_camera_top();
        return;
    default:
        break;
    }
    // The Scrying Pool is a place of its own: its name on the ribbon, as the Mystic's Shack has.
    ui_desk();
    char note[96];
    snprintf(note, sizeof(note), tr("%d woven"), s_game->woven_count);
    ui_header("SCRYING POOL", note, (float)s_game->woven_count / WOVEN_MAX);
    ui_aether(LAYOUT_AETHER_X, LAYOUT_RIBBON_Y + 2, s_game->aether, 0, 0, 0);
    if ((s_stage == ST_PICK || s_stage == ST_SEND_CONFIRM) && s_list_n > 0) {
        int i = s_list[s_sel];
        const WovenDef* d = &s_game->woven[i];
        element_card(woven_id(i), "SEND AN ELEMENT", d->name, d->category, d->a, d->b, d->desc, d->by);
        ui_text_shadow(200, TOP_FOOTER_Y + 1, 11, T_CREAM_DIM, TEXT_CENTER, "%s",
                       "Up/Down: choose   A: share   B: back");
    } else if (s_stage == ST_RECV_CONFIRM) {
        element_card(woven_id(s_game->woven_count), "AN ELEMENT FROM A FRIEND", s_in.name, s_in.category, s_in.a,
                     s_in.b, s_in.desc, s_in.by);
    } else {
        ui_card(TOP_CARD_X, TOP_CARD_Y, TOP_CARD_W, TOP_CARD_H, 0);
        gfx_text(200, 46, 13, T_AETHER_INK, TEXT_CENTER, "THE SCRYING POOL");
        gfx_text_wrap(40, 74, 13, T_INK, 320,
                      "Send: turn one of your woven elements into a QR code. It is saved in the app "
                      "and shown on this screen.");
        gfx_text_wrap(40, 122, 13, T_INK, 320,
                      "Receive: choose a picture of a friend's QR code to add their element to "
                      "your collection.");
        gfx_text_wrap(40, 170, 12, T_INK_DIM, 320,
                      "Only elements woven from two of the game's own elements can be shared.");
    }
}

// --- Drawing: bottom screen -------------------------------------------------------------------------
static void draw_message(float y)
{
    if (s_msg_t <= 0)
        return;
    float a = s_msg_t < 0.5f ? s_msg_t / 0.5f : 1;
    ui_text_shadow(BOTTOM_W / 2, y, 12, T_GLOW_A((u8)(255 * a)), TEXT_CENTER, "%s", s_msg);
}

static void draw_home(void)
{
    ui_mat();
    ui_dialog(D_X, D_Y, D_W, D_H);
    float cx = D_X + D_W / 2;
    gfx_text(cx, D_Y + 20, 13, T_INK_RED, TEXT_CENTER, "THE SCRYING POOL");
    gfx_text(cx, D_Y + 44, 12, T_INK, TEXT_CENTER, "Trade woven elements by QR code.");
    static const char* labels[3] = { "Send an element", "Receive an element", "Back" };
    for (int i = 0; i < 3; i++)
        ui_button(ID(C_SEND + i), D_BTN_X, HOME_BTN_Y(i), D_BTN_W, 26, labels[i], 14,
                  (s_sel == i ? UI_FOCUS : 0) | (i < 2 ? UI_ACCENT : 0));
    draw_message(D_Y + D_H + 8);
}

static void draw_pick(void)
{
    ui_mat();
    ui_ribbon(0, 0, BOTTOM_W, 24, "SEND AN ELEMENT", "");
    if (s_list_n == 0) {
        ui_card(L_X, L_Y + 20, L_W + 16, 110, UI_ON_FELT);
        gfx_text_wrap(L_X + 16, L_Y + 36, 13, T_INK, L_W - 16,
                      "Nothing to share yet. Weave an element from two of the game's own elements, "
                      "then come back to send it.");
    }
    for (int r = 0; r < L_ROWS && s_top + r < s_list_n; r++) {
        int k = s_top + r;
        int i = s_list[k];
        float y = L_Y + r * L_ROW_H;
        bool sel = k == s_sel;
        ui_card(L_X, y, L_W, L_ROW_H - 4, UI_ON_FELT | (sel ? UI_FOCUS : 0));
        gfx_icon_centered(woven_id(i), L_X + 22, y + (L_ROW_H - 4) / 2, 0.75f);
        gfx_text(L_X + 44, y + 8, 14, sel ? T_INK_RED : T_INK, TEXT_LEFT, "%s", s_game->woven[i].name);
        gfx_text(L_X + L_W - 10, y + 10, 11, T_INK_DIM, TEXT_RIGHT, "%s + %s", pair_name(s_game->woven[i].a),
                 pair_name(s_game->woven[i].b));
    }
    if (s_list_n > L_ROWS)
        ui_scrollbar(BOTTOM_W - 12, L_Y, L_ROWS * L_ROW_H - 4, (float)s_top / (float)(s_list_n - L_ROWS),
                     (float)L_ROWS / (float)s_list_n);
    ui_button(ID(C_PICK_BACK), L_X, FOOT_Y, FOOT_W, FOOT_H, "Back", 13, 0);
    ui_button(ID(C_PICK_SHARE), BOTTOM_W - L_X - FOOT_W, FOOT_Y, FOOT_W, FOOT_H, "Share", 13,
              s_list_n ? UI_ACCENT : UI_DISABLED);
    draw_message(FOOT_Y - 18);
}

static void draw_question(const char* title, const char* line1, const char* line2, const char* yes)
{
    ui_scrim(BOTTOM_W, SCREEN_H);
    ui_dialog(D_X, D_Y, D_W, D_H);
    float cx = D_X + D_W / 2;
    gfx_text(cx, D_Y + 24, 13, T_INK_RED, TEXT_CENTER, "%s", title);
    gfx_text(cx, D_Y + 56, 12, T_INK, TEXT_CENTER, "%s", line1);
    gfx_text(cx, D_Y + 74, 12, T_INK, TEXT_CENTER, "%s", line2);
    ui_button(ID(C_NO), Q_NO_X, Q_BTN_Y, Q_BTN_W, 26, "Cancel", 13, s_sel == 0 ? UI_FOCUS : 0);
    ui_button(ID(C_YES), Q_YES_X, Q_BTN_Y, Q_BTN_W, 26, yes, 13, UI_ACCENT | (s_sel == 1 ? UI_FOCUS : 0));
}

static void draw_one_button_dialog(int id, const char* title, const char* text, const char* label)
{
    ui_mat();
    ui_dialog(D_X, D_Y, D_W, D_H);
    float cx = D_X + D_W / 2;
    gfx_text(cx, D_Y + 22, 13, T_INK_RED, TEXT_CENTER, "%s", title);
    gfx_text_wrap(D_X + 20, D_Y + 48, 12, T_INK, D_W - 40, text);
    ui_button(ID(id), D_BTN_X, D_Y + D_H - 40, D_BTN_W, 26, label, 14, UI_FOCUS);
}

void share_draw_bottom(void)
{
    char text[400];
    switch (s_stage) {
    case ST_HOME:
        draw_home();
        break;
    case ST_PICK:
        draw_pick();
        break;
    case ST_SEND_CONFIRM: {
        draw_pick();
        char line[64*3];
        snprintf(line, sizeof(line), tr("Share %s?"), s_game->woven[s_list[s_sel]].name);
        draw_question(line, "Its QR code will be saved to", "the SD card and shown above.", "Share");
        break;
    }
    case ST_SENT:
        snprintf(text, sizeof(text), tr("%s\n\nTake a screenshot and send it to a friend."),
                 s_file);
        draw_one_button_dialog(C_DONE, "QR CODE SAVED", text, "Done");
        break;
    case ST_SCAN:
        draw_one_button_dialog(C_SCAN_CANCEL, "RECEIVE AN ELEMENT",
                               "Point the outer camera at an element's QR code, on paper or another "
                               "screen. Hold it steady and fill the frame.",
                               "Cancel");
        draw_message(D_Y + D_H + 8);
        break;
    case ST_RECV_CONFIRM: {
        ui_mat();
        char line[64*3];
        snprintf(line, sizeof(line), tr("Add %s?"), s_in.name);
        draw_question(line, "It will join your collection,", "along with its recipe.", "Add");
        break;
    }
    default:
        break;
    }
}
