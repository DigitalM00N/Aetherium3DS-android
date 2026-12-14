#include "lang.h"
#include "codex.h"

#include <ctype.h>

const char* codex_sort_name(CodexSort s)
{
    switch (s) {
    case SORT_FOUND:    return "Found";
    case SORT_NAME:     return "A-Z";
    case SORT_CATEGORY: return "Type";
    default:            return "?";
    }
}

static int name_cmp(const GameState* g, ElementId a, ElementId b)
{
    const char* x = game_element_name(g, a);
    const char* y = game_element_name(g, b);
    while (*x && *y) {
        int d = (int)folded(&x) - (int)folded(&y);
        if (d)
            return d;
    }
    if (*x || *y)
        return *x ? 1 : -1;
    return (int)a - (int)b;
}

// Negative if a sorts before b.
static int compare(const GameState* g, CodexSort sort, ElementId a, ElementId b)
{
    bool da = game_has(g, a), db = game_has(g, b);
    int ca = game_element_category(g, a), cb = game_element_category(g, b);
    if (sort == SORT_CATEGORY && ca != cb)
        return ca - cb;
    if (da != db)
        return da ? -1 : 1;  // discovered first
    if (!da)
        return (int)a - (int)b;  // undiscovered: stable by id
    if (sort == SORT_FOUND) {
        long ra = game_found_rank(g, a), rb = game_found_rank(g, b);
        return ra < rb ? -1 : ra > rb ? 1 : 0;
    }
    return name_cmp(g, a, b);
}

int codex_build(const GameState* g, CodexSort sort, ElementId out[ELEMENT_TOTAL])
{
    int n = 0;
    for (int i = 0; i < ELEMENT_COUNT; i++)
        out[n++] = (ElementId)i;
    for (int i = 0; i < g->woven_count; i++)
        out[n++] = woven_id(i);
    // Insertion sort: small n, and the order is rebuilt only on open / sort change.
    for (int i = 1; i < n; i++) {
        ElementId v = out[i];
        int j = i - 1;
        while (j >= 0 && compare(g, sort, out[j], v) > 0) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = v;
    }
    return n;
}

int codex_found_recipes_for(const GameState* g, ElementId e, int* out, int max)
{
    int n = 0;
    for (int i = 0; i < RECIPE_COUNT; i++)
        if (g->recipe_found[i] && g_recipes[i].result == e) {
            if (n < max)
                out[n] = i;
            n++;
        }
    return n;
}

int codex_found_uses_of(const GameState* g, ElementId e, int* out, int max)
{
    int n = 0;
    for (int i = 0; i < RECIPE_COUNT; i++)
        if (g->recipe_found[i] && (recipe_a(i) == e || recipe_b(i) == e)) {
            if (n < max)
                out[n] = i;
            n++;
        }
    return n;
}

int codex_total_recipes_for(ElementId e)
{
    int n = 0;
    for (int i = 0; i < RECIPE_COUNT; i++)
        if (g_recipes[i].result == e)
            n++;
    return n;
}
