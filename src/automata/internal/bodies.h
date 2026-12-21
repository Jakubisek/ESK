#ifndef BODIES_H
#define BODIES_H

#include "automata/automata.h"
#include "automata/internal/hmap.h"
#include "automata/internal/world.h"

/**
    @file
    The second phase of a tick: finding the bodies, the bonded structures that move as one.

    A bonding block bonds to each of its four real neighbours that is bondable (warp space
    plays no part in bonds). Bonds only ever involve a bonding block: two matter blocks side
    by side do not bond, but a matter block between two bonding blocks bonds to both and so
    joins them. A body is everything connected by bonds. A tile with no bond is loose: it is
    its own body of one tile, and is not stored as a body at all.

    When a step is impossible with all bonds intact, the rules retry it with every fusion
    block ignoring its bond to the bonding block directly ahead of it ("bonded first, then
    fusion"). The same function builds the bodies for that retry (see bodies_build()); the
    tick's own bodies have no cuts.

    TODO: bodies are rebuilt from the world as it is, every tick. They will be kept from tick
    to tick and only updated where cells changed, with this rebuild as the debug check.

    Either way, body numbers carry no meaning for the rules: they depend on history (the order
    of the walk now, splits and merges later), and nothing may depend on them.
*/

/**
    The bodies of the world at one moment. Only bodies of two or more tiles are stored.
*/
typedef struct {
    hmap_t index;       ///< cell -> body number, for every tile in a stored body
    pos_t *members;     ///< the members of every body, body by body
    size_t *first;      ///< body b is members[first[b]] up to members[first[b + 1] - 1]
    size_t count;       ///< how many bodies
    size_t members_cap;
    size_t first_cap;
    bool any_cut;       ///< built with a cut, and at least one bond was actually ignored
} bodies_t;


/**
 * Builds the tick's bodies (no bonds cut) and stores them in the automata, replacing the
 * previous tick's.
 *
 * @param a the automata
 * @return true on success, false if memory ran out (the bodies are then incomplete)
 */
bool find_bodies(automata_t *a);


/**
 * Builds the bodies of the world as it is now, replacing what `bodies` held.
 *
 * @param world the world
 * @param cut nullptr for the bodies as they are; otherwise a direction: every bond from a
 *            fusion block to a bonding block directly ahead of it in that direction is
 *            ignored, for the retry of an impossible step
 * @param bodies where to store the result
 * @return true on success, false if memory ran out (the result is then incomplete)
 */
bool bodies_build(const world_t *world, const dir_t *cut, bodies_t *bodies);


/**
 * Finds the body a cell belongs to.
 *
 * @param bodies the bodies
 * @param pos any cell
 * @param body receives the body's number if there is one (may be nullptr)
 * @return true if the cell is part of a stored body, false if its tile is loose (or empty)
 */
bool bodies_find(const bodies_t *bodies, pos_t pos, size_t *body);


/**
 * The tile a mover is known by: the first member of the body that holds `pos`, or the tile at
 * `pos` itself if it is loose. Every tile of one body gives the same answer, and every phase
 * that keeps something per mover (the step cache, the wishes) uses this, so they all agree on
 * who a mover is.
 *
 * @param bodies the bodies
 * @param pos any cell, already wrapped
 * @return the mover's first tile
 */
pos_t bodies_mover(const bodies_t *bodies, pos_t pos);


/**
 * How many tiles a body has.
 *
 * @param bodies the bodies
 * @param body a body number below bodies->count
 * @return the number of members, at least 2
 */
size_t bodies_size(const bodies_t *bodies, size_t body);


/**
 * The members of a body.
 *
 * @param bodies the bodies
 * @param body a body number below bodies->count
 * @return the first of bodies_size() members, in no particular order
 */
const pos_t *bodies_members(const bodies_t *bodies, size_t body);


/**
 * Releases the memory of the bodies, which are left empty.
 *
 * @param bodies the bodies
 */
void bodies_free(bodies_t *bodies);

#endif // BODIES_H
