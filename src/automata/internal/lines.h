#ifndef LINES_H
#define LINES_H

#include "automata/internal/world.h"

/**
    @file
    Lines through warp space: own space, next cells and corridors (see "Space" in
    docs/rules.md, and "Warp block" for a corridor that leads all the way around the world).
*/


/**
 * Says whether a cell touches a warp block: a warp block is on one of its four sides. A tile
 * in such a cell stands where an empty cell would be warp space (see "Generators" in
 * docs/rules.md).
 *
 * @param world the world
 * @param pos any position
 * @return true if a warp block is next to the cell
 */
bool line_touches_warp(const world_t *world, pos_t pos);


/**
 * Says whether a cell is warp space: empty, with a warp block on one of its four sides.
 *
 * @param world the world
 * @param pos any position
 * @return true for warp space
 * @note it is possible to reach a state where a warpable tile is directly next to a warp tile,
 *       which breaks a line of warp space next to a line of warp
 */
bool line_pos_in_wspace(const world_t *world, pos_t pos);


/**
 * Finds the next cell along a line, as seen by a tile at `from`: the neighbour for a
 * tile that is not warpable, the first cell beyond any warp space for one that is.
 *
 * @param world the world
 * @param from where the search starts
 * @param dir the direction of the line
 * @param warpable whether the searching tile is warpable
 * @param next receives the cell found
 * @return true if a cell was found, false if the search came back to `from`
 */
bool line_ahead(const world_t *world, pos_t from, dir_t dir, bool warpable, pos_t *next);

#endif // LINES_H
