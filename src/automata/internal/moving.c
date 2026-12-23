#include "automata/internal/moving.h"
#include "automata/internal/contests.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/util.h"
#include "automata/internal/wishes.h"
#include "automata/internal/world.h"
#include "automata/tiles.h"

#include <assert.h>
#include <stdlib.h>

// the moves of a wish's step, and how many there are
static const move_t *moves_of(const automata_t *a, size_t wish, size_t *count)
{
    size_t step = a->wishes.items[wish].step;
    *count = a->steps.built.items[step].count;
    return steps_moves(&a->steps.built, step);
}


static bool won(const automata_t *a, size_t wish)
{
    return a->contests.outcomes[wish] == OUTCOME_WON;
}


// the representative of a wish's motion (with path halving, so the trees stay flat)
static size_t motion_of(size_t *group, size_t wish)
{
    while (group[wish] != wish) {
        group[wish] = group[group[wish]];
        wish = group[wish];
    }
    return wish;
}


static bool split_stages(automata_t *a)
{
    moving_t *m = &a->moving;
    size_t count = a->wishes.count;
    size_t *group = reserve(m->group, &m->group_cap, count, sizeof *group);
    if (group == nullptr) return false;
    m->group = group;
    bool *late = reserve(m->late, &m->late_cap, count, sizeof *late);
    if (late == nullptr) return false;
    m->late = late;

    // first every winner is its own motion
    for (size_t w = 0; w < count; w++) {
        group[w] = w;
        late[w] = false;    // assuming no fusion
    }
    // then every carry between two winners joins their motions
    const contests_t *c = &a->contests;
    for (size_t i = 0; i < c->carries_count; i++) {
        size_t carrier = c->carries[i].carrier, carried = c->carries[i].carried;
        if (won(a, carrier) && won(a, carried)) group[motion_of(group, carrier)] = motion_of(group, carried);
    }

    for (size_t w = 0; w < count; w++) {
        if (!won(a, w)) continue;
        size_t moves_count;
        const move_t *moves = moves_of(a, w, &moves_count);
        for (size_t i = 0; i < moves_count; i++) {
            // a motion is late as soon as one of its wishes moves a fusion block
            if (world_get(&a->world, moves[i].from) == T_FUSION) {
                late[motion_of(group, w)] = true;
                break;
            }
        }
    }
    // and every wish gets the stage of its motion
    for (size_t w = 0; w < count; w++) late[w] = late[motion_of(group, w)];
    return true;
}


/*
    Lifts every tile the winners of one stage move: each is read into the lifted list and its
    cell is emptied.
*/
static bool lift(automata_t *a, bool late)
{
    moving_t *m = &a->moving;
    m->lifted_count = 0;
    hmap_clear(&m->seen);
    for (size_t w = 0; w < a->wishes.count; w++) {
        if (!won(a, w) || m->late[w] != late) continue;
        size_t moves_count;
        const move_t *moves = moves_of(a, w, &moves_count);
        for (size_t i = 0; i < moves_count; i++) {
            uint64_t key = pos_key(moves[i].from), number;
            // a tile moved by several winners of one motion is lifted once, landings must agree
            if (hmap_get(&m->seen, key, &number)) {
                // check only in debug
                assert(pos_equal(m->lifted[number].to, moves[i].to));
                continue;
            }
            lifted_t *grown = reserve(m->lifted, &m->lifted_cap, m->lifted_count + 1, sizeof *grown);
            if (grown == nullptr) return false;
            m->lifted = grown;
            if (!hmap_put(&m->seen, key, m->lifted_count)) return false;

            m->lifted[m->lifted_count++] = (lifted_t){
                .to = moves[i].to,
                .tile = world_get(&a->world, moves[i].from),
                .dir = a->wishes.items[w].dir,
            };
            if (!world_set(&a->world, moves[i].from, T_EMPTY)) return false;
        }
    }
    return true;
}


/*
    Places every lifted tile on its landing cell. The rules guarantee that every landing cell is
    empty by now (debug builds check it): nothing that stays put is in the way of a move.
*/
static bool place(automata_t *a)
{
    const moving_t *m = &a->moving;
    for (size_t i = 0; i < m->lifted_count; i++) {
        assert(world_get(&a->world, m->lifted[i].to) == T_EMPTY);
        if (!world_set(&a->world, m->lifted[i].to, m->lifted[i].tile)) return false;
    }
    return true;
}


// whether a cell holds a tile a fusion block can destroy (empty cells hold none)
static bool holds_fusible(const world_t *world, pos_t pos)
{
    tile_t tile = world_get(world, pos);
    return tile != T_EMPTY && tile_is(tile, TAG_FUSIBLE);
}


// counts one more fusion block reaching a far victim
static bool add_far(moving_t *m, pos_t at, tile_t near)
{
    uint64_t key = pos_key(at), number;
    if (hmap_get(&m->far_index, key, &number)) {
        m->far[number].blocks++;
        return true;
    }
    far_t *grown = reserve(m->far, &m->far_cap, m->far_count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    m->far = grown;
    if (!hmap_put(&m->far_index, key, m->far_count)) return false;
    m->far[m->far_count++] = (far_t){ .at = at, .near = near, .blocks = 1 };
    return true;
}


/*
    Finds the victims of every lifted fusion block, on the world with stage 1 placed and stage 2
    lifted. The blocks are not placed yet, so a near victim is still on its cell, and a block
    is looked at once however many winners of its motion move it (it was lifted once).
*/
static bool find_victims(automata_t *a)
{
    moving_t *m = &a->moving;
    hmap_clear(&m->near);
    hmap_clear(&m->far_index);
    m->far_count = 0;
    m->ate_count = 0;
    for (size_t i = 0; i < m->lifted_count; i++) {
        const lifted_t *block = &m->lifted[i];
        if (block->tile != T_FUSION || !holds_fusible(&a->world, block->to)) continue;

        tile_t near = world_get(&a->world, block->to);
        if (!hmap_put(&m->near, pos_key(block->to), near)) return false;
        if (near == T_CORR) {
            size_t *grown = reserve(m->ate_corrosion, &m->ate_cap, m->ate_count + 1, sizeof *grown);
            if (grown == nullptr) return false;
            m->ate_corrosion = grown;
            m->ate_corrosion[m->ate_count++] = i;
        }

        pos_t far = world_step(&a->world, block->to, block->dir);
        if (holds_fusible(&a->world, far) && !add_far(m, far, near)) return false;
    }
    return true;
}


// replaces a tile, and counts the old one as destroyed and the new one as created
static bool convert(automata_t *a, pos_t pos, tile_t tile, events_t *events)
{
    return event_add(&a->event_log, events, pos, EVENT_DESTROYED, world_get(&a->world, pos))
           && event_add(&a->event_log, events, pos, EVENT_CREATED, tile) && world_set(&a->world, pos, tile);
}


/*
    Fuses, once the victims are known: every near victim is destroyed, then every far victim
    reached by a single block, that is not a near victim itself, turns into its recipe product
    (a pair without a recipe leaves it as it is). The near victims are all found before any is
    destroyed, so it does not matter which block is looked at first.
*/
static bool fuse(automata_t *a, events_t *events)
{
    moving_t *m = &a->moving;
    for (size_t i = 0; i < m->lifted_count; i++) {
        const lifted_t *block = &m->lifted[i];
        if (block->tile != T_FUSION || !hmap_get(&m->near, pos_key(block->to), nullptr)) continue;
        if (!event_add(&a->event_log, events, block->to, EVENT_DESTROYED, world_get(&a->world, block->to))) return false;
        if (!world_set(&a->world, block->to, T_EMPTY)) return false;
    }

    for (size_t i = 0; i < m->far_count; i++) {
        const far_t *far = &m->far[i];
        if (far->blocks != 1 || hmap_get(&m->near, pos_key(far->at), nullptr)) continue;
        tile_t product;
        if (tile_recipe(far->near, world_get(&a->world, far->at), &product)
            && !convert(a, far->at, product, events)) return false;
    }
    return true;
}


/*
    The second half of stage 2, once its tiles are lifted: fuse, place, and turn the blocks
    that destroyed corrosion into score blocks.
*/
static bool fuse_and_place(automata_t *a, events_t *events)
{
    moving_t *m = &a->moving;
    if (!find_victims(a) || !fuse(a, events) || !place(a)) return false;
    for (size_t i = 0; i < m->ate_count; i++) {
        if (!convert(a, m->lifted[m->ate_corrosion[i]].to, T_SCORE, events)) return false;
    }
    return true;
}


/*
    The phase: split the winners into stages, move stage 1, then lift stage 2, fuse and place it.
*/
bool move_tiles(automata_t *a, events_t *events)
{
    if (a->wishes.count == 0) return true;
    if (!split_stages(a)) return false;
    if (!lift(a, false) || !place(a)) return false;     // stage 1
    return lift(a, true) && fuse_and_place(a, events);  // stage 2
}


/*
    A stage 2 of a single tile: the block is the only lifted tile, so it fuses exactly as a
    block moved by a tick would, with no other block to share a far victim with.
*/
bool move_fusion_block(automata_t *a, pos_t from, pos_t to, dir_t dir, events_t *events)
{
    moving_t *m = &a->moving;
    lifted_t *grown = reserve(m->lifted, &m->lifted_cap, 1, sizeof *grown);
    if (grown == nullptr) return false;
    m->lifted = grown;
    m->lifted[0] = (lifted_t){ .to = to, .tile = T_FUSION, .dir = dir };
    m->lifted_count = 1;
    return world_set(&a->world, from, T_EMPTY) && fuse_and_place(a, events);
}


void moving_free(moving_t *moving)
{
    free(moving->group);
    free(moving->late);
    free(moving->lifted);
    hmap_free(&moving->seen);
    hmap_free(&moving->near);
    free(moving->far);
    hmap_free(&moving->far_index);
    free(moving->ate_corrosion);
    *moving = (moving_t){ 0 };
}
