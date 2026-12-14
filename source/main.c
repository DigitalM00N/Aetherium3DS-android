#include "lang.h"
#include "playcoin.h"
// Aetherium3DS - main loop.
// Starts on the title screen (title.c), then fades into the game.
// Top screen: progress, discoveries and hints (ui_top.c).
// Bottom screen: workspace + tray, played by touch (play.c).
// Palette page: both screens (palpage.c). START menu: menu.c. The Scrying Pool (sharing): share_ui.c.
// Guestbook: guestbook.c. Info page: info.c. Mystic's Shack: shack.c, playcoin*.c. First-game tutorial tips: tutorial.c, tutorial_ui.c.
// Progress is saved to the SD card (save.c) on every new discovery or recipe,
// when a hint is used, WS_SAVE_DELAY seconds after the workspace changes, and
// when the app is suspended or closed. Settings changes are saved when the menu closes.
// The look comes from theme.h and the components in ui.c.
// Sounds and music: audio.c (ndsp); the game runs silently if the DSP is unavailable.
// Visitors: visit.c decides who comes and what counts; visitor_ui.c shows them on the workspace.
// The Battlefield: battle.c (the rules), battle_ui.c and spell_fx.c (its top screen); its bottom
// screen is the workbench in spell mode.
#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>

#include "audio.h"
#include "battle.h"
#include "battle_ui.h"
#include "game.h"
#include "gfx.h"
#include "hints.h"
#include "menu.h"
#include "palette.h"
#include "palpage.h"
#include "play.h"
#include "save.h"
#include "player.h"
#include "share_ui.h"
#include "guestbook.h"
#include "map.h"
#include "market.h"
#include "market_ui.h"
#include "places.h"
#include "reveal.h"
#include "shack.h"
#include "hwtest_glue.h"
#include "info.h"
#include "sprite.h"
#include "theme.h"
#include "title.h"
#include "tutorial.h"
#include "tutorial_ui.h"
#include "ui.h"
#include "ui_top.h"
#include "visit.h"
#include "visitor_ui.h"
#include "weave.h"

#define FRAME_DT      (1.0f / 60.0f)
#define WS_SAVE_DELAY 20.0f
#ifdef HWTEST
#define SAVE_PATH     HWT_SAVE_DIR "/save.dat"  // test builds keep their own save
#else
#define SAVE_PATH "./save.dat"
#endif
#define FADE_TIME     0.35f
#define VISITOR_TIP_DELAY 3.0f  // the visitor tip waits for them to walk in

typedef enum { SCENE_TITLE, SCENE_GAME } Scene;

static GameState s_game;
static HintState s_hints;
static Settings s_settings;
static Palette s_palette;
static bool s_palette_dirty;
static VisitState s_visit;
static MarketState s_market;
static bool s_market_dirty;     // the Market changed (a sale or new demand): save
static bool s_visit_dirty;        // a visitor came, was helped or was sent away
static SaveData s_save;          // scratch for loading/saving (too big for the stack)
static int s_saved_count = -1;   // discoveries in the last successful save
static int s_saved_recipes = -1; // found recipes in the last successful save
static int s_saved_woven = -1;   // woven elements in the last successful save
static int s_seen_count;         // discoveries the hint system has seen
static bool s_ws_dirty;
static bool s_hints_dirty;
static bool s_settings_dirty;
static float s_since_save;
static bool s_save_warned;

static bool s_had_save;
static Scene s_scene = SCENE_TITLE;
static TutorialState s_tut;
static bool s_tut_dirty;
static bool s_from_map;         // the place open now was entered from the Map: Close goes back there
static int s_places_seen = -1;  // places open on the Map, as bits (-1: not counted yet)
static int s_fizzles;            // failed combinations since the game was started or loaded
static float s_visitor_t = -1;   // seconds since a visitor arrived (for the tutorial), or -1
static BattleState s_battle;
static bool s_battle_dirty;      // a spell, a beaten or a new creature: save
static u32 s_battle_rng;         // creatures and their rewards
static ElementId s_spell_a = ELEMENT_NONE, s_spell_b;  // the spell on its way, if any
static float s_fade;        // 0 = clear .. 1 = black
static int s_fade_dir;      // +1 fading out to the game, -1 fading in, 0 idle

// --- Saving --------------------------------------------------------------------------
static void save_now(void)
{
    s_save.game = s_game;
    s_save.hints = s_hints;
    s_save.settings = s_settings;
    s_save.palette = s_palette;
    s_save.visit = s_visit;
    s_save.tutorial = s_tut;
    s_save.market = s_market;
    s_save.battle = s_battle;
    play_snapshot_workspace(&s_save.ws);
    if (save_write_file(SAVE_PATH, &s_save)) {
        s_saved_count = s_game.count;
        s_saved_recipes = s_game.recipes_found;
        s_saved_woven = s_game.woven_count;
        s_ws_dirty = false;
        s_hints_dirty = false;
        s_settings_dirty = false;
        s_palette_dirty = false;
        s_visit_dirty = false;
        s_tut_dirty = false;
        s_market_dirty = false;
        s_battle_dirty = false;
        s_save_warned = false;
    } else if (!s_save_warned) {
        ui_top_toast("Could not save to the SD card.");
        s_save_warned = true;
    }
    s_since_save = 0;
}

static bool progress_unsaved(void)
{
    return s_game.count != s_saved_count || s_game.recipes_found != s_saved_recipes ||
           s_game.woven_count != s_saved_woven || s_hints_dirty || s_visit_dirty || s_tut_dirty || s_market_dirty ||
           s_battle_dirty || (s_palette_dirty && !palpage_is_open()) ||
           (s_settings_dirty && !menu_is_open());
}

static void save_if_needed(void)
{
    s_ws_dirty |= play_take_dirty();
    if (progress_unsaved() || s_ws_dirty || s_settings_dirty || s_since_save > 0)  // time counts towards hints too
        save_now();
}


// --- Game lifecycle ---------------------------------------------------------------------
// Puts woven element i's sprite (from the SD card, or a stand-in gem) into the icon texture.
static void load_woven_sprite(int i)
{
    static uint32_t px[SPRITE_PIXELS];
    char path[256];
    if (!save_sprite_path(path, sizeof(path), SAVE_PATH, i) || !save_read_sprite(path, px))
        sprite_placeholder(px, i);
    gfx_woven_set(i, px);
}

static void init_screens(const Workspace* ws)
{
    for (int i = 0; i < s_game.woven_count; i++)
        load_woven_sprite(i);
    play_init(&s_game, ws, &s_hints, &s_palette);
    visitor_ui_init(&s_visit, &s_game);
    palpage_init(&s_game, &s_palette);
    ui_top_init(&s_game, &s_hints);
    tutorial_ui_init(&s_tut);
    reveal_init(&s_game, &s_visit, &s_market);
    map_set_battle(&s_battle);
    s_seen_count = s_game.count;
    s_battle_rng = (u32)osGetTime() | 1;
    s_spell_a = ELEMENT_NONE;
    battle_ui_close();
    play_set_spell_mode(false);
    s_fizzles = 0;
    s_visitor_t = -1;
    s_places_seen = -1;  // places open now are not news
}

static void start_game(void)
{
    SaveStatus status = save_read_file(SAVE_PATH, &s_save);
    s_had_save = status == SAVE_OK;
    s_settings = s_save.settings;  // defaults unless loaded
    audio_set_volumes(s_settings.music_vol, s_settings.sfx_vol);
    gfx_set_icon_outline(s_settings.white_outline);
    if (status == SAVE_OK) {
        s_game = s_save.game;
        s_hints = s_save.hints;
        s_palette = s_save.palette;
        s_visit = s_save.visit;
        s_visit.rng = (u32)osGetTime() | 1;
        s_tut = s_save.tutorial;
        s_market = s_save.market;
        s_battle = s_save.battle;
        tutorial_loaded(&s_tut, s_game.count);
        init_screens(&s_save.ws);
        ui_top_show_latest(s_game.order[s_game.count - 1]);
        ui_top_toast("Welcome back! %d of %d elements discovered.", s_game.count, ELEMENT_COUNT);
        s_saved_count = s_game.count;
        s_saved_recipes = s_game.recipes_found;
        s_saved_woven = s_game.woven_count;
        return;
    }
    game_new(&s_game);
    hints_new(&s_hints);
    palette_default(&s_palette, &s_game);
    s_visit.rng = (u32)osGetTime() | 1;
    visit_new(&s_visit);
    tutorial_new(&s_tut);
    market_new(&s_market);
    battle_new(&s_battle);
    init_screens(NULL);
    s_saved_count = -1;  // write the first save straight away
    if (status == SAVE_CORRUPT)
        ui_top_toast("Save damaged: new game started (old file kept as .bak).");
}

static void new_game(void)
{
    game_new(&s_game);
    hints_new(&s_hints);
    palette_default(&s_palette, &s_game);
    visit_new(&s_visit);
    tutorial_new(&s_tut);
    market_new(&s_market);
    battle_new(&s_battle);
    init_screens(NULL);
    save_now();
    ui_top_toast("A fresh start. Good luck!");
}

// --- Hints -------------------------------------------------------------------------------
static void use_hint(void)
{
    bool bought = false;
    if (hints_for_sale(&s_hints, &s_game) && s_game.aether >= AETHER_HINT_COST) {
        game_add_aether(&s_game, -AETHER_HINT_COST);
        s_hints.banked++;
        bought = true;
    }
    HintResult r = hints_use(&s_hints, &s_game);
    ElementId a, b;
    switch (r) {
    case HINT_NEW:
    case HINT_UPGRADED:
    case HINT_REPEAT:
        audio_play(SFX_HINT);
        if (hints_recipe(&s_hints, &s_game, &a, &b))
            ui_top_show_hint(s_hints.target, a, s_hints.level >= 2 ? b : ELEMENT_NONE);
        if (r == HINT_REPEAT && s_hints.level == 1)
            ui_top_toast("To see the rest, buy a hint for %d Aether.", AETHER_HINT_COST);
        if (bought)
            ui_top_toast("Bought a hint for %d Aether.", AETHER_HINT_COST);
        if (r != HINT_REPEAT)
            s_hints_dirty = true;
        break;
    case HINT_EMPTY:
        audio_play(SFX_FIZZLE);
        ui_top_toast("No hints left. A hint costs %d Aether.", AETHER_HINT_COST);
        break;
    case HINT_ALL_FOUND:
        audio_play(SFX_FIZZLE);
        ui_top_toast("There is nothing new to make right now.");
        break;
    }
}

// After a discovery: drop the active hint if that was its target, and sell it to the Market
// if it was in demand there.
static void track_discoveries(void)
{
    if (s_game.count == s_seen_count)
        return;
    if (place_unlocked(&s_game, PLACE_MARKET))
        for (int i = s_seen_count; i < s_game.count; i++) {
            ElementId e = s_game.order[i];
            int pay = market_sell(&s_market, &s_game, e);
            if (pay > 0) {
                audio_play(SFX_EARN);
                ui_top_toast("Sold to the Market: %s! +%d Aether.", element_name(e), pay);
                s_market_dirty = true;
            }
        }
    s_seen_count = s_game.count;
    hints_validate(&s_hints, &s_game);
}

// The Market's demand changes at midnight (only once it's open). After track_discoveries, so a
// discovery is sold before the Market would mark it sold unpaid.
static void update_market(void)
{
    if (place_unlocked(&s_game, PLACE_MARKET) && market_update(&s_market, &s_game, market_today()))
        s_market_dirty = true;  // save the new demand
}

// --- Weaving --------------------------------------------------------------------------------
// A pair made nothing: offer to weave something new, if the player can and wants to.
static void offer_weave(void)
{
    WeaveRequest r;
    if (!play_take_weave_request(&r) || weave_is_open())
        return;
    if (!s_settings.weave_prompt || !game_can_weave(&s_game, r.a, r.b))
        return;
    weave_open(&s_game, &r);
}

// Something is over the workbench (a page, a place, a dialog, a fade).
static bool screen_covered(void)
{
    return battle_ui_ghost_active() || weave_is_open() || share_is_open() || guestbook_is_open() || info_is_open() || shack_is_open() ||
           market_ui_is_open() || map_is_open() || menu_is_open() || palpage_is_open() || s_fade_dir != 0 ||
           reveal_active();
}

// The tutorial: what the game looks like now, and whether a dialog may open.
static void update_tutorial(void)
{
    s_fizzles += play_take_fizzles();
    if (s_visitor_t >= 0)
        s_visitor_t += FRAME_DT;
    TutorialFacts f = {
        .discoveries = s_game.count,
        .ws_items = play_ws_count(),
        .fizzles = s_fizzles,
        .visitor_here = s_visitor_t >= VISITOR_TIP_DELAY && !battle_ui_is_open(),  // they wait
        .places = places_unlocked(&s_game),
        .pool_open = place_unlocked(&s_game, PLACE_POOL),
    };
    s_tut_dirty |= tutorial_ui_update(FRAME_DT, &f, screen_covered(), play_busy());
}

// A place's fog lifting (the Battlefield at 50 discoveries): it waits for a quiet workbench.
static void update_reveal(void)
{
    bool quiet = !screen_covered() && !battle_ui_is_open() && !play_busy() && !tutorial_ui_blocking();
    if (reveal_update(FRAME_DT, quiet) == REVEAL_EV_SAVE)
        save_now();
}

static void on_weave_event(WeaveEvent ev)
{
    ElementId e = weave_result();
    const WeaveRequest* r = weave_request();
    switch (ev) {
    case WEAVE_CREATED: {  // keep the picture and the element, then let the animation play
        char path[256];
        if (!save_sprite_path(path, sizeof(path), SAVE_PATH, woven_index(e)) ||
            !save_write_sprite(path, weave_pixels()))
            ui_top_toast("Could not save the picture to the SD card.");
        play_apply_weave(r, e);
        save_now();
        break;
    }
    case WEAVE_REVEALED:
        play_reveal_weave();
        ui_top_on_woven(e, r->a, r->b);
        s_palette_dirty = true;
        break;
    default:
        break;
    }
}

// --- The Scrying Pool (sharing) ----------------------------------------------------------------
static void on_share_event(ShareEvent ev)
{
    if (ev == SHARE_CLOSED && s_from_map) {  // back to the Map, where the Pool was entered
        s_from_map = false;
        map_open(&s_game, &s_visit, &s_market, PLACE_POOL);
    }
    if (ev == SHARE_SENT)
        save_now();  // places.shared counted one more
    if (ev != SHARE_IMPORTED)
        return;
    // a friend's element joined the game: keep its picture and save
    ElementId e = share_imported();
    char path[256];
    if (!save_sprite_path(path, sizeof(path), SAVE_PATH, woven_index(e)) ||
        !save_write_sprite(path, share_imported_pixels()))
        ui_top_toast("Could not save the picture to the SD card.");
    gfx_woven_set(woven_index(e), share_imported_pixels());
    s_palette_dirty = true;
    save_now();
    ui_top_show_latest(e);
}

// --- The Battlefield ----------------------------------------------------------------------------
static long long clock_minutes(void)
{
    return (long long)(osGetTime() / 60000);
}

// Energy refills by the clock. Not saved for this: the saved stamp gives the same energy back.
static void update_energy(void)
{
    if (place_unlocked(&s_game, PLACE_BATTLEFIELD))
        battle_tick(&s_battle, clock_minutes());
}

static void open_battlefield(void)
{
    update_energy();
    if (s_battle.creature == CREATURE_NONE || s_battle.hp <= 0) {
        battle_next(&s_battle, &s_game, &s_battle_rng);
        s_battle_dirty = true;
    }
    s_from_map = true;
    play_set_spell_mode(true);
    battle_ui_open(&s_game, &s_battle, !tutorial_scene_seen(&s_tut, SCENE_GHOST));  // Corvin, the first time
}

// The spell on its way has hit: it's cast now (battle.c), and a beaten creature pays.
static void land_spell(void)
{
    if (s_spell_a == ELEMENT_NONE)
        return;
    SpellResult r = battle_cast(&s_battle, &s_game, s_spell_a, s_spell_b);
    s_spell_a = ELEMENT_NONE;
    s_battle_dirty = true;
    ElementId rew[BATTLE_REWARDS_MAX];
    int n = 0;
    audio_play(SFX_HIT);
    if (r.defeated) {
        n = battle_rewards(&s_game, &s_battle_rng, rew);
        int lost = 0;
        for (int i = 0; i < n; i++) {
            ElementId e = rew[i];
            if (!s_game.discovered[e] && game_discover(&s_game, e)) {  // the rare one: new to the player
                palette_on_discover(&s_palette, e);
                s_palette_dirty = true;
                audio_play(SFX_DISCOVER);
                ui_top_toast("A new discovery from the battle: %s!", element_name(e));
            }
            if (!play_gift_element(e))
                lost++;
        }
        if (lost > 0)
            ui_top_toast("The workbench is full: %d of its rewards %s lost.", lost, lost == 1 ? "was" : "were");
        audio_play(SFX_EARN);
    }
    battle_ui_hit(&r, s_battle.max_hp, rew, n);
}

static void leave_battlefield(void)
{
    land_spell();  // one on its way still counts
    play_cancel();
    play_set_spell_mode(false);
    battle_ui_close();
    s_from_map = false;
    if (s_battle.hp <= 0) {  // beaten, and left before the next came: it's waiting
        battle_next(&s_battle, &s_game, &s_battle_rng);
        s_battle_dirty = true;
    }
    audio_play(SFX_CLICK);
    map_open(&s_game, &s_visit, &s_market, PLACE_BATTLEFIELD);
}

// Each frame on the Battlefield: a spell woven on the workbench, and what the top screen says.
static void update_battlefield(void)
{
    if (!battle_ui_is_open())
        return;
    SpellRequest sp;
    if (play_take_spell(&sp)) {
        s_spell_a = sp.a;
        s_spell_b = sp.b;
        battle_ui_cast(sp.a, sp.b);
        audio_play(SFX_SPELL);
    }
    switch (battle_ui_update(FRAME_DT)) {
    case BATTLE_UI_LANDED:
        land_spell();
        break;
    case BATTLE_UI_NEXT:
        battle_next(&s_battle, &s_game, &s_battle_rng);
        s_battle_dirty = true;
        battle_ui_arrive();
        break;
    default:
        break;
    }
    const char* why = NULL;
    bool busy = battle_ui_busy(&why);
    bool ok = !busy && battle_can_cast(&s_battle);
    if (!busy && !ok)
        why = "Not enough energy: a spell takes 5.";
    int shown = s_battle.energy - (s_spell_a != ELEMENT_NONE ? BATTLE_CAST_ENERGY : 0);  // spent as it's cast
    play_spell_status(shown < 0 ? 0 : shown, ok, why);
}

// --- The Map ------------------------------------------------------------------------------------
static void open_map(void)
{
    if (battle_ui_is_open()) {
        leave_battlefield();
        return;
    }
    play_cancel();
    audio_play(SFX_CLICK);
    map_open(&s_game, &s_visit, &s_market, PLACE_AETHERIUM);
}

static void on_map_action(MapAction a)
{
    if (a != MAP_ENTER)
        return;
    switch (map_target()) {
    case PLACE_SHACK: s_from_map = true; update_energy(); shack_open(&s_game, &s_battle); break;
    case PLACE_MARKET: s_from_map = true; market_ui_open(&s_game, &s_market); break;
    case PLACE_POOL:  s_from_map = true; share_open(&s_game, SAVE_PATH); break;
    case PLACE_BATTLEFIELD: open_battlefield(); break;
    default:          break;
    }
}

// A place that has just opened on the Map: say so (not for places open when the game loaded).
static void check_new_places(void)
{
    int bits = 0;
    for (int p = 0; p < PLACE_COUNT; p++)
        if (place_unlocked(&s_game, (PlaceId)p))
            bits |= 1 << p;
    if (s_places_seen >= 0)
        for (int p = 0; p < PLACE_COUNT; p++)
            if ((bits & ~s_places_seen) & (1 << p) && p != PLACE_BATTLEFIELD)  // its reveal says so
                ui_top_toast("A new place on your map: %s!", tr(g_places[p].name));
    s_places_seen = bits;
}

// --- Visitors ----------------------------------------------------------------------------------
static void on_visitor_event(VisitorEvent ev)
{
    switch (ev) {
    case VISITOR_EV_HELPED:
    case VISITOR_EV_HELPED_BEST: {
        int aether = visitor_ui_last_aether();
        if (ev == VISITOR_EV_HELPED_BEST) {
            ui_top_toast("Just what they wanted! +%d Aether.", aether);
        } else {
            ui_top_toast("The %s thanks you! +%d Aether.", visitor_ui_name(), aether);
        }
        s_visit_dirty = true;
        break;
    }
    case VISITOR_EV_ARRIVED:
        if (s_visitor_t < 0)
            s_visitor_t = 0;
        s_visit_dirty = true;
        break;
    case VISITOR_EV_DISMISSED:
        s_visit_dirty = true;
        break;
    default:
        break;
    }
}

// --- Main ----------------------------------------------------------------------------------
#ifdef HWTEST
// What the PC sees in a test build's status
static void hwtest_fields(char* out, size_t n)
{
    snprintf(out, n,
             tr("scene=%s\ndiscovered=%d\naether=%d\nwoven=%d\nmap=%d\nmarket=%d,%d\nreveal=%d,%d\n"
             "battle=%d,%d,%d,%d,%d\n"),
             s_scene == SCENE_TITLE ? "title" : "game", s_game.count, s_game.aether, s_game.woven_count, map_is_open(),
             market_left(&s_market), s_game.places.sold, reveal_phase(), s_game.places.revealed, battle_ui_is_open(),
             s_battle.energy, (int)s_battle.creature, s_battle.hp, s_battle.beaten);
}
#endif

enum {top=0,bottom=1};
void suspend_game(void){ save_if_needed(); }
void launch(void){language_init();gfx_init();
        int coins;
        playcoin_read(&coins);
        elements_bind_woven(s_game.woven, &s_game.woven_count);  // names etc. of woven elements
        audio_init();
        ui_init();
        player_init();
        save_set_owner(player_name());  // elements in older saves were woven on this console
        start_game();
        title_init(&s_game, s_had_save);
        audio_music_start();
 }
bool tick(void){
 bool quit=false;
            u32 down = hidKeysDown(), held = hidKeysHeld(), up = hidKeysUp();
            bool paused = false;
            bool in_game = s_scene == SCENE_GAME;

            if (s_fade_dir > 0) {
                down = held = up = 0;  // no input while fading out
            }
            ui_input(down, held);
            if (!in_game) {
                switch (title_input(down)) {
                case TITLE_START: s_fade_dir = +1; break;
                case TITLE_QUIT:  quit = true; break;
                default:          break;
                }
                title_update(FRAME_DT);
            } else {
                if (reveal_blocking()) {
                    paused = true;
                    reveal_input(down);
                } else if (battle_ui_ghost_active()) {
                    paused = true;
                    if (battle_ui_ghost_input(down)) {  // he's said his piece: once only
                        tutorial_scene_mark(&s_tut, SCENE_GHOST);
                        s_tut_dirty = true;
                    }
                } else if (tutorial_ui_blocking()) {
                    paused = true;
                    s_tut_dirty |= tutorial_ui_input(down);
                } else if (weave_is_open()) {
                    paused = true;
                    on_weave_event(weave_input(down, held, up));
                } else if (share_is_open()) {
                    paused = true;
                    on_share_event(share_input(down, held, up));
                } else if (guestbook_is_open()) {
                    paused = true;
                    guestbook_input(down, held, up);
                } else if (info_is_open()) {
                    paused = true;
                    info_input(down);
                } else if (shack_is_open()) {
                    paused = true;
                    if (shack_input(down, held, up))
                        save_now();  // the Play Coins are already spent: keep the Aether
                    if (!shack_is_open() && s_from_map) {  // back to the Map
                        s_from_map = false;
                        map_open(&s_game, &s_visit, &s_market, PLACE_SHACK);
                    }
                } else if (market_ui_is_open()) {
                    paused = true;
                    MarketUiEvent ev = market_ui_input(down);
                    if (ev == MARKET_UI_REFRESHED)
                        save_now();  // the Aether is spent
                    if (ev == MARKET_UI_CLOSED && s_from_map) {  // back to the Map
                        s_from_map = false;
                        map_open(&s_game, &s_visit, &s_market, PLACE_MARKET);
                    }
                } else if (map_is_open()) {
                    paused = true;
                    on_map_action(map_input(down));
                } else if (menu_is_open()) {
                    paused = true;
                    switch (menu_input(down)) {
                    case MENU_NEW_GAME: new_game(); break;
                    case MENU_QUIT:     quit = true; break;
                    case MENU_GUESTBOOK: guestbook_open(&s_visit, &s_game); break;
                    case MENU_INFO:     info_open(); break;
                    case MENU_SETTINGS:
                        audio_set_volumes(s_settings.music_vol, s_settings.sfx_vol);
                        gfx_set_icon_outline(s_settings.white_outline);
                        audio_play(SFX_CLICK);  // a sample of the new sound volume
                        s_settings_dirty = true;
                        break;
                    default: break;
                    }
                } else if (palpage_is_open()) {
                    ElementId added;
                    switch (palpage_input(down, held, up, &added)) {
                    case PALPAGE_ADD: {  // A: put it on the workspace, stay on the page
                        char msg[64*3];
                        if (play_place_element(added)) {  // else it has said why not
                            snprintf(msg, sizeof(msg), tr("Added %s to the workspace."), element_name(added));
                            palpage_message(msg);
                        }
                        break;
                    }
                    case PALPAGE_PICKUP: {  // the page hides; the workspace carries the drag
                        touchPosition t;
                        hidTouchRead(&t);
                        play_begin_drag(added, t.px, t.py);
                        break;
                    }
                    case PALPAGE_CHANGED: s_palette_dirty = true; break;
                    default:              break;
                    }
                } else if (down & KEY_START) {
                    play_cancel();
                    menu_open(&s_settings);
                } else if ((down & KEY_Y) && !battle_ui_is_open()) {
                    use_hint();
                } else if ((down & KEY_B) && battle_ui_is_open()) {
                    ui_press(UI_ID_MAP);
                    open_map();
                } else if (down & KEY_X) {
                    ui_press(UI_ID_MAP);
                    open_map();
                } else {
                    switch (play_input(down, held, up)) {
                    case PLAY_USE_HINT:  use_hint(); break;
                    case PLAY_OPEN_MAP:  open_map(); break;
                    case PLAY_OPEN_PALETTE: play_cancel(); palpage_open(); break;
                    default:             break;
                    }
                }

                check_new_places();
                update_energy();
                update_battlefield();
                offer_weave();
                on_weave_event(weave_update(FRAME_DT));
                on_share_event(share_update(FRAME_DT));

                // Released (or cancelled) an element picked up on the Palette page: back to the page
                if (palpage_wants_resume() && !play_page_drag_active() && !weave_is_open())
                    palpage_resume();
                s_palette_dirty |= play_take_palette_dirty();

                // Visitors: their clock runs only while the player is on the workspace
                bool on_workspace = !paused && !palpage_is_open() && !battle_ui_is_open();
                visitor_ui_update(FRAME_DT, on_workspace, play_take_combos(), s_settings.visitors);
                on_visitor_event(visitor_ui_take_event());

                play_update(FRAME_DT);
                ui_top_update(FRAME_DT);
                palpage_update(FRAME_DT);
                track_discoveries();
                update_market();
                update_tutorial();
                update_reveal();

                // Autosave
                s_since_save += FRAME_DT;
                s_ws_dirty |= play_take_dirty();
                if (progress_unsaved() || (s_ws_dirty && s_since_save >= WS_SAVE_DELAY))
                    save_now();
            }

            // Fade between the title and the game
            if (s_fade_dir != 0) {
                s_fade += s_fade_dir * FRAME_DT / FADE_TIME;
                if (s_fade >= 1) {
                    s_fade = 1;
                    s_fade_dir = -1;
                    s_scene = SCENE_GAME;
                } else if (s_fade <= 0) {
                    s_fade = 0;
                    s_fade_dir = 0;
                }
            }
            // The black over both screens: the title's fade, or the reveal's on its way to the Map
            float fade = s_fade > reveal_veil() ? s_fade : reveal_veil();
            u32 veil = T_FADE((u8)(255 * fade));
            float shake_x, shake_y;  // the ground shaking (the reveal)
            reveal_shake(&shake_x, &shake_y);
            ui_update(FRAME_DT);


            HWT(hwtShotPoint();)
            gfx_begin_frame();

            C2D_TargetClear(top, T_WOOD_DARK);
            C2D_SceneBegin(top);
            C2D_ViewReset();
            C2D_ViewTranslate(shake_x, shake_y);
            if (s_scene == SCENE_TITLE)
                title_draw_top();
            else if (weave_owns_top())
                weave_draw_top();
            else if (share_is_open())
                share_draw_top();
            else if (guestbook_is_open())
                guestbook_draw_top();
            else if (info_is_open())
                info_draw_top();
            else if (map_is_open())
                map_draw_top();
            else if (shack_is_open())
                shack_draw_top();
            else if (market_ui_is_open())
                market_ui_draw_top();
            else if (palpage_is_open())
                palpage_draw_top();
            else if (battle_ui_is_open())
                battle_ui_draw_top();
            else
                ui_top_draw();
            if (fade > 0)
                gfx_rect(-8, -8, TOP_W + 16, SCREEN_H + 16, veil);

            C2D_TargetClear(bottom, reveal_active() ? T_WOOD_DARK : T_FELT);
            C2D_SceneBegin(bottom);
            C2D_ViewReset();
            C2D_ViewTranslate(shake_x, shake_y);
            if (s_scene == SCENE_TITLE) {
                title_draw_bottom();
            } else if (share_is_open()) {
                share_draw_bottom();
            } else if (guestbook_is_open()) {
                guestbook_draw_bottom();
            } else if (info_is_open()) {
                info_draw_bottom();
            } else if (map_is_open()) {
                map_draw_bottom();
            } else if (shack_is_open()) {
                shack_draw_bottom();
            } else if (market_ui_is_open()) {
                market_ui_draw_bottom();
            } else {
                if (palpage_is_open() && !weave_full_bottom())
                    palpage_draw_bottom();
                else if (!weave_full_bottom())
                    play_draw();
                weave_draw_bottom();
                menu_draw();
                tutorial_ui_draw();
                battle_ui_draw_bottom();
                reveal_draw_bottom();
            }
            if (fade > 0)
                gfx_rect(-8, -8, BOTTOM_W + 16, SCREEN_H + 16, veil);

if(quit) save_if_needed();
return !quit;
}
