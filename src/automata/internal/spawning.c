#include "automata/internal/spawning.h"
#include "automata/internal/contests.h"
#include "automata/internal/events.h"
#include "automata/internal/lines.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/util.h"
#include "automata/internal/wishes.h"
#include "automata/internal/world.h"

#include <stdlib.h>

// the moves of a winning wish's step, and how many there are
static const move_t *winner_moves(const automata_t *a, size_t wish, size_t *count)
{
    size_t step = a->wishes.items[wish].step;
    *count = a->steps.built.items[step].count;
    return steps_moves(&a->steps.built, step);
}


/*
    Whether a moving tile is a spawn candidate: a generator with matter next to it behind (opposite
    to its move) that no winner moves, so that its move opens a gap between the two, to be filled
    with new matter. A generator sees through warp space like any warpable tile, so the matter
    may lie across warp space. And a generator that touches a warp block opens no gap: the cell
    it leaves becomes warp space, across which it still sees the matter.
*/
static bool is_candidate(const automata_t *a, pos_t pos, dir_t dir)
{
    const world_t *world = &a->world;
    pos_t behind;
    if (world_get(world, pos) != T_GEN || line_touches_warp(world, pos)) return false;
    if (!line_ahead(world, pos, dir_opposite(dir), true, &behind)) return false;
    return world_get(world, behind) == T_MATTER && !hmap_get(&a->spawning.moved, pos_key(behind), nullptr);
}


bool find_spawns(automata_t *a)
{
    spawning_t *s = &a->spawning;
    hmap_clear(&s->moved);
    hmap_clear(&s->seen);
    s->count = 0;

    // first pass: note every moving tile (of the winners' moves)
    // TODO: spawning only needs the moving matter; the grab check in tick() (automata.c) reads
    //       this set too, so narrowing it needs a separate check for the grab
    for (size_t w = 0; w < a->wishes.count; w++) {
        if (a->contests.outcomes[w] != OUTCOME_WON) continue;
        size_t count;
        const move_t *moves = winner_moves(a, w, &count);
        for (size_t i = 0; i < count; i++) {
            if (!hmap_put(&s->moved, pos_key(moves[i].from), 1)) return false;
        }
    }

    // second pass: does the generator's matter stay in place?
    for (size_t w = 0; w < a->wishes.count; w++) {
        if (a->contests.outcomes[w] != OUTCOME_WON) continue;
        size_t count;
        const move_t *moves = winner_moves(a, w, &count);
        for (size_t i = 0; i < count; i++) {
            pos_t pos = moves[i].from;
            if (!is_candidate(a, pos, a->wishes.items[w].dir) || hmap_get(&s->seen, pos_key(pos), nullptr)) continue;
            if (!hmap_put(&s->seen, pos_key(pos), 1)) return false;
            pos_t *grown = reserve(s->candidates, &s->cap, s->count + 1, sizeof *grown);
            if (grown == nullptr) return false;
            s->candidates = grown;
            s->candidates[s->count++] = pos;
        }
    }
    return true;
}


/*
    A candidate spawns only if its cell is still empty: a tile that landed there refills it.
    The cells are counted first, so that the budget decides before anything spawns.
*/
bool spawn(automata_t *a, uint64_t max_spawns, events_t *events)
{
    spawning_t *s = &a->spawning;
    uint64_t spawns = 0;
    for (size_t i = 0; i < s->count; i++) spawns += world_get(&a->world, s->candidates[i]) == T_EMPTY;
    s->refused = spawns > max_spawns;
    if (s->refused) return true;     // all or nothing

    for (size_t i = 0; i < s->count; i++) {
        pos_t cell = s->candidates[i];
        if (world_get(&a->world, cell) != T_EMPTY) continue;
        if (!world_set(&a->world, cell, T_MATTER)) return false;
        if (!event_add(&a->event_log, events, cell, EVENT_CREATED, T_MATTER)) return false;
        if (!event_add(&a->event_log, events, cell, EVENT_SPAWN, T_MATTER)) return false;
    }
    return true;
}


void spawning_free(spawning_t *spawning)
{
    free(spawning->candidates);
    hmap_free(&spawning->seen);
    hmap_free(&spawning->moved);
    *spawning = (spawning_t){ 0 };
}
