#include "automata/internal/steps.h"
#include "automata/internal/lines.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"
#include "automata/tiles.h"

#include <assert.h>
#include <stdlib.h>


// the map is not cleared between steps: an entry left by an earlier step holds that step's
// number, so it never matches the step being built
static bool is_member(const steps_t *steps, size_t step, pos_t pos)
{
    uint64_t value;
    return hmap_get(&steps->member, pos_key(pos), &value) && value == step + 1;
}


// adds one tile to the step being built (its landing cell is filled in later)
static bool add_tile(steps_t *steps, size_t step, pos_t pos)
{
    move_t *moves = reserve(steps->moves, &steps->moves_cap, steps->moves_count + 1, sizeof *moves);
    if (moves == nullptr) return false;
    steps->moves = moves;
    moves[steps->moves_count++] = (move_t){ .from = pos };
    return hmap_put(&steps->member, pos_key(pos), step + 1);
}


/*
    The bodies a step moves by: the tick's own, or in a retry, the tick's bodies with the bonds
    of `cut_dir` cut, found as they are needed.
*/
typedef struct {
    const world_t *world;
    const bodies_t *tick;
    cut_bodies_t *cut;      // nullptr for the tick's own bodies
    dir_t cut_dir;
} movers_t;


// finds the body of a cell as the step sees it: which bodies hold it (or nullptr if it is loose) and its number
static bool body_of(const movers_t *m, pos_t pos, const bodies_t **in, size_t *body)
{
    *in = nullptr;
    if (m->cut == nullptr) {
        if (bodies_find(m->tick, pos, body)) *in = m->tick;
        return true;
    }
    bool found;
    if (!cut_bodies_find(m->cut, m->world, m->tick, m->cut_dir, pos, body, &found)) return false;
    if (found) *in = &m->cut->bodies;
    return true;
}


// adds a tile and, if it belongs to a body, the rest of its body
static bool add_group(steps_t *steps, size_t step, const movers_t *m, pos_t pos)
{
    const bodies_t *in;
    size_t body;
    if (!body_of(m, pos, &in, &body)) return false;
    if (in == nullptr) return add_tile(steps, step, pos);

    const pos_t *members = bodies_members(in, body);
    for (size_t i = 0; i < bodies_size(in, body); i++) {
        if (is_member(steps, step, members[i])) continue;
        if (!add_tile(steps, step, members[i])) return false;
    }
    return true;
}


// whether a moving tile sees through warp space; false only if memory ran out
static bool sees_through_warp(const movers_t *m, pos_t pos, tile_t tile, bool *sees)
{
    *sees = false;
    if (!tile_is(tile, TAG_WARPABLE)) return true;
    // a body member leaves its body for this move only when it touches a warp block,
    // and then moves loose, through warp space
    const bodies_t *in;
    size_t body;
    if (!body_of(m, pos, &in, &body)) return false;
    *sees = in == nullptr || line_touches_warp(m->world, pos);
    return true;
}


/*
    The cost of a moving fusion block's victims: the tile it moves onto, if that is not moving,
    and the next real cell, if it holds a fusible tile that is not moving. Tiles ahead of a
    fusion block that are not fusible were either pushed (so they are moving) or made the step
    impossible, so a near victim is always fusible.
*/
static cost_t victims_cost(const world_t *world, const steps_t *steps, size_t step, const move_t *move, dir_t dir)
{
    cost_t cost = { 0 };
    tile_t near = world_get(world, move->to);
    if (near == T_EMPTY || is_member(steps, step, move->to)) return cost;
    cost = cost_add(cost, cost_of(near));

    pos_t far_pos = world_step(world, move->to, dir);
    tile_t far = world_get(world, far_pos);
    if (far != T_EMPTY && !is_member(steps, step, far_pos) && tile_is(far, TAG_FUSIBLE)) {
        cost = cost_add(cost, cost_of(far));
    }
    return cost;
}


#ifndef NDEBUG
// debug only because this should be guaranteed by the standard ruleset (see steps.h for more info)
static bool landings_distinct(steps_t *steps, size_t step)
{
    const step_t *s = &steps->items[step];
    for (size_t i = s->first; i < s->first + s->count; i++) {
        uint64_t key = pos_key(steps->moves[i].to), landed;
        // does every step land on a different cell?
        if (hmap_get(&steps->landing, key, &landed) && landed == step + 1) return false;

        // a memory failure gives a false positive rather than a false negative
        if (!hmap_put(&steps->landing, key, step + 1)) return true;
    }
    return true;
}
#endif


/*
    The moves array doubles as the queue of the search: the mover's tiles go in first, and every
    tile reached by a push is appended, so walking the array from the step's first move to its
    end visits every moving tile once, while it grows. Each visited tile records where it lands.
*/
bool steps_build(const world_t *world, const bodies_t *bodies, cut_bodies_t *cut, const pos_t *start,
                 size_t start_count, dir_t dir, steps_t *steps, size_t *built)
{
    const movers_t m = { .world = world, .tick = bodies, .cut = cut, .cut_dir = dir };
    step_t *items = reserve(steps->items, &steps->cap, steps->count + 1, sizeof *items);
    if (items == nullptr) return false;
    steps->items = items;
    size_t step = steps->count;
    step_t *s = &items[step];
    *s = (step_t){ .possible = true, .dir = dir, .first = steps->moves_count };

    for (size_t i = 0; i < start_count; i++) {
        if (!is_member(steps, step, start[i]) && !add_tile(steps, step, start[i])) return false;
    }
    s->own = steps->moves_count - s->first;   // the mover's tiles come first, each once

    for (size_t i = s->first; i < steps->moves_count && s->possible; i++) {
        pos_t pos = steps->moves[i].from;
        tile_t tile = world_get(world, pos);

        pos_t ahead;
        bool sees;
        if (!sees_through_warp(&m, pos, tile, &sees)) return false;
        if (!line_ahead(world, pos, dir, sees, &ahead)) {
            s->possible = false;   // the corridor leads back to the tile itself
            break;
        }
        steps->moves[i].to = ahead;

        tile_t ahead_tile = world_get(world, ahead);
        if (ahead_tile == T_EMPTY || is_member(steps, step, ahead)) continue;
        if (tile == T_FUSION && tile_is(ahead_tile, TAG_FUSIBLE)) continue;   // a victim
        if (!tile_is(ahead_tile, TAG_MOVABLE)) {
            s->possible = false;   // score and border stop the push
            break;
        }
        if (!add_group(steps, step, &m, ahead)) return false;
    }

    s->count = steps->moves_count - s->first;
    assert(!s->possible || landings_distinct(steps, step));

    // second pass adds up the cost
    for (size_t i = s->first; i < steps->moves_count && s->possible; i++) {
        const move_t *move = &steps->moves[i];
        tile_t tile = world_get(world, move->from);
        s->cost = cost_add(s->cost, cost_of(tile));
        if (tile == T_FUSION) s->cost = cost_add(s->cost, victims_cost(world, steps, step, move, dir));
    }

    if (!s->possible) {
        steps->moves_count = s->first;
        s->count = 0;
        s->own = 0;
        s->cost = (cost_t){ 0 };
    }
    steps->count++;
    *built = step;
    return true;
}


const move_t *steps_moves(const steps_t *steps, size_t step)
{
    return &steps->moves[steps->items[step].first];
}


void steps_reset(steps_t *steps)
{
    steps->count = 0;
    steps->moves_count = 0;
    hmap_clear(&steps->member);
    hmap_clear(&steps->landing);
}


void steps_free(steps_t *steps)
{
    free(steps->items);
    free(steps->moves);
    hmap_free(&steps->member);
    hmap_free(&steps->landing);
    *steps = (steps_t){ 0 };
}


static bool is_force_block(tile_t tile)
{
    return tile == T_POS || tile == T_NEG;
}


/*
    The retry of an impossible step, with bonds cut. The retry's mover is collected into a
    scratch list: for every force block of the original mover, its whole cut body (or the block
    alone, if the cut left it loose). Two force blocks in the same cut body put that body in
    twice, which is fine: steps_build() skips tiles that are already part of the step. The
    step itself is built with cut bodies too, so a body it pushes is cut as well; those are
    split only as the step reaches them.
*/
static bool retry(automata_t *a, const pos_t *start, size_t count, dir_t dir, size_t *built)
{
    step_cache_t *cache = &a->steps;
    cut_bodies_t *cut = &cache->cut[dir];
    size_t n = 0;
    for (size_t i = 0; i < count; i++) {
        if (!is_force_block(world_get(&a->world, start[i]))) continue;
        size_t body, add = 1;
        bool found;
        if (!cut_bodies_find(cut, &a->world, &a->bodies, dir, start[i], &body, &found)) return false;
        const pos_t *tiles = found ? bodies_members(&cut->bodies, body) : &start[i];
        if (found) add = bodies_size(&cut->bodies, body);

        pos_t *list = reserve(cache->start, &cache->start_cap, n + add, sizeof *list);
        if (list == nullptr) return false;
        cache->start = list;
        for (size_t k = 0; k < add; k++) list[n++] = tiles[k];
    }
    if (n == 0) return steps_build(&a->world, &a->bodies, cut, start, count, dir, &cache->built, built);
    return steps_build(&a->world, &a->bodies, cut, cache->start, n, dir, &cache->built, built);
}


/*
    A mover is known by its first tile (bodies_mover()), so every tile of one body finds the
    same cache entry. Only when the step is not cached yet are the mover's tiles looked up:
    every member of its body, or the loose tile alone.
*/
bool step_of(automata_t *a, pos_t cell, dir_t dir, size_t *step)
{
    step_cache_t *cache = &a->steps;
    const bodies_t *bodies = &a->bodies;
    cell = world_wrap(&a->world, cell);

    uint64_t key = pos_key(bodies_mover(bodies, cell)), cached;
    if (hmap_get(&cache->by_mover[dir], key, &cached)) {
        *step = (size_t)cached;
        return true;
    }

    const pos_t *start = &cell;
    size_t count = 1, body;
    if (bodies_find(bodies, cell, &body)) {
        start = bodies_members(bodies, body);
        count = bodies_size(bodies, body);
    }

    size_t built;
    if (!steps_build(&a->world, bodies, nullptr, start, count, dir, &cache->built, &built)) return false;
    if (!cache->built.items[built].possible && !retry(a, start, count, dir, &built)) return false;
    if (!hmap_put(&cache->by_mover[dir], key, built)) return false;
    *step = built;
    return true;
}


void step_cache_reset(step_cache_t *cache)
{
    steps_reset(&cache->built);
    for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
        hmap_clear(&cache->by_mover[d]);
        cut_bodies_reset(&cache->cut[d]);
    }
}


void step_cache_free(step_cache_t *cache)
{
    steps_free(&cache->built);
    for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
        hmap_free(&cache->by_mover[d]);
        cut_bodies_free(&cache->cut[d]);
    }
    free(cache->start);
    *cache = (step_cache_t){ 0 };
}
