#include "automata/internal/wishes.h"
#include "automata/internal/bodies.h"
#include "automata/internal/cost.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/util.h"

#include <assert.h>
#include <stdlib.h>


// see rules in file overview of wishes.h
static bool keeps(force_t force, step_t mine, tile_t my_kind, step_t partners, tile_t partner_kind)
{
    if (!mine.possible) return false;
    if (!partners.possible) return true;

    int cheaper = cost_compare(mine.cost, partners.cost);
    if (cheaper != 0) return cheaper < 0;
    if (force == FORCE_REPULSION) return true;
    return cost_compare(cost_of(my_kind), cost_of(partner_kind)) < 0;
}


// the weight of a kept arrow: the partner's step cost, or immovable if it cannot step
static arrow_weight_t weight_of(step_t partners)
{
    return (arrow_weight_t){ .immovable = !partners.possible, .cost = partners.cost };
}


/*
    Adds an arrow to a mover's sums, starting a new record the first time the mover gets one.
    Records are found by the mover's first tile, so arrows from different blocks of one body
    all end up in the same record. Returns the record, which stays valid only until the next
    call (a new record may move them all), or nullptr if memory ran out.
*/
static pulled_t *add_arrow(wishes_t *wishes, pos_t mover, dir_t dir, arrow_weight_t weight)
{
    uint64_t key = pos_key(mover), number;
    if (!hmap_get(&wishes->index, key, &number)) {
        pulled_t *grown =
            reserve(wishes->pulled, &wishes->pulled_cap, wishes->pulled_count + 1, sizeof *grown);
        if (grown == nullptr) return nullptr;
        wishes->pulled = grown;
        number = wishes->pulled_count;
        if (!hmap_put(&wishes->index, key, number)) return nullptr;
        wishes->pulled[wishes->pulled_count++] = (pulled_t){ .mover = mover };
    }
    arrows_add(&wishes->pulled[number].arrows, dir, weight);
    return &wishes->pulled[number];
}


// remembers an attraction that may fall back (see fallback_t)
static bool add_fallback(wishes_t *wishes, fallback_t fallback)
{
    fallback_t *grown =
        reserve(wishes->fallbacks, &wishes->fallbacks_cap, wishes->fallbacks_count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    wishes->fallbacks = grown;
    wishes->fallbacks[wishes->fallbacks_count++] = fallback;
    return true;
}


/*
    Gating of one interaction: finds both movers and their steps (in the directions the
    interaction gives them), and adds the arrow of each side that keeps it.

    An attraction that only one side kept, between two different movers, is remembered for the
    fallback, unless the partner cannot step (it would have nowhere to go with the extra
    arrow). The keeper's step is then always possible (it kept the arrow), so the extra arrow's
    weight is finite.

    The steps are copied out of the cache, because asking for the second step may grow the
    cache's array and move the first one.
*/
static bool gate(automata_t *a, const interaction_t *pair)
{
    size_t number_a, number_b;
    if (!step_of(a, pair->a, pair->step_a, &number_a)) return false;
    if (!step_of(a, pair->b, pair->step_b, &number_b)) return false;
    step_t step_a = a->steps.built.items[number_a];
    step_t step_b = a->steps.built.items[number_b];
    tile_t kind_a = world_get(&a->world, pair->a);
    tile_t kind_b = world_get(&a->world, pair->b);
    pos_t mover_a = bodies_mover(&a->bodies, pair->a);
    pos_t mover_b = bodies_mover(&a->bodies, pair->b);

    wishes_t *wishes = &a->wishes;
    bool keeps_a = keeps(pair->force, step_a, kind_a, step_b, kind_b);
    bool keeps_b = keeps(pair->force, step_b, kind_b, step_a, kind_a);
    if (
        keeps_a &&
        add_arrow(wishes, mover_a, pair->step_a, weight_of(step_b)) == nullptr
    ) return false;

    if (
        keeps_b &&
        add_arrow(wishes, mover_b, pair->step_b, weight_of(step_a)) == nullptr
    ) return false;

    if (pair->force != FORCE_ATTRACTION || keeps_a == keeps_b || pos_equal(mover_a, mover_b)) return true;
    bool partner_possible = keeps_a ? step_b.possible : step_a.possible;
    if (!partner_possible) return true;
    fallback_t fallback = keeps_a
        ? (fallback_t){ .keeper = mover_a, .partner = mover_b, .dir = pair->step_b, .weight = weight_of(step_a) }
        : (fallback_t){ .keeper = mover_b, .partner = mover_a, .dir = pair->step_a, .weight = weight_of(step_b) };
    return add_fallback(wishes, fallback);
}


/*
    Turns a mover's direction into its wish to move. The step in that direction is always
    possible: a direction only wins with an arrow pointing that way, and only a mover whose
    step is possible ever gets one (by keeping it, or from the fallback). Debug checks this.
*/
static bool add_wish(automata_t *a, pos_t mover, dir_t dir)
{
    size_t step;
    if (!step_of(a, mover, dir, &step)) return false;
    assert(a->steps.built.items[step].possible);

    wishes_t *wishes = &a->wishes;
    wish_t *grown = reserve(wishes->items, &wishes->cap, wishes->count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    wishes->items = grown;
    wishes->items[wishes->count++] = (wish_t){ .mover = mover, .dir = dir, .step = step };
    return true;
}


/*
    The phase in four passes:
    1. gate every interaction, which gives the arrows and the attractions that may fall back,
    2. resolve every mover's arrows from gating,
    3. for every such attraction whose keeper resolved to no direction, give the partner its
        extra arrow (a partner with no arrows so far gets a new record here),
    4. resolve again the movers that got an extra arrow, and give every mover with a direction
        its wish.
    Pass 3 only reads what pass 2 decided, never the extra arrows it adds itself.
*/
bool decide_wishes(automata_t *a)
{
    wishes_t *wishes = &a->wishes;
    hmap_clear(&wishes->index);
    wishes->pulled_count = 0;
    wishes->fallbacks_count = 0;
    wishes->count = 0;

    for (size_t i = 0; i < a->interactions.count; i++) {
        if (!gate(a, &a->interactions.items[i])) return false;
    }

    for (size_t i = 0; i < wishes->pulled_count; i++) {
        pulled_t *p = &wishes->pulled[i];
        p->resolved = arrows_resolve(&p->arrows, &p->dir);
    }

    // the keeper always has a record: it kept an arrow
    for (size_t i = 0; i < wishes->fallbacks_count; i++) {
        const fallback_t *f = &wishes->fallbacks[i];
        uint64_t keeper = 0;        // always found: the start only quiets the compiler (link-time optimized)
        bool found = hmap_get(&wishes->index, pos_key(f->keeper), &keeper);
        assert(found);
        (void)found;    // only read by the assertion, which release builds leave out
        if (wishes->pulled[keeper].resolved) continue;
        pulled_t *partner = add_arrow(wishes, f->partner, f->dir, f->weight);
        if (partner == nullptr) return false;
        partner->extra = true;
    }

    for (size_t i = 0; i < wishes->pulled_count; i++) {
        pulled_t *p = &wishes->pulled[i];
        if (p->extra) p->resolved = arrows_resolve(&p->arrows, &p->dir);
        if (p->resolved && !add_wish(a, p->mover, p->dir)) return false;
    }
    return true;
}


void wishes_free(wishes_t *wishes)
{
    hmap_free(&wishes->index);
    free(wishes->pulled);
    free(wishes->fallbacks);
    free(wishes->items);
    *wishes = (wishes_t){ 0 };
}
