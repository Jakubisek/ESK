#ifndef REGIONS_H
#define REGIONS_H

#include "automata/automata.h"
#include "automata/internal/hmap.h"
#include "automata/internal/world.h"

/**
    @file
    Regions: groups of cells that cannot influence each other. Given a footprint (every cell a
    tile occupied during some stretch of ticks), two footprint cells belong to one region when
    they are at most 2 cells apart in both directions (measured as a square, so diagonals count
    as 1). Two regions are therefore always separated by a band of at least 2 cells that held
    nothing during that stretch, and as long as that band stays empty, no rule reaches across
    it: forces reach at most across one empty cell, rows and bonds need contiguous tiles, and
    a warp corridor cannot cross the band (a warp block beside the band is part of a region,
    and the cells it warps stay within 1 of that region).

    Regions may have any shape: concave, branching, with holes (another region may even sit in
    a hole, separated by its own band).

    TODO: so far only grouping, used by the bench to measure how worlds split into regions;
    periodic regions will be cached and replayed (cache_setup_t)
*/

/**
    A footprint grouped into regions.
*/
typedef struct {
    hmap_t region;      ///< footprint cell -> its region's number
    size_t count;       ///< how many regions
    size_t *sizes;      ///< per region: how many footprint cells it has
    size_t sizes_cap;
    size_t *parent;     ///< scratch: union find over the footprint cells
    size_t parent_cap;
    size_t *number;     ///< scratch: per group root, its region's number (SIZE_MAX until given)
    size_t number_cap;
} regions_t;


/**
 * Groups a footprint into regions, replacing any previous grouping.
 *
 * @param regions the regions
 * @param world the world (for its size: distances wrap around the torus)
 * @param footprint the footprint cells, each at most once
 * @param count how many there are
 * @return true on success, false if memory ran out
 */
bool regions_group(regions_t *regions, const world_t *world, const pos_t *footprint, size_t count);


/**
 * Finds the region a cell belongs to.
 *
 * @param regions the regions
 * @param pos any cell, already wrapped
 * @param region receives the region's number, if the cell is part of the footprint (may be nullptr)
 * @return whether it is
 */
bool regions_find(const regions_t *regions, pos_t pos, size_t *region);


/**
 * Releases the memory of the regions, which are left empty.
 *
 * @param regions the regions
 */
void regions_free(regions_t *regions);

#endif // REGIONS_H
