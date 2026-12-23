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
    fusion"). Cutting bonds can only split a body, never join two, so the bodies of a retry
    are found only where a retry looks: each tick body is split the first time one of its
    tiles is asked for (cut_bodies_find()). bodies_build() can still build them for the whole
    world at once, which the tests compare against.

    The tick's bodies are kept from tick to tick and only updated where cells changed (see
    find_bodies()); debug builds check every update against a full rebuild. Body numbers carry
    no meaning for the rules: they depend on history (the order of walks, which bodies were
    dissolved before), and nothing may depend on them.
*/

/**
    One body: its members, in its own array, which stays allocated (for the next body to get
    the same number) when the body is dissolved.
*/
typedef struct {
    pos_t *members;     ///< the members, in no particular order
    size_t count;       ///< how many members; 0 while the number is free
    size_t cap;
} body_t;

/**
    The bodies of the world at one moment. Only bodies of two or more tiles are stored.

    Body numbers are reused: a dissolved body's number goes on a stack of free numbers, and a
    new body takes a free number before a new one. So the numbers never exceed the most bodies
    that existed at one time, however long bodies keep splitting and joining.
*/
typedef struct {
    hmap_t index;       ///< cell -> body number, for every tile in a stored body
    body_t *bodies;     ///< by number; a free number has no members
    size_t ids;         ///< numbers handed out so far: every body number is below this
    size_t slots;       ///< entries of bodies ever set up (at least ids): their arrays are kept
    size_t bodies_cap;
    size_t count;       ///< how many bodies exist
    size_t *free_ids;   ///< numbers of dissolved bodies, reused first
    size_t free_count;
    size_t free_cap;
    bool kept;          ///< find_bodies(): the bodies match the world as it was when the log of
                        ///< written cells was last cleared, so they can be updated from the log
    pos_t *seeds;       ///< find_bodies(): scratch, where fills may start
    size_t seeds_count;
    size_t seeds_cap;
} bodies_t;

/**
    The bodies of one retry direction, with bonds cut, found only where they are asked for:
    each tick body is split into its cut bodies the first time one of its tiles is looked up.
*/
typedef struct {
    bodies_t bodies;    ///< the cut bodies found so far
    bool *split;        ///< per tick body: whether it has been split into `bodies` already
    size_t split_count; ///< how many entries of split are meaningful (the others are false)
    size_t split_cap;
} cut_bodies_t;


/**
 * Brings the tick's bodies (no bonds cut) up to date with the world. The first time (and after
 * any failure) they are built from the whole world; after that only near the cells written
 * since: a bond depends only on its two cells, so a body can only change if one of its members
 * or one of their neighbours was written. Every such body is dissolved, new bodies are filled
 * from the bonding blocks around the written cells and in the dissolved bodies, and every
 * other body is kept as it is, number included.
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
 * Finds the cut body a cell belongs to, splitting its tick body first if no tile of that body
 * was looked up yet. A tile that is loose in the tick is loose with bonds cut too.
 *
 * @param cut the cut bodies of `dir` found so far
 * @param world the world
 * @param tick the tick's own bodies, which the cut bodies are split from
 * @param dir the direction of the retry: fusion blocks ignore their bond to the bonding block
 *            directly ahead of them in it
 * @param pos any cell
 * @param body receives the cut body's number, if there is one (in cut->bodies)
 * @param found receives whether the cell is part of a cut body
 * @return true on success, false if memory ran out
 */
bool cut_bodies_find(cut_bodies_t *cut, const world_t *world, const bodies_t *tick, dir_t dir, pos_t pos,
                     size_t *body, bool *found);


/**
 * Forgets every cut body, keeping the memory (the tick's bodies they came from changed).
 *
 * @param cut the cut bodies
 */
void cut_bodies_reset(cut_bodies_t *cut);


/**
 * Releases the memory of the cut bodies, which are left empty.
 *
 * @param cut the cut bodies
 */
void cut_bodies_free(cut_bodies_t *cut);


/**
 * Whether two sets of bodies group exactly the same tiles together, whatever their numbers.
 *
 * @param a one set of bodies
 * @param b the other
 * @return true if every body of one is a body of the other
 */
bool bodies_same(const bodies_t *a, const bodies_t *b);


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
 * Forgets the bodies that hold any of the given cells, as if their tiles were not there. The
 * cache calls it when a region starts replaying: its tiles are hidden from the world's tracked
 * sets (world_hide()), so a full rebuild would not find their bodies either. When the region
 * is dropped, its cells are revealed (world_reveal()), and the next update fills its bodies
 * again.
 *
 * @param bodies the tick's bodies (no bonds cut)
 * @param cells the cells
 * @param count how many there are
 * @return true on success, false if memory ran out (the bodies are then rebuilt in full by the
 *         next find_bodies())
 */
bool bodies_forget(bodies_t *bodies, const pos_t *cells, size_t count);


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
 * @param body the number of an existing body
 * @return the number of members, at least 2
 */
size_t bodies_size(const bodies_t *bodies, size_t body);


/**
 * The members of a body.
 *
 * @param bodies the bodies
 * @param body the number of an existing body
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
