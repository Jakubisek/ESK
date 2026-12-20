#ifndef INTERACT_H
#define INTERACT_H

#include "automata/automata.h"

/**
    @file
    The first phase of a tick: finding every pair of force blocks that act on each other.

    Two force blocks interact along a line, in their own space (across warp space):
    - repulsion: two of the same kind touching,
    - attraction: two of opposite kinds with exactly one empty cell between them
    In all other cases, there is no interaction.

    The canonical orientation of a pair of interacting force blocks is left-right or top-bottom.
    In a warp space corridor that wraps around the whole world, two blocks alone in it are next to
    each other across both of their gaps, which means interaction in both directions.
*/

/**
    The two kinds of interaction, neither is stronger. The kind only matters for ties in gating
    and for the attraction fallback, which repulsion does not have.
*/
typedef enum {
    FORCE_REPULSION,
    FORCE_ATTRACTION,
} force_t;

/**
    One pair of force blocks acting on each other this tick. `a` is the block that found the
    pair by looking right or down, `b` the block it found. The two directions are where each
    block would step because of this pair: apart for repulsion, towards each other for
    attraction. Whether either of them actually does is decided by the later phases.
*/
typedef struct {
    force_t force;
    pos_t a, b;
    dir_t step_a, step_b;
} interaction_t;

/**
    The list of interactions of one tick, in no particular order. It grows as needed and is
    emptied, not freed, at the start of every tick.
*/
typedef struct {
    interaction_t *items;
    size_t count;
    size_t cap;
} interactions_t;


/**
 * Finds every interaction in the world as it is now and stores the list in the automata,
 * replacing the previous tick's.
 *
 * @param a the automata
 * @return true on success, false if memory ran out (the list is then incomplete)
 */
bool find_interactions(automata_t *a);


/**
 * Releases the memory of a list of interactions, which is left empty.
 *
 * @param list the list
 */
void interactions_free(interactions_t *list);

#endif // INTERACT_H
