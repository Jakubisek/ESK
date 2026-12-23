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


// a number for a new body: the last one freed, or a new one
static bool new_id(bodies_t *bodies, size_t *id)
{
    if (bodies->free_count > 0) {
        *id = bodies->free_ids[--bodies->free_count];
    } else {
        if (bodies->ids == bodies->slots) {     // an entry never used before
            body_t *grown = reserve(bodies->bodies, &bodies->bodies_cap, bodies->slots + 1, sizeof *grown);
            if (grown == nullptr) return false;
            bodies->bodies = grown;
            bodies->bodies[bodies->slots++] = (body_t){ 0 };
        }
        *id = bodies->ids++;
    }
    bodies->count++;
    return true;
}


/*
    Dissolves a body: its members leave the index and its number goes on the free stack. The
    member array keeps its memory for whichever body gets the number next.
*/
static bool release_id(bodies_t *bodies, size_t id)
{
    size_t *grown = reserve(bodies->free_ids, &bodies->free_cap, bodies->free_count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    bodies->free_ids = grown;
    body_t *body = &bodies->bodies[id];
    for (size_t i = 0; i < body->count; i++) hmap_remove(&bodies->index, pos_key(body->members[i]));
    body->count = 0;
    bodies->free_ids[bodies->free_count++] = id;
    bodies->count--;
    return true;
}


// appends a member to a body and records which body it belongs to
static bool add_member(bodies_t *bodies, size_t id, pos_t pos)
{
    body_t *body = &bodies->bodies[id];
    pos_t *members = reserve(body->members, &body->cap, body->count + 1, sizeof *members);
    if (members == nullptr) return false;
    body->members = members;
    members[body->count++] = pos;
    return hmap_put(&bodies->index, pos_key(pos), id);
}


/*
    A flood fill from one bonding block that is not in a body yet, into a body with a new
    number. The body's member array is also the fill's queue: members are appended as they are
    found, and the fill walks them in order, looking at each member's four real neighbours for
    new bonds, until it reaches the end of what has been found.

    A bonding block with nothing to bond to ends up as a body of one tile. Loose tiles are not
    stored, so the body is dissolved again at once.

    Neighbours are read with world_get(), so a bonding block next to untouched background
    matter bonds to it like to any other matter.
*/
static bool fill_body(bodies_t *bodies, const world_t *world, pos_t start, const dir_t *cut)
{
    size_t id;
    if (!new_id(bodies, &id) || !add_member(bodies, id, start)) return false;

    for (size_t next = 0; next < bodies->bodies[id].count; next++) {
        pos_t member = bodies->bodies[id].members[next];
        tile_t member_tile = world_get(world, member);
        for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
            pos_t other = world_step(world, member, d);
            if (hmap_get(&bodies->index, pos_key(other), nullptr)) continue;
            if (!bonded(world, member, member_tile, other, world_get(world, other), cut)) continue;
            if (!add_member(bodies, id, other)) return false;
        }
    }
    if (bodies->bodies[id].count == 1) return release_id(bodies, id);     // a lone bonding block: loose
    return true;
}


// forgets every body, keeping all the memory, so that numbers start from 0 again
static void clear_bodies(bodies_t *bodies)
{
    hmap_clear(&bodies->index);
    for (size_t id = 0; id < bodies->ids; id++) bodies->bodies[id].count = 0;
    bodies->ids = 0;
    bodies->count = 0;
    bodies->free_count = 0;
}


// a fill from every bonding block of the world that is not in a body yet (the world keeps their positions)
bool bodies_build(const world_t *world, const dir_t *cut, bodies_t *bodies)
{
    clear_bodies(bodies);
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
    clear_bodies(&cut->bodies);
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
    return bodies->bodies[body].count;
}


const pos_t *bodies_members(const bodies_t *bodies, size_t body)
{
    return bodies->bodies[body].members;
}


void bodies_free(bodies_t *bodies)
{
    hmap_free(&bodies->index);
    for (size_t id = 0; id < bodies->slots; id++) free(bodies->bodies[id].members);
    free(bodies->bodies);
    free(bodies->free_ids);
    *bodies = (bodies_t){ 0 };
}
