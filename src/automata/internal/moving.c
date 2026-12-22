#include "automata/internal/moving.h"
#include "automata/internal/contests.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/util.h"
#include "automata/internal/wishes.h"
#include "automata/internal/world.h"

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
    const contests_t *c = &a->contests;
    for (size_t i = 0; i < c->carries_count; i++) {
        size_t carrier = c->carries[i].carrier, carried = c->carries[i].carried;
        if (won(a, carrier) && won(a, carried)) group[motion_of(group, carrier)] = motion_of(group, carried);
    }

    // then every carry between two winners joins their motions
    for (size_t w = 0; w < count; w++) {
        if (!won(a, w)) continue;
        size_t moves_count;
        const move_t *moves = moves_of(a, w, &moves_count);
        for (size_t i = 0; i < moves_count; i++) {
            // motion is late as soon as one of its wishes moves a fusion block
            if (world_get(&a->world, moves[i].from) == T_FUSION) {
                late[motion_of(group, w)] = true;
                break;
            }
        }
    }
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

            m->lifted[m->lifted_count++] = (lifted_t){ .to = moves[i].to, .tile = world_get(&a->world, moves[i].from) };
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


bool move_tiles(automata_t *a)
{
    if (a->wishes.count == 0) return true;
    if (!split_stages(a)) return false;
    if (!lift(a, false) || !place(a)) return false;     // stage 1
    if (!lift(a, true) || !place(a)) return false;      // stage 2
    return true;
}


void moving_free(moving_t *moving)
{
    free(moving->group);
    free(moving->late);
    free(moving->lifted);
    hmap_free(&moving->seen);
    *moving = (moving_t){ 0 };
}
