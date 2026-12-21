#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <stdint.h>

#include "automata/automata.h"

/**
    @file
    Small helpers shared by the files of the automata.
*/


/**
 * Packs a position into one number, the key of the cell in a hash map: y in the high half,
 * x in the low half. Different positions always give different keys.
 *
 * @param pos any position
 * @return its key
 */
static inline uint64_t pos_key(pos_t pos)
{
    return ((uint64_t)pos.y << 32) | pos.x;
}


/**
 * Unpacks a key made by pos_key().
 *
 * @param key a key
 * @return the position it was made from
 */
static inline pos_t key_pos(uint64_t key)
{
    return (pos_t){ (coord_t)key, (coord_t)(key >> 32) };
}


/**
 * Says whether two positions are the same cell (both already wrapped).
 *
 * @param a a position
 * @param b another position
 * @return true if they are equal
 */
static inline bool pos_equal(pos_t a, pos_t b)
{
    return a.x == b.x && a.y == b.y;
}


/**
 * Grows an array to hold at least `need` items, doubling its capacity as often as needed.
 *
 * @param items the array (nullptr for none yet)
 * @param cap its capacity in items, updated when it grows
 * @param need how many items it must hold, at least 1
 * @param item_size the size of one item in bytes
 * @return the array, which may have moved, or nullptr if memory ran out (the old array is
 *         then untouched and still belongs to the caller)
 */
void *reserve(void *items, size_t *cap, size_t need, size_t item_size);

#endif // UTIL_H
