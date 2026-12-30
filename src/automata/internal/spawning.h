#ifndef SPAWNING_H
#define SPAWNING_H

#include "automata/automata.h"
#include "automata/internal/hmap.h"

/**
    @file
    The seventh phase of a tick: generators spawning matter (see "Generators" in
    docs/rules.md).

    Most of the rule is about the snapshot, so the phase is split in two: the candidates are
    found from the snapshot, before moving (find_spawns()), and spawned after it (spawn()).

    All or nothing: spawning only some of a tick's matter would need an order among the
    generators, which no rule gives.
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
