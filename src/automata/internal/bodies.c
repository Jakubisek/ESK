#include "automata/internal/bodies.h"
#include "automata/automata.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"
#include "automata/internal/world.h"
#include "automata/tiles.h"

#include <stdlib.h>


// answers if two tiles bond together
static bool bonded(const world_t *world, pos_t a, tile_t ta, pos_t b, tile_t tb, const dir_t *cut, bool *any_cut)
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
        if (ahead.x == a.x && ahead.y == a.y) {
            *any_cut = true;
            return false;
        }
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
    A flood fill from every bonding block that is not in a body yet. The members array is
    also the fill's queue: the body's members are appended as they are found, and the fill
    walks them in order, looking at each member's four real neighbours for new bonds, until
    it reaches the end of what has been found. Then the body is complete, and its members
    already sit together in the array.

    A bonding block with nothing to bond to ends up as a body of one tile. Loose tiles are
    not stored, so it is taken out again.

    Neighbours are read with world_get(), so a bonding block next to untouched background
    matter bonds to it like to any other matter.
*/
bool bodies_build(const world_t *world, const dir_t *cut, bodies_t *bodies)
{
    hmap_clear(&bodies->index);
    bodies->count = 0;
    bodies->any_cut = false;
    size_t total = 0;

    world_cursor_t cursor = { 0 };
    pos_t pos;
    tile_t tile;
    while (world_next(world, &cursor, &pos, &tile)) {
        if (tile != T_BOND || hmap_get(&bodies->index, pos_key(pos), nullptr)) continue;

        size_t body = bodies->count;
        size_t *first = reserve(bodies->first, &bodies->first_cap, body + 2, sizeof *first);
        if (first == nullptr) return false;
        bodies->first = first;
        first[body] = total;
        if (!add_member(bodies, &total, pos, body)) return false;

        for (size_t next = first[body]; next < total; next++) {
            pos_t member = bodies->members[next];
            tile_t member_tile = world_get(world, member);
            for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
                pos_t other = world_step(world, member, d);
                if (hmap_get(&bodies->index, pos_key(other), nullptr)) continue;
                if (!bonded(world, member, member_tile, other, world_get(world, other), cut, &bodies->any_cut)) continue;
                if (!add_member(bodies, &total, other, body)) return false;
            }
        }

        if (total - first[body] == 1) {   // a lone bonding block: loose
            hmap_remove(&bodies->index, pos_key(pos));
            total--;
        } else {
            bodies->count++;
        }
        first[bodies->count] = total;
    }
    if (bodies->count == 0) {
        size_t *first = reserve(bodies->first, &bodies->first_cap, 1, sizeof *first);
        if (first == nullptr) return false;
        bodies->first = first;
        first[0] = 0;
    }
    return true;
}


bool find_bodies(automata_t *a)
{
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
