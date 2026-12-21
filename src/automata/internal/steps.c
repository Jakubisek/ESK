#include "automata/internal/steps.h"
#include "automata/internal/lines.h"
#include "automata/internal/util.h"
#include "automata/tiles.h"

#include <assert.h>
#include <stdlib.h>


/*
    Whether a cell's tile is part of the step being built. The map remembers, for every cell,
    the last step it joined, so it never needs clearing between steps: an entry left over from
    an earlier step simply holds a different number.
*/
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


// adds a tile and, if it belongs to a body, the rest of its body
static bool add_group(steps_t *steps, size_t step, const bodies_t *bodies, pos_t pos)
{
    size_t body;
    if (!bodies_find(bodies, pos, &body)) return add_tile(steps, step, pos);

    const pos_t *members = bodies_members(bodies, body);
    for (size_t i = 0; i < bodies_size(bodies, body); i++) {
        if (is_member(steps, step, members[i])) continue;
        if (!add_tile(steps, step, members[i])) return false;
    }
    return true;
}


/*
    Whether a moving tile looks through warp space for the cell ahead of it. Tiles that are not
    warpable never do. A member of a body of two or more moves with its body, in real cells,
    unless it touches a warp block: then it leaves the body for this move and moves loose.
*/
static bool sees_through_warp(const world_t *world, const bodies_t *bodies, pos_t pos, tile_t tile)
{
    if (!tile_is(tile, TAG_WARPABLE)) return false;
    // a warpable tile can separate from its body in any situation where it can move
    // further then the body in warp space, in the standard ruleset 
    return !bodies_find(bodies, pos, nullptr) || line_touches_warp(world, pos);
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
/*
    Debug builds only: whether every tile of a step lands on a different cell. The rules
    guarantee it (see steps.h), so this only ever runs inside an assertion. Out of memory, it
    gives up and answers yes rather than report a false failure.
*/
static bool landings_distinct(steps_t *steps, size_t step)
{
    const step_t *s = &steps->items[step];
    for (size_t i = s->first; i < s->first + s->count; i++) {
        uint64_t key = pos_key(steps->moves[i].to), landed;
        if (hmap_get(&steps->landing, key, &landed) && landed == step + 1) return false;
        if (!hmap_put(&steps->landing, key, step + 1)) return true;
    }
    return true;
}
#endif


/*
    The moves array doubles as the queue of the search: the mover's tiles go in first, and every
    tile reached by a push is appended, so walking the array from the step's first move to its
    end visits every moving tile once, while it grows. Each visited tile records where it lands.

    Once every moving tile is known, a second pass adds up the cost. An impossible step keeps its
    entry (so a cache can remember that it is impossible) but gives back its moves.
*/
bool steps_build(const world_t *world, const bodies_t *bodies, const pos_t *start, size_t start_count,
                 dir_t dir, steps_t *steps, size_t *built)
{
    step_t *items = reserve(steps->items, &steps->cap, steps->count + 1, sizeof *items);
    if (items == nullptr) return false;
    steps->items = items;
    size_t step = steps->count;
    step_t *s = &items[step];
    *s = (step_t){ .possible = true, .dir = dir, .first = steps->moves_count };

    for (size_t i = 0; i < start_count; i++) {
        if (!is_member(steps, step, start[i]) && !add_tile(steps, step, start[i])) return false;
    }

    for (size_t i = s->first; i < steps->moves_count && s->possible; i++) {
        pos_t pos = steps->moves[i].from;
        tile_t tile = world_get(world, pos);

        pos_t ahead;
        if (!line_ahead(world, pos, dir, sees_through_warp(world, bodies, pos, tile), &ahead)) {
            s->possible = false;                // the corridor leads back to the tile itself
            break;
        }
        steps->moves[i].to = ahead;

        tile_t ahead_tile = world_get(world, ahead);
        if (ahead_tile == T_EMPTY || is_member(steps, step, ahead)) continue;
        if (tile == T_FUSION && tile_is(ahead_tile, TAG_FUSIBLE)) continue;     // a victim
        if (!tile_is(ahead_tile, TAG_MOVABLE)) {
            s->possible = false;                // score and border stop the push
            break;
        }
        if (!add_group(steps, step, bodies, ahead)) return false;
    }

    s->count = steps->moves_count - s->first;
    assert(!s->possible || landings_distinct(steps, step));
    for (size_t i = s->first; i < steps->moves_count && s->possible; i++) {
        const move_t *move = &steps->moves[i];
        tile_t tile = world_get(world, move->from);
        s->cost = cost_add(s->cost, cost_of(tile));
        if (tile == T_FUSION) s->cost = cost_add(s->cost, victims_cost(world, steps, step, move, dir));
    }

    if (!s->possible) {
        steps->moves_count = s->first;
        s->count = 0;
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
