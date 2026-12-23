#ifndef HMAP_H
#define HMAP_H

#include <stddef.h>
#include <stdint.h>

/**
    A hash map from uint64_t keys to uint64_t values, private to the automata.

    Open addressing with linear probing: the map is three parallel arrays of `cap`
    slots, and slot i holds an entry when used[i] is 1. A key starts looking at the
    slot picked by its hash and moves to the next slot (wrapping around) on a
    collision. Every one of the 2^64 key values is a valid key, which is why
    occupancy is kept in `used` instead of reserving a key that means "empty".

    The map grows (doubles) before it gets more than 3/4 full, so there is always
    an empty slot and every search ends.

    A zero-initialized map (hmap_t map = { 0 };) is a valid empty map: it allocates
    on the first hmap_put(), so hmap_init() is only needed to reserve room up front.
*/
typedef struct {
    uint64_t *keys;
    uint64_t *values;
    uint8_t *used;      ///< 1 where the slot holds an entry
    size_t cap;         ///< number of slots, always a power of two
    size_t count;       ///< number of entries
} hmap_t;


/**
 * Prepares an empty map.
 *
 * @param map the map to initialize (its previous contents are ignored)
 * @param min_count how many entries the map should hold before it first grows
 * @return true on success, false if memory could not be allocated (the map is then empty
 *         and can still be passed to hmap_free())
 */
bool hmap_init(hmap_t *map, size_t min_count);


/**
 * Releases the memory of the map, which is left empty.
 *
 * @param map an initialized map
 */
void hmap_free(hmap_t *map);


/**
 * How many bytes the map holds allocated (its slots, used or not).
 *
 * @param map the map
 * @return the bytes, 0 for a map that never stored anything
 */
size_t hmap_memory(const hmap_t *map);


/**
 * Looks up a key.
 *
 * @param map the map to search
 * @param key the key to look for
 * @param value receives the value of the key if it is found (may be nullptr)
 * @return true if the key is in the map, false otherwise
 */
bool hmap_get(const hmap_t *map, uint64_t key, uint64_t *value);


/**
 * Inserts a key, or replaces its value if the key is already in the map.
 *
 * @param map the map to update (may grow)
 * @param key the key to insert
 * @param value the value to store with the key
 * @return true on success, false if the map had to grow and memory could not be
 *         allocated (the map is then unchanged)
 */
bool hmap_put(hmap_t *map, uint64_t key, uint64_t value);


/**
 * Removes a key.
 *
 * @param map the map to update
 * @param key the key to remove
 * @return true if the key was in the map, false otherwise
 * @warning moves other entries to different slots: never remove while iterating
 */
bool hmap_remove(hmap_t *map, uint64_t key);


/**
 * Removes all entries and keeps the memory for reuse.
 *
 * @param map the map to empty
 */
void hmap_clear(hmap_t *map);


/**
 * Finds the first slot at or after `slot` that holds an entry, for iterating.
 *
 * @param map the map to iterate
 * @param slot where to start looking
 * @return the index of that slot, or map->cap if there is none
 * @note the order of the entries depends on the history of the map: sort when it matters
 */
size_t hmap_next(const hmap_t *map, size_t slot);

#endif // HMAP_H
