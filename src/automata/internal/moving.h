#ifndef MOVING_H
#define MOVING_H

#include "automata/automata.h"
#include "automata/internal/hmap.h"

/**
    @file
    The sixth phase of a tick: moving the tiles of every wish that won its contests.

    The winners move in two stages. Stage 2 holds every winner whose step moves a fusion block,
    and every winner that is one motion with one of those (a motion always moves in one stage);
    stage 1 holds all the others. Winners only share tiles when they are one motion, so the
    motions are found from the carries the contests noted, without any search.

    Each stage moves all its tiles at once: every tile is first lifted (read, and its cell
    emptied), and only then placed on its landing cell, so the order of the moves never
    matters. A tile that several winners of one motion move is moved once.

    TODO: stage 2 does not fuse yet (next patch); until then a fusion block must not land on
    anything.
*/

/**
    One lifted tile, waiting to be placed.
*/
typedef struct {
    pos_t to;           ///< where it lands
    tile_t tile;        ///< what it is
} lifted_t;

/**
    The working memory of the moving phase.
*/
typedef struct {
    size_t *group;      ///< per wish: another wish of its motion (a union find forest)
    size_t group_cap;
    bool *late;         ///< per wish: whether it moves in stage 2 (meaningful for winners only)
    size_t late_cap;
    lifted_t *lifted;   ///< the tiles of the stage being moved
    size_t lifted_count;
    size_t lifted_cap;
    hmap_t seen;        ///< the cells already lifted in the stage being moved
} moving_t;


/**
 * Moves the tiles of every wish that won its contests.
 *
 * @param a the automata, with this tick's contests held (hold_contests())
 * @return true on success, false if memory ran out (the world may then be half moved)
 */
bool move_tiles(automata_t *a);


/**
 * Releases the memory of the moving phase.
 *
 * @param moving the working memory
 */
void moving_free(moving_t *moving);

#endif // MOVING_H
