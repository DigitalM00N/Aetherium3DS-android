#include "lang.h"
#include "visit.h"

#include <stdio.h>
#include <string.h>

static uint32_t next_rand(VisitState* v)
{
    uint32_t x = v->rng ? v->rng : 0x9E3779B9u;  // xorshift32
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    v->rng = x;
    return x;
}

static int rand_below(VisitState* v, int n)
{
    return n > 0 ? (int)(next_rand(v) % (uint32_t)n) : 0;
}

static float rand_wait(VisitState* v)
{
    return VISIT_WAIT_MIN + (float)rand_below(v, (int)(VISIT_WAIT_MAX - VISIT_WAIT_MIN) + 1);
}

void visit_new(VisitState* v)
{
    uint32_t rng = v->rng;
    memset(v, 0, sizeof(*v));
    v->rng = rng;
    v->wait = VISIT_FIRST_WAIT;
    v->request = -1;
    v->last_visitor = -1;
    for (int i = 0; i < VISIT_RECENT; i++)
        v->recent[i] = -1;
}

void visit_validate(VisitState* v, const GameState* g)
{
    if (!(v->wait >= 0))  // also catches NaN
        v->wait = 0;
    if (v->wait > VISIT_WAIT_MAX + VISIT_DISMISS_EXTRA)
        v->wait = VISIT_WAIT_MAX + VISIT_DISMISS_EXTRA;
    for (int c = 0; c < CHAIN_COUNT; c++)
        if (v->chain_done[c] > g_chains[c].steps)
            v->chain_done[c] = g_chains[c].steps;
    for (int i = 0; i < VISIT_RECENT; i++)
        if (v->recent[i] < -1 || v->recent[i] >= REQUEST_COUNT)
            v->recent[i] = -1;
    if (v->request >= REQUEST_COUNT || v->request < -1)
        v->request = -1;
    // A saved request stays even if its answers are gone (e.g. a woven one), unless its
    // visitor can no longer come or its storyline step no longer fits.
    if (v->request >= 0) {
        const RequestInfo* r = &g_requests[v->request];
        if (!visit_unlocked(g, r->visitor) || (r->chain >= 0 && v->chain_done[r->chain] + 1 != r->step))
            v->request = -1;
    }
}

bool visit_unlocked(const GameState* g, int visitor)
{
    ElementId job = g_visitors[visitor].job;
    return job == ELEMENT_NONE || game_has(g, job);
}

// True if the player owns an element that answer `a` accepts, or (unless `owned`) can make
// one next.
static bool answer_open(const GameState* g, uint16_t a, bool owned)
{
    if (a == VISITOR_ANSWER_WOVEN)
        return g->woven_count > 0;
    if ((a & VISITOR_ANSWER_CAT) == 0 && (a & VISITOR_ANSWER_TRAITS)) {
        uint32_t m = g_request_traits[a & 0x3FFF];
        for (int i = 0; i < g->woven_count; i++)
            if ((g->woven[i].traits & m) == m)
                return true;
        for (ElementId e = 0; e < ELEMENT_COUNT; e++)
            if ((g_elements[e].traits & m) == m && answer_open(g, e, owned))
                return true;
        return false;
    }
    if (a & VISITOR_ANSWER_CAT) {
        int cat = a & 0xFF;
        for (int i = 0; i < g->count; i++)
            if (g_elements[g->order[i]].category == cat)
                return true;
        for (int i = 0; i < g->woven_count; i++)
            if (g->woven[i].category == cat)
                return true;
        return false;
    }
    if (game_has(g, a))
        return true;
    if (owned)
        return false;
    int cursor = 0;
    ElementId x, y;
    while (element_next_recipe_for(a, &cursor, &x, &y))
        if (game_has(g, x) && game_has(g, y))
            return true;
    return false;
}

bool visit_request_open(const VisitState* v, const GameState* g, int r)
{
    const RequestInfo* q = &g_requests[r];
    if (!visit_unlocked(g, q->visitor))
        return false;
    if (q->chain >= 0 && v->chain_done[q->chain] + 1 != q->step)
        return false;
    // The Wanderer (no job) comes from the start, before the player knows much: they only ask
    // for something the player already has. Others may ask for something one combination away.
    bool owned = g_visitors[q->visitor].job == ELEMENT_NONE;
    for (int i = 0; i < q->count; i++)
        if (answer_open(g, g_request_answers[q->first + i], owned))
            return true;
    return false;
}

static bool recent(const VisitState* v, int r)
{
    for (int i = 0; i < VISIT_RECENT; i++)
        if (v->recent[i] == r)
            return true;
    return false;
}

// A request for `visitor`: maybe their storyline's next step, else a standalone one
// (not a recent one, if there is a choice). -1 if they have nothing to ask.
static int choose_for(VisitState* v, const GameState* g, int visitor)
{
    static int pick[REQUEST_COUNT];
    int n = 0;
    for (int c = 0; c < CHAIN_COUNT; c++) {
        if (g_chains[c].visitor != visitor || visit_chain_done(v, c))
            continue;
        int r = g_chains[c].first + v->chain_done[c];
        if (visit_request_open(v, g, r))
            pick[n++] = r;
    }
    if (n > 0 && rand_below(v, 100) < VISIT_CHAIN_PERCENT)
        return pick[rand_below(v, n)];
    int chains = n;
    for (int pass = 0; pass < 2; pass++) {  // fresh ones first, then recent ones too
        int m = 0;
        for (int r = 0; r < REQUEST_COUNT; r++) {
            const RequestInfo* q = &g_requests[r];
            if (q->visitor == visitor && q->chain < 0 && (pass == 1 || !recent(v, r)) &&
                visit_request_open(v, g, r))
                pick[m++] = r;
        }
        if (m > 0)
            return pick[rand_below(v, m)];
    }
    return chains > 0 ? pick[rand_below(v, chains)] : -1;
}

int visit_choose(VisitState* v, const GameState* g)
{
    int who[VISITOR_COUNT], n = 0;
    for (int i = 0; i < VISITOR_COUNT; i++)
        if (visit_unlocked(g, i))
            who[n++] = i;
    // Shuffle, then put whoever came last at the back: someone new comes if they can.
    for (int i = n - 1; i > 0; i--) {
        int j = rand_below(v, i + 1), t = who[i];
        who[i] = who[j];
        who[j] = t;
    }
    for (int i = 0; i + 1 < n; i++)
        if (who[i] == v->last_visitor) {
            who[i] = who[n - 1];
            who[n - 1] = v->last_visitor;
            break;
        }
    for (int i = 0; i < n; i++) {
        int r = choose_for(v, g, who[i]);
        if (r >= 0)
            return r;
    }
    return -1;
}

bool visit_update(VisitState* v, const GameState* g, float dt, int combos)
{
    if (v->request >= 0 || g->count < VISIT_MIN_DISCOVERIES)
        return false;
    v->wait -= dt + combos * VISIT_COMBO_SECONDS;
    if (v->wait > 0)
        return false;
    int r = visit_choose(v, g);
    if (r < 0) {
        v->wait = VISIT_RETRY;
        return false;
    }
    v->request = r;
    v->last_visitor = g_requests[r].visitor;
    memmove(&v->recent[1], &v->recent[0], (VISIT_RECENT - 1) * sizeof(v->recent[0]));
    v->recent[0] = (int16_t)r;
    return true;
}

bool visit_accepts(const GameState* g, int r, ElementId e)
{
    if (r < 0 || !game_has(g, e))
        return false;
    const RequestInfo* q = &g_requests[r];
    for (int i = 0; i < q->count; i++) {
        uint16_t a = g_request_answers[q->first + i];
        if (a == VISITOR_ANSWER_WOVEN) {
            if (element_is_woven(e))
                return true;
        } else if (a & VISITOR_ANSWER_CAT) {
            if (game_element_category(g, e) == (a & 0xFF))
                return true;
        } else if (a & VISITOR_ANSWER_TRAITS) {
            uint32_t m = g_request_traits[a & 0x3FFF];
            if ((game_element_traits(g, e) & m) == m)
                return true;
        } else if (a == e) {
            return true;
        }
    }
    return false;
}

int visit_payment(const VisitState* v, const GameState* g, ElementId e)
{
    if (!visit_accepts(g, v->request, e))
        return 0;
    bool best = e == g_requests[v->request].best;
    long pay = ((long)game_element_cost(g, e) * (best ? VISIT_PAY_BEST_TENTHS : VISIT_PAY_TENTHS) + 5) / 10;
    int lo = best ? VISIT_PAY_BEST_MIN : VISIT_PAY_MIN;
    return pay < lo ? lo : pay > AETHER_MAX ? AETHER_MAX : (int)pay;
}

VisitAnswer visit_answer(VisitState* v, GameState* g, ElementId e, int* aether)
{
    *aether = 0;
    if (!visit_accepts(g, v->request, e))
        return VISIT_WRONG;
    const RequestInfo* q = &g_requests[v->request];
    VisitAnswer a = e == q->best ? VISIT_BEST : VISIT_RIGHT;
    *aether = visit_payment(v, g, e);
    game_add_aether(g, *aether);
    if (v->helped[q->visitor] < 0xFFFF)
        v->helped[q->visitor]++;
    if (q->chain >= 0 && v->chain_done[q->chain] + 1 == q->step)
        v->chain_done[q->chain] = q->step;
    v->request = -1;
    v->wait = rand_wait(v);
    return a;
}

void visit_dismiss(VisitState* v)
{
    if (v->request < 0)
        return;
    v->request = -1;
    v->wait = rand_wait(v) + VISIT_DISMISS_EXTRA;
}

const char* visit_thanks_line(VisitState* v, int r, VisitAnswer a)
{
    static const char* const right[] = { "Thank you kindly!", "Just what I needed!", "You're a lifesaver!",
                                         "Wonderful, thank you!", "That'll do nicely. Thanks!" };
    static const char* const best[] = { "Perfect! That's exactly it!", "Oh, that's just right!",
                                        "Spot on! You're brilliant!" };
    if (r >= 0 && g_requests[r].thanks)
        return g_requests[r].thanks;
    if (a == VISIT_BEST)
        return best[rand_below(v, sizeof(best) / sizeof(best[0]))];
    return right[rand_below(v, sizeof(right) / sizeof(right[0]))];
}

// A type the request wants together with others (an "#a+#b" answer) that `e` lacks, though it
// has some of them; -1 if `e` is no near miss.
int visit_near_miss(const GameState* g, int r, ElementId e)
{
    if (r < 0)
        return -1;
    const RequestInfo* q = &g_requests[r];
    uint32_t have = game_element_traits(g, e);
    for (int i = 0; i < q->count; i++) {
        uint16_t a = g_request_answers[q->first + i];
        if (a == VISITOR_ANSWER_WOVEN || (a & VISITOR_ANSWER_CAT) || !(a & VISITOR_ANSWER_TRAITS))
            continue;
        uint32_t m = g_request_traits[a & 0x3FFF];
        if ((m & (m - 1)) == 0 || !(have & m) || (have & m) == m)
            continue;  // one type only, none of them, or all of them
        for (int t = 0; t < TRAIT_COUNT; t++)
            if ((m >> t) & 1 && !((have >> t) & 1))
                return t;
    }
    return -1;
}

const char* visit_wrong_line(VisitState* v, const GameState* g, ElementId e)
{
    static const char* const wrong[] = { "Hmm, that's not quite it...", "I'm not sure that'll help...",
                                         "That's not what I meant...", "Oh... not that, I'm afraid." };
    static char line[VISIT_LINE_MAX];
    int t = visit_near_miss(g, v->request, e);
    if (t >= 0) {
        snprintf(line, sizeof(line), tr("Close, but %s."), tr(g_traits[t].missing));
        return line;
    }
    return wrong[rand_below(v, sizeof(wrong) / sizeof(wrong[0]))];
}

int visit_find_visitor(const char* id)
{
    for (int i = 0; i < VISITOR_COUNT; i++)
        if (strcmp(g_visitors[i].id, id) == 0)
            return i;
    return -1;
}

int visit_find_request(const char* id)
{
    for (int i = 0; i < REQUEST_COUNT; i++)
        if (strcmp(g_requests[i].id, id) == 0)
            return i;
    return -1;
}

int visit_find_chain(const char* id)
{
    for (int i = 0; i < CHAIN_COUNT; i++)
        if (strcmp(g_chains[i].id, id) == 0)
            return i;
    return -1;
}
