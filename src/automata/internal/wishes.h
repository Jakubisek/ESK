#ifndef WISHES_H
#define WISHES_H

#include "automata/automata.h"
#include "automata/internal/arrows.h"
#include "automata/internal/hmap.h"

/**
    @file
    The fourth phase of a tick: deciding which way every mover (a body, or a loose tile)
    wishes to step. Whether a wish comes true is decided later, by the contests.

    Gating: every interaction asks for the steps of its two movers, each in the direction the
    interaction pushes or pulls it (both are in the step cache from then on), and decides which
    of them keeps an arrow:
    - a mover whose step is impossible never keeps one,
    - otherwise a mover keeps it if its step is cheaper than its partner's, or if its partner
        cannot step at all,
    - on an exact tie, both keep it in a repulsion (they move apart, so there is nothing to
        decide); in an attraction only the block of the lighter kind keeps it, and nobody does
        if both kinds weigh the same (a symmetric pair cannot pick a side).
    A kept arrow points the way the mover would step and weighs as much as the partner's step
    costs, or is immovable if the partner's step is impossible. Both blocks of an interaction
    may belong to one body; then both arrows, if kept, go to that body.

    Every mover sums its arrows and resolves them to at most one direction (see arrows.h). Its
    wish is its step in that direction.

    TODO: the attraction fallback
*/

/**
    One mover's wish: the step it wants to take this tick.
*/
typedef struct {
    pos_t mover;        ///< the mover's first tile (bodies_mover())
    dir_t dir;          ///< the direction of the step
    size_t step;        ///< the step's number in the step cache (a->steps.built)
} wish_t;

/**
    The arrows of one mover, while they are being summed.
*/
typedef struct {
    pos_t mover;        ///< the mover's first tile (bodies_mover())
    arrows_t arrows;    ///< its arrows so far
} pulled_t;

/**
    The wishes of one tick, and the arrows they were resolved from. Both lists are emptied, not
    freed, at the start of every tick.
*/
typedef struct {
    hmap_t index;           ///< mover's first tile -> its number in pulled
    pulled_t *pulled;       ///< every mover that has at least one arrow
    size_t pulled_count;
    size_t pulled_cap;
    wish_t *items;          ///< every mover that has a wish, in no particular order
    size_t count;
    size_t cap;
} wishes_t;


/**
 * Decides the wishes of this tick and stores them in the automata, replacing the previous
 * tick's.
 *
 * @param a the automata, with this tick's bodies (find_bodies()) and interactions
 *          (find_interactions()) found, and its step cache reset after the bodies
 * @return true on success, false if memory ran out (the wishes are then incomplete)
 */
bool decide_wishes(automata_t *a);


/**
 * Releases the memory of the wishes, which are left empty.
 *
 * @param wishes the wishes
 */
void wishes_free(wishes_t *wishes);

#endif // WISHES_H
