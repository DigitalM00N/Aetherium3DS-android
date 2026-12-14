// Places on the Map: see places.h.
#include "places.h"

// Boxes and name spots match BUILDINGS in tools/make_map_art.py.
const PlaceInfo g_places[PLACE_COUNT] = {
    [PLACE_AETHERIUM] = {
        "The Aetherium",
        "Your tower and home: the workbench where elements are combined, the Palette, the "
        "Guestbook and Info.",
        "\"Every wonder began as two small things that touched.\"",
        "",
        25, 54, 57, 91, 53, 152,
    },
    [PLACE_SHACK] = {
        "The Mystic's Shack",
        "You earn 10 Play Coins daily. The Mystic offers 5 Aether "
        "for each coin.",
        "\"Each new day brings a little magic.\"",
        "Make 10 discoveries to find the path to the Shack.",
        213, 43, 40, 37, 233, 88,
    },
    [PLACE_MARKET] = {
        "The Market",
        "Traders pay well for what's in demand: three elements each day, each one combination "
        "away from what you've found.",
        "\"Bring me something new, friend. I pay in Aether.\"",
        "Make 20 discoveries to find the Market.",
        162, 145, 55, 41, 189, 192,
    },
    [PLACE_POOL] = {
        "The Scrying Pool",
        "Still water that shows far-off things. Send your woven elements to friends as QR codes, "
        "and scry theirs with the camera.",
        "\"Look long enough, and the water looks back.\"",
        "Weave an element, or make 30 discoveries, to find the Pool.",
        236, 124, 68, 50, 270, 182,
    },
    [PLACE_BATTLEFIELD] = {
        "The Battlefield",
        "When the fog lifted, it left a scorched clearing: a crater, broken stones and old "
        "weapons. Whatever fought here isn't finished.",
        "\"The ground remembers every battle.\"",
        "",
        15, 168, 100, 56, 60, 228,
    },
};

bool place_unlocked(const GameState* g, PlaceId p)
{
    switch (p) {
    case PLACE_AETHERIUM: return true;
    case PLACE_SHACK:     return g->count >= PLACE_SHACK_DISCOVERIES;
    case PLACE_MARKET:    return g->count >= PLACE_MARKET_DISCOVERIES;
    case PLACE_POOL:      return g->woven_count > 0 || g->count >= PLACE_POOL_DISCOVERIES;
    case PLACE_BATTLEFIELD: return (g->places.revealed & (1 << PLACE_BATTLEFIELD)) != 0;
    default:              return false;
    }
}

bool place_hidden(const GameState* g, PlaceId p)
{
    return p == PLACE_BATTLEFIELD && !place_unlocked(g, p);
}

int places_shown(const GameState* g)
{
    int n = 0;
    for (int p = 0; p < PLACE_COUNT; p++)
        n += !place_hidden(g, (PlaceId)p);
    return n;
}

bool place_enterable(PlaceId p)
{
    return p >= 0 && p < PLACE_COUNT;
}

PlaceId place_reveal_due(const GameState* g)
{
    if (g->count >= PLACE_BATTLEFIELD_DISCOVERIES && place_hidden(g, PLACE_BATTLEFIELD))
        return PLACE_BATTLEFIELD;
    return PLACE_NONE;
}

void place_reveal(GameState* g, PlaceId p)
{
    if (p >= 0 && p < PLACE_COUNT)
        g->places.revealed |= 1 << p;
}

int places_unlocked(const GameState* g)
{
    int n = 0;
    for (int p = 0; p < PLACE_COUNT; p++)
        n += place_unlocked(g, (PlaceId)p);
    return n;
}

void place_progress(const GameState* g, PlaceId p, int* have, int* need)
{
    *need = p == PLACE_SHACK    ? PLACE_SHACK_DISCOVERIES
            : p == PLACE_MARKET ? PLACE_MARKET_DISCOVERIES
            : p == PLACE_POOL   ? PLACE_POOL_DISCOVERIES
            : p == PLACE_BATTLEFIELD ? PLACE_BATTLEFIELD_DISCOVERIES
                                : 0;
    *have = g->count < *need ? g->count : *need;
}

PlaceId place_at(const GameState* g, float px, float py)
{
    for (int p = 0; p < PLACE_COUNT; p++) {
        const PlaceInfo* i = &g_places[p];
        if (place_hidden(g, (PlaceId)p))
            continue;
        if (px >= i->x && px < i->x + i->w && py >= i->y && py < i->y + i->h + 12)  // the name too
            return (PlaceId)p;
    }
    return PLACE_NONE;
}
