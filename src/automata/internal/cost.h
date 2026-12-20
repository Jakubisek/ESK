#ifndef COST_H
#define COST_H

#include "automata/tiles.h"

/**
    @file
    The cost of a step: the weights of everything it moves and destroys. Heavy and light tiles
    are counted separately, and two costs compare heavy tiles first: light tiles only decide
    when the heavy counts are equal, so no number of light tiles ever outweighs a heavy tile.

    A count can only reach the end of its range by counting more tiles than any world can
    hold, so in practice every cost is exact. The addition still stays at the largest value
    instead of wrapping around, so that the arithmetic is defined for any input.
*/
typedef struct {
    uint64_t heavy;     ///< heavy tiles moved or destroyed
    uint64_t light;     ///< light tiles moved or destroyed
} cost_t;


/**
 * The cost a single tile adds to a step.
 *
 * @param tile any tile
 * @return one heavy, one light, or nothing for a tile of no weight
 */
static inline cost_t cost_of(tile_t tile)
{
    switch (tile_weight(tile)) {
        case WEIGHT_HEAVY: return (cost_t){ .heavy = 1 };
        case WEIGHT_LIGHT: return (cost_t){ .light = 1 };
        default:           return (cost_t){ 0 };
    }
}


// adds two counts, staying at UINT64_MAX instead of wrapping around
static inline uint64_t cost_count_add(uint64_t a, uint64_t b)
{
    return a > UINT64_MAX - b ? UINT64_MAX : a + b;
}


/**
 * Adds two costs.
 *
 * @param a a cost
 * @param b another cost
 * @return their sum, each count staying at its largest value instead of wrapping around
 */
static inline cost_t cost_add(cost_t a, cost_t b)
{
    return (cost_t){ cost_count_add(a.heavy, b.heavy), cost_count_add(a.light, b.light) };
}


/**
 * Compares two costs, heavy tiles first.
 *
 * @param a a cost
 * @param b another cost
 * @return negative if a is cheaper than b, 0 if they are equal, positive if a is dearer
 */
static inline int cost_compare(cost_t a, cost_t b)
{
    if (a.heavy != b.heavy) return a.heavy < b.heavy ? -1 : 1;
    if (a.light != b.light) return a.light < b.light ? -1 : 1;
    return 0;
}

#endif // COST_H
