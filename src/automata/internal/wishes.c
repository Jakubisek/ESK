#include "automata/internal/wishes.h"
#include "automata/internal/bodies.h"
#include "automata/internal/cost.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/util.h"
#include "automata/tiles.h"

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
    all end up in the same record.
*/
static bool add_arrow(wishes_t *wishes, pos_t mover, dir_t dir, arrow_weight_t weight)
{
    uint64_t key = pos_key(mover), number;
    if (!hmap_get(&wishes->index, key, &number)) {
        pulled_t *grown = 
            reserve(wishes->pulled, &wishes->pulled_cap, wishes->pulled_count + 1, sizeof *grown);
        if (grown == nullptr) return false;
        wishes->pulled = grown;
        number = wishes->pulled_count;
        if (!hmap_put(&wishes->index, key, number)) return false;
        wishes->pulled[wishes->pulled_count++] = (pulled_t){ .mover = mover };
    }
    arrows_add(&wishes->pulled[number].arrows, dir, weight);
    return true;
}


/*
    Gating of one interaction: finds both movers and their steps (in the directions the
    interaction gives them), and adds the arrow of each side that keeps it.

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

    wishes_t *wishes = &a->wishes;
    if (
        keeps(pair->force, step_a, kind_a, step_b, kind_b) &&
        !add_arrow(wishes, bodies_mover(&a->bodies, pair->a), pair->step_a, weight_of(step_b))
    ) return false;
    
    if (
        keeps(pair->force, step_b, kind_b, step_a, kind_a) &&
        !add_arrow(wishes, bodies_mover(&a->bodies, pair->b), pair->step_b, weight_of(step_a))
    ) return false;
    
    return true;
}


// turns a mover's direction into its wish to move
static bool add_wish(automata_t *a, pos_t mover, dir_t dir)
{
    size_t step;
    // a step must always be possible, debug checks this
    if (!step_of(a, mover, dir, &step)) return false;
    assert(a->steps.built.items[step].possible);

    wishes_t *wishes = &a->wishes;
    wish_t *grown = reserve(wishes->items, &wishes->cap, wishes->count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    wishes->items = grown;
    wishes->items[wishes->count++] = (wish_t){ .mover = mover, .dir = dir, .step = step };
    return true;
}


bool decide_wishes(automata_t *a)
{
    wishes_t *wishes = &a->wishes;
    hmap_clear(&wishes->index);
    wishes->pulled_count = 0;
    wishes->count = 0;

    for (size_t i = 0; i < a->interactions.count; i++) {
        if (!gate(a, &a->interactions.items[i])) return false;
    }

    for (size_t i = 0; i < wishes->pulled_count; i++) {
        dir_t dir;
        if (arrows_resolve(&wishes->pulled[i].arrows, &dir) && !add_wish(a, wishes->pulled[i].mover, dir)) return false;
    }
    return true;
}


void wishes_free(wishes_t *wishes)
{
    hmap_free(&wishes->index);
    free(wishes->pulled);
    free(wishes->items);
    *wishes = (wishes_t){ 0 };
}
