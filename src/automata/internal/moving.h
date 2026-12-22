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

    Fusion happens in stage 2, between lifting and placing, so it sees the world after stage 1,
    with the tiles of stage 2 lifted: a tile that stage 1 moved in front of a fusion block is a
    victim, and a tile moving away in stage 2 is not. For every moving fusion block:
    - its near victim is the cell it lands on, if that holds a fusible tile,
    - its far victim is the next cell in the same direction, if the block has a near victim
        and that cell holds a fusible tile too.
    Every near victim is destroyed. A far victim of exactly one fusion block, that is not a
    near victim itself, turns into the recipe product of the pair (near, far), if the pair has
    a recipe (tile_recipe()); otherwise it stays. A fusion block that destroyed corrosion
    becomes a score block once placed. Every destroyed, created and converted tile is counted
    in the tick's events.
*/

/**
    One lifted tile, waiting to be placed.
*/
typedef struct {
    pos_t to;           ///< where it lands
    tile_t tile;        ///< what it is
    dir_t dir;          ///< the way it moves
} lifted_t;

/**
    A far victim, and the fusion blocks that reach it.
*/
typedef struct {
    pos_t at;           ///< the far victim's cell
    tile_t near;        ///< the near victim in front of it (for a single block, the recipe's other half)
    size_t blocks;      ///< how many fusion blocks have it as their far victim
} far_t;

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
    hmap_t near;        ///< stage 2: a near victim's cell -> the victim tile
    far_t *far;         ///< stage 2: every far victim
    size_t far_count;
    size_t far_cap;
    hmap_t far_index;   ///< stage 2: a far victim's cell -> its number in far
    size_t *ate_corrosion;  ///< stage 2: the lifted fusion blocks that destroyed corrosion
    size_t ate_count;
    size_t ate_cap;
} moving_t;


/**
 * Moves the tiles of every wish that won its contests, and fuses.
 *
 * @param a the automata, with this tick's contests held (hold_contests())
 * @param events the tick's events, to which every destroyed and created tile is added
 * @return true on success, false if memory ran out (the world may then be half moved)
 */
bool move_tiles(automata_t *a, events_t *events);


/**
 * Moves one fusion block one cell, fusing on the way exactly as stage 2 of a tick would (the
 * player's push of a fusion block). The cell it moves to must hold nothing or a fusible tile.
 *
 * @param a the automata
 * @param from where the block is
 * @param to the real neighbour it moves to
 * @param dir the direction of the move
 * @param events the events, to which every destroyed and created tile is added
 * @return true on success, false if memory ran out (the world may then be half changed)
 */
bool move_fusion_block(automata_t *a, pos_t from, pos_t to, dir_t dir, events_t *events);


/**
 * Releases the memory of the moving phase.
 *
 * @param moving the working memory
 */
void moving_free(moving_t *moving);

#endif // MOVING_H
