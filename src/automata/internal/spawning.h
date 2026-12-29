#ifndef SPAWNING_H
#define SPAWNING_H

#include "automata/automata.h"
#include "automata/internal/hmap.h"

/**
    @file
    The seventh phase of a tick: generators spawning matter.

    A generator that a winner moves directly away from matter which stays put leaves new matter
    in the cell it vacated, unless it stood in warp space (next to a warp block: the cell it
    leaves becomes warp space, so it opens no gap), or the cell is refilled during the tick (by
    a tile landing there). The matter behind is the one the generator sees, across warp space
    like every warpable tile (rules 3).

    Most of this is about the world before anything moves, so it is split in two: the candidates
    are found from the snapshot, before moving (find_spawns()), and spawned after it (spawn()).

    All or nothing: if a tick has more spawns than the engine's budget allows, none of them
    happen. Spawning only some would need an order among the generators, which no rule gives
    (and any order, such as by position, would depend on where the machine stands); this way a
    machine can be built to survive a tick without spawns.
*/

/**
    The working memory of spawning: the candidates of this tick, and every tile the winners
    move, which the grab needs too.
*/
typedef struct {
    pos_t *candidates;  ///< the cells generators vacate, each once
    size_t count;
    size_t cap;
    hmap_t seen;        ///< the candidates, to count each once
    hmap_t moved;       ///< every tile the winners move (its cell before moving)
    bool refused;       ///< spawn(): the budget refused this tick's spawns
} spawning_t;


/**
 * Finds the cells where generators may spawn this tick, from the world before moving, and
 * notes every tile the winners move.
 *
 * @param a the automata, with this tick's contests held (hold_contests()) and nothing moved yet
 * @return true on success, false if memory ran out
 */
bool find_spawns(automata_t *a);


/**
 * Spawns matter in every candidate cell that is still empty after moving, if they all fit
 * the budget, and counts them in the events.
 *
 * @param a the automata, after moving (move_tiles())
 * @param max_spawns the most spawns this tick may have; with more candidates, none spawn
 * @param events the tick's events, to which the spawns and the created matter are added
 * @return true on success, false if memory ran out (the world may then be half spawned)
 */
bool spawn(automata_t *a, uint64_t max_spawns, events_t *events);


/**
 * Releases the memory of spawning.
 *
 * @param spawning the working memory
 */
void spawning_free(spawning_t *spawning);

#endif // SPAWNING_H
