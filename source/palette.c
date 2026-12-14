#include "lang.h"
#include "palette.h"

#include <ctype.h>
#include <string.h>

void palette_default(Palette* p, const GameState* g)
{
    for (int i = 0; i < PALETTE_SLOTS; i++)
        p->slot[i] = i < g->count ? g->order[i] : ELEMENT_NONE;
}

void palette_validate(Palette* p, const GameState* g)
{
    for (int i = 0; i < PALETTE_SLOTS; i++) {
        ElementId e = p->slot[i];
        if (e == ELEMENT_NONE)
            continue;
        bool bad = !game_has(g, e);
        for (int j = 0; j < i && !bad; j++)
            bad = p->slot[j] == e;
        if (bad)
            p->slot[i] = ELEMENT_NONE;
    }
}

int palette_slot_of(const Palette* p, ElementId e)
{
    if (e == ELEMENT_NONE)
        return -1;
    for (int i = 0; i < PALETTE_SLOTS; i++)
        if (p->slot[i] == e)
            return i;
    return -1;
}

void palette_assign(Palette* p, int slot, ElementId e)
{
    if (slot < 0 || slot >= PALETTE_SLOTS)
        return;
    int old = palette_slot_of(p, e);
    if (old >= 0)
        p->slot[old] = p->slot[slot];  // swap (or no-op when old == slot)
    p->slot[slot] = e;
}

bool palette_on_discover(Palette* p, ElementId e)
{
    if (palette_slot_of(p, e) >= 0)
        return false;
    for (int i = 0; i < PALETTE_SLOTS; i++) {
        if (p->slot[i] == ELEMENT_NONE) {
            p->slot[i] = e;
            return true;
        }
    }
    return false;
}

bool palette_name_matches(const char* name, const char* query)
{
    if (!query || !*query)
        return true;
    while (*name) {
        const char *x=name,*y=query;
        while (*x && *y) {
            const char *next=y;
            if (folded(&x)!=folded(&next)) break;
            y=next;
        }
        if (!*y) return true;
        folded(&name);
    }
    return false;
}

int palette_filter(const ElementId* list, int n, const GameState* g, const char* query, ElementId* out)
{
    int count = 0;
    for (int i = 0; i < n; i++) {
        ElementId e = list[i];
        if (game_has(g, e) && palette_name_matches(game_element_name(g, e), query))
            out[count++] = e;
    }
    return count;
}
