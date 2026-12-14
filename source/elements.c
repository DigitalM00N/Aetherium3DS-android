#include "lang.h"
#include "elements.h"

#include <stdio.h>
#include <string.h>

static uint32_t pair_key(ElementId a, ElementId b)
{
    return a <= b ? ((uint32_t)a << 16) | b : ((uint32_t)b << 16) | a;
}

static const WovenDef* s_woven;
static const int* s_woven_count;
static ElementInfo s_woven_info[WOVEN_MAX];
static char s_woven_keys[WOVEN_MAX][6];

void elements_bind_woven(const WovenDef* defs, const int* count)
{
    s_woven = defs;
    s_woven_count = count;
}

const char* element_key(ElementId e)
{
    if (element_valid(e))
        return g_elements[e].id;
    if (!element_is_woven(e))
        return "-";
    int i = woven_index(e);
    if (!s_woven_keys[i][0])
        snprintf(s_woven_keys[i], sizeof(s_woven_keys[i]), tr("~%d"), i);
    return s_woven_keys[i];
}

const ElementInfo* element_info(ElementId e)
{
    if (element_valid(e))
        return &g_elements[e];
    if (!element_is_woven(e) || !s_woven || woven_index(e) >= *s_woven_count)
        return NULL;
    int i = woven_index(e);
    const WovenDef* d = &s_woven[i];
    ElementInfo* info = &s_woven_info[i];  // refreshed on every call: the table can change
    info->id = element_key(e);
    info->name = d->name;
    info->description = d->desc;
    info->category = d->category;
    info->flags = 0;
    info->cost = 0;     // woven costs depend on the game: game_element_cost
    info->payback = 0;
    info->traits = d->traits;
    return info;
}

const char* element_name(ElementId e)
{
    const ElementInfo* info = element_info(e);
    return info ? tr(info->name) : "?";
}

int element_recipe_index(ElementId a, ElementId b)
{
    if (!element_valid(a) || !element_valid(b))
        return -1;
    uint32_t key = pair_key(a, b);
    int lo = 0, hi = RECIPE_COUNT - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        uint32_t k = g_recipes[mid].key;
        if (k == key)
            return mid;
        if (k < key)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

ElementId element_combine(ElementId a, ElementId b)
{
    int i = element_recipe_index(a, b);
    return i < 0 ? ELEMENT_NONE : g_recipes[i].result;
}

ElementId element_find(const char* id)
{
    if (!id)
        return ELEMENT_NONE;
    for (ElementId i = 0; i < ELEMENT_COUNT; i++)
        if (strcmp(g_elements[i].id, id) == 0)
            return i;
    return ELEMENT_NONE;
}

bool element_next_recipe_for(ElementId result, int* cursor, ElementId* a, ElementId* b)
{
    for (int i = *cursor; i < RECIPE_COUNT; i++) {
        if (g_recipes[i].result == result) {
            *a = (ElementId)(g_recipes[i].key >> 16);
            *b = (ElementId)(g_recipes[i].key & 0xFFFF);
            *cursor = i + 1;
            return true;
        }
    }
    *cursor = RECIPE_COUNT;
    return false;
}

int trait_find(const char* id)
{
    for (int i = 0; i < TRAIT_COUNT; i++)
        if (strcmp(g_traits[i].id, id) == 0)
            return i;
    return -1;
}
