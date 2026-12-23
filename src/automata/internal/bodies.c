#include "automata/internal/bodies.h"
#include "automata/automata.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"
#include "automata/internal/world.h"
#include "automata/tiles.h"

#include <stdlib.h>


// answers if two tiles bond together
static bool bonded(const world_t *world, pos_t a, tile_t ta, pos_t b, tile_t tb, const dir_t *cut)
{
    if (ta != T_BOND) {
        pos_t p = a;
        tile_t t = ta;
        a = b;
        ta = tb;
        b = p;
        tb = t;
    }
    // the ability to create bonds inherently comes from the bonding block the other simply needs to be bondable
    // so two bondable blocks do not bond while touching unless at least one of them is a bonding block 
    if (ta != T_BOND || !tile_is(tb, TAG_BONDABLE)) return false;
    // a bond can only be cut when the bondable tile is a fusion block
    if (cut != nullptr && tb == T_FUSION) {
        // only for those directly ahead of the fusion by cut direction
        pos_t ahead = world_step(world, b, *cut);
        if (ahead.x == a.x && ahead.y == a.y) return false;
    }
    return true;
}


// appends a member to the body being filled and records which body it belongs to
static bool add_member(bodies_t *bodies, size_t *total, pos_t pos, size_t body)
{
    pos_t *members = reserve(bodies->members, &bodies->members_cap, *total + 1, sizeof *members);
    if (members == nullptr) return false;
    bodies->members = members;
    members[(*total)++] = pos;
    return hmap_put(&bodies->index, pos_key(pos), body);
}


/*
    A flood fill from one bonding block that is not in a body yet. The members array is also
    the fill's queue: the body's members are appended as they are found, and the fill walks
    them in order, looking at each member's four real neighbours for new bonds, until it
    reaches the end of what has been found. Then the body is complete, and its members already
    sit together in the array, after every body found before it.

    A bonding block with nothing to bond to ends up as a body of one tile. Loose tiles are not
    stored, so it is taken out again.

    Neighbours are read with world_get(), so a bonding block next to untouched background
    matter bonds to it like to any other matter.
*/
static bool fill_body(bodies_t *bodies, const world_t *world, pos_t start, const dir_t *cut)
{
    size_t body = bodies->count;
    size_t *first = reserve(bodies->first, &bodies->first_cap, body + 2, sizeof *first);
    if (first == nullptr) return false;
    bodies->first = first;
    if (body == 0) first[0] = 0;
    size_t total = first[body];
    if (!add_member(bodies, &total, start, body)) return false;

    for (size_t next = first[body]; next < total; next++) {
        pos_t member = bodies->members[next];
        tile_t member_tile = world_get(world, member);
        for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
            pos_t other = world_step(world, member, d);
            if (hmap_get(&bodies->index, pos_key(other), nullptr)) continue;
            if (!bonded(world, member, member_tile, other, world_get(world, other), cut)) continue;
            if (!add_member(bodies, &total, other, body)) return false;
        }
    }

    if (total - first[body] == 1) {   // a lone bonding block: loose
        hmap_remove(&bodies->index, pos_key(start));
        total--;
    } else {
        bodies->count++;
    }
    first[bodies->count] = total;
    return true;
}


// a fill from every bonding block of the world that is not in a body yet (the world keeps their positions)
bool bodies_build(const world_t *world, const dir_t *cut, bodies_t *bodies)
{
    hmap_clear(&bodies->index);
    bodies->count = 0;
    size_t *first = reserve(bodies->first, &bodies->first_cap, 1, sizeof *first);
    if (first == nullptr) return false;
    bodies->first = first;
    first[0] = 0;

    size_t cursor = 0;
    pos_t pos;
    while (world_next_of(world, T_BOND, &cursor, &pos)) {
        if (hmap_get(&bodies->index, pos_key(pos), nullptr)) continue;
        if (!fill_body(bodies, world, pos, cut)) return false;
    }
    return true;
}


/*
    Cutting bonds can only split a body, never join two: every bond that survives the cut was
    a bond of the tick's bodies already. So the cut bodies of one tick body are found by fills
    from its own bonding blocks alone, and they never reach outside it.
*/
static bool split_body(cut_bodies_t *cut, const world_t *world, const bodies_t *tick, size_t body, dir_t dir)
{
    const pos_t *members = bodies_members(tick, body);
    for (size_t i = 0; i < bodies_size(tick, body); i++) {
        if (world_get(world, members[i]) != T_BOND || hmap_get(&cut->bodies.index, pos_key(members[i]), nullptr)) continue;
        if (!fill_body(&cut->bodies, world, members[i], &dir)) return false;
    }
    return true;
}


bool cut_bodies_find(cut_bodies_t *cut, const world_t *world, const bodies_t *tick, dir_t dir, pos_t pos,
                     size_t *body, bool *found)
{
    *found = false;
    size_t tick_body;
    if (!bodies_find(tick, pos, &tick_body)) return true;   // loose stays loose

    if (tick_body >= cut->split_count) {
        bool *grown = reserve(cut->split, &cut->split_cap, tick_body + 1, sizeof *grown);
        if (grown == nullptr) return false;
        cut->split = grown;
        for (size_t b = cut->split_count; b <= tick_body; b++) cut->split[b] = false;
        cut->split_count = tick_body + 1;
    }
    if (!cut->split[tick_body]) {
        if (!split_body(cut, world, tick, tick_body, dir)) return false;
        cut->split[tick_body] = true;
    }
    *found = bodies_find(&cut->bodies, pos, body);
    return true;
}


void cut_bodies_reset(cut_bodies_t *cut)
{
    hmap_clear(&cut->bodies.index);
    cut->bodies.count = 0;
    cut->split_count = 0;
}


void cut_bodies_free(cut_bodies_t *cut)
{
    bodies_free(&cut->bodies);
    free(cut->split);
    *cut = (cut_bodies_t){ 0 };
}


/*
    The bodies are rebuilt from the whole world, so the log of written cells is not needed:
    it is cleared, so that it only ever holds what changed since the last bodies were found.
    TODO: kept bodies will read the log to rebuild only the bodies near a change
*/
bool find_bodies(automata_t *a)
{
    world_clear_written(&a->world);
    return bodies_build(&a->world, nullptr, &a->bodies);
}


bool bodies_find(const bodies_t *bodies, pos_t pos, size_t *body)
{
    uint64_t value;
    if (!hmap_get(&bodies->index, pos_key(pos), &value)) return false;
    if (body != nullptr) *body = (size_t)value;
    return true;
}


// the first member of a body is the one the walk started from, which is as good as any other
pos_t bodies_mover(const bodies_t *bodies, pos_t pos)
{
    size_t body;
    return bodies_find(bodies, pos, &body) ? bodies_members(bodies, body)[0] : pos;
}


size_t bodies_size(const bodies_t *bodies, size_t body)
{
    return bodies->first[body + 1] - bodies->first[body];
}


const pos_t *bodies_members(const bodies_t *bodies, size_t body)
{
    return &bodies->members[bodies->first[body]];
}


void bodies_free(bodies_t *bodies)
{
    hmap_free(&bodies->index);
    free(bodies->members);
    free(bodies->first);
    *bodies = (bodies_t){ 0 };
}
