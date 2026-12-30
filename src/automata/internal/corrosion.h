#ifndef CORROSION_H
#define CORROSION_H

#include "automata/automata.h"
#include "automata/internal/hmap.h"

/**
    @file
    The eighth and last phase of a tick: corrosion spreading (see "Corrosion" in
    docs/rules.md).

    The search starts from every corrosion tile rather than from every corrodible one: in a
    world filled with matter, the untouched background cells are corrodible matter that is not
    stored anywhere, so only a search outwards from the corrosion finds them. It finds the same
    pairs: every corrodible tile is warpable, and a line search through warp space gives the
    same pair from either end.
*/

/**
    The working memory of corrosion.
*/
typedef struct {
    pos_t *cells;       ///< the cells that become corrosion this tick, each once
    size_t count;
    size_t cap;
    hmap_t seen;        ///< the cells already listed
} corrosion_t;


/**
 * Spreads corrosion one step, and counts every converted tile in the events.
 *
 * @param a the automata, after spawning (spawn())
 * @param events the tick's events, to which the destroyed tiles and the created corrosion are added
 * @return true on success, false if memory ran out (the world may then be half corroded)
 */
bool corrode(automata_t *a, events_t *events);


/**
 * Releases the memory of corrosion.
 *
 * @param corrosion the working memory
 */
void corrosion_free(corrosion_t *corrosion);

#endif // CORROSION_H
