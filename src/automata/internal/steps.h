#ifndef STEPS_H
#define STEPS_H

#include "automata/automata.h"
#include "automata/internal/bodies.h"
#include "automata/internal/cost.h"
#include "automata/internal/hmap.h"
#include "automata/internal/world.h"

/**
    @file
    Steps: what would happen if a mover (a body, or a loose tile) moved one cell. A step lists
    every tile that would move and where it would land, and has a cost, or it is impossible.
    The later phases only ever read steps: gating and wishes compare their costs, contests
    their tiles, and moving applies them.

    A step starts with the mover's tiles, and every moving tile looks for the cell ahead of it:
    - a tile that is not warpable sees its real neighbour (it moves through warp space cell by
        cell),
    - a warpable tile looks through warp space, whether it is loose or a body member. A member
        whose real neighbour is warp space so jumps the corridor, while the rest of its body
        moves one real cell: its bonds cannot follow, and it leaves the body (bonds form anew
        each tick, between tiles that really touch). Anywhere else, the cell beyond warp space
        is the real neighbour, and the body moves as one.

    What it finds there decides what happens:
    - an empty cell, or a tile that is already moving: nothing more,
    - ahead of a moving fusion block, a fusible tile: that tile is the fusion block's victim,
        and the push ends there; a tile that is not fusible but movable is pushed; a tile that
        is neither makes the step impossible,
    - ahead of any other tile, a tile that is not movable makes the step impossible (score and
        border stop every push but the player's); any other tile is pushed, and if it belongs to
        a body, the whole body is pushed with it.
    A step is also impossible if a search through warp space comes back to where it started
    (a corridor around the whole world).

    During one tick, every tile moves at most one cell in its own space: its real neighbour, or
    the first cell beyond warp space, which can be several real cells away. Tiles may pass
    through the same warp space in one tick (two corridors crossing), but no two tiles ever land
    on the same cell. Within one step that cannot happen: all its tiles move the same way, each
    along its own line, and on a line every tile lands at or before the next tile ahead of it,
    because warp space ends at the first tile. Debug builds check it anyway, as an assertion: if
    it ever fails, the rules need correcting, not this code. Tiles of different steps can want
    the same cell; that is a contest between the steps, decided by a later phase.

    Every moving fusion block has a near victim (the tile it moves onto, if that is not moving)
    and may have a far victim (the next real cell, if it holds a fusible tile that is not
    moving). The cost of a step is the weight of every moving tile and every victim.
*/


/**
    One tile of a step: where it is, and where it would land.
*/
typedef struct {
    pos_t from;
    pos_t to;
} move_t;

/**
    One step, as built by steps_build(). Its moves are kept in the steps' shared array.
*/
typedef struct {
    bool possible;      ///< false: the mover cannot move this way (no moves, no cost)
    dir_t dir;          ///< the direction of the step
    cost_t cost;        ///< the weight of every moving tile and every victim
    size_t first;       ///< its moves are moves[first] up to moves[first + count - 1]
    size_t count;       ///< how many tiles move
    size_t own;         ///< the first own moves are the mover's tiles, the rest are carried along
} step_t;

/**
    The steps built in one tick, in the order they were built.
*/
typedef struct {
    step_t *items;
    size_t count;
    size_t cap;
    move_t *moves;      ///< the moves of every step, step after step
    size_t moves_count;
    size_t moves_cap;
    hmap_t member;      ///< scratch: cell -> 1 + the number of the step it last joined
    hmap_t landing;     ///< scratch, debug builds only: cell -> 1 + the step that last landed there
} steps_t;


/**
    The steps of one tick, cached by mover and direction (see step_of()), together with what the
    "bonded first, then fusion" retries need.
*/
typedef struct {
    steps_t built;          ///< every step built this tick
    hmap_t by_mover[4];     ///< per direction: the mover's key -> its step's number
    cut_bodies_t cut[4];    ///< per direction: the bodies with bonds cut, for the retries
    pos_t *start;           ///< scratch: the mover of a retry
    size_t start_cap;
} step_cache_t;


/**
 * Gives the step of a mover: the body that holds `cell`, or the tile there if it is loose.
 * The step is built the first time it is asked for and cached for the rest of the tick.
 *
 * Bonded first, then fusion: if the step is impossible with all bonds intact, it is tried
 * again with the bodies whose fusion blocks ignore their bond to the bonding block directly
 * ahead of them. The mover of that retry is the cut bodies of the mover's force blocks (or the
 * mover's own tiles, if it has no force block), and whatever the retry gives is the step. The
 * cut bodies are split from the tick's bodies only where the retry looks (cut_bodies_find()).
 *
 * @param a the automata, with this tick's bodies built (find_bodies())
 * @param cell any tile of the mover
 * @param dir the direction of the step
 * @param step receives the step's number in a->steps.built
 * @return true on success, also for an impossible step; false only if memory ran out
 */
bool step_of(automata_t *a, pos_t cell, dir_t dir, size_t *step);


/**
 * Forgets every step and every cut body. Cached steps depend on the bodies they were
 * built with, so this belongs right after the tick's bodies are built.
 *
 * @param cache the cache
 */
void step_cache_reset(step_cache_t *cache);


/**
 * Releases the memory of the cache, which is left empty.
 *
 * @param cache the cache
 */
void step_cache_free(step_cache_t *cache);


/**
 * Builds one step and adds it to the steps.
 *
 * @param world the world
 * @param bodies the tick's own bodies
 * @param cut nullptr to move by the tick's bodies; for a retry, the cut bodies of `dir`, which
 *            are split from `bodies` as the step reaches them
 * @param start the mover's tiles: one loose tile, or every member of one body
 * @param start_count how many tiles `start` has
 * @param dir the direction of the step
 * @param steps where to add the step
 * @param built receives the step's number (its index in steps->items)
 * @return true on success, also for a step that turned out impossible; false only if memory
 *         ran out (no step is added then)
 */
bool steps_build(const world_t *world, const bodies_t *bodies, cut_bodies_t *cut, const pos_t *start,
                 size_t start_count, dir_t dir, steps_t *steps, size_t *built);


/**
 * The moves of a step.
 *
 * @param steps the steps
 * @param step a step number below steps->count
 * @return the first of steps->items[step].count moves
 */
const move_t *steps_moves(const steps_t *steps, size_t step);


/**
 * Forgets every step, keeping the memory for the next tick.
 *
 * @param steps the steps
 */
void steps_reset(steps_t *steps);


/**
 * Releases the memory of the steps, which are left empty.
 *
 * @param steps the steps
 */
void steps_free(steps_t *steps);

#endif // STEPS_H
