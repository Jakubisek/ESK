#include "automata/hmap.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

constexpr size_t HMAP_MIN_CAP = 8;


// splitmix64 without state increment
static uint64_t mix(uint64_t key) {
    key = (key ^ (key >> 30)) * 0xbf58476d1ce4e5b9;
    key = (key ^ (key >> 27)) * 0x94d049bb133111eb;
    return key ^ (key >> 31);
}


static size_t home_slot(const hmap_t *map, uint64_t key)
{
    return (size_t)mix(key) & (map->cap - 1);
}


static size_t distance(const hmap_t *map, size_t from, size_t to)
{
    return (to - from) & (map->cap - 1);
}


// the slot holding `key`, or the empty slot where it would go
static size_t find_slot(const hmap_t *map, uint64_t key)
{
    size_t slot = home_slot(map, key);
    while (map->used[slot] && map->keys[slot] != key) {
        slot = (slot + 1) & (map->cap - 1);
    }
    return slot;
}


// allocates `cap` empty slots into `map`, with no change to `count`
static bool alloc_slots(hmap_t *map, size_t cap)
{
    map->keys = malloc(cap * sizeof *map->keys);
    map->values = malloc(cap * sizeof *map->values);
    map->used = calloc(cap, sizeof *map->used);
    map->cap = cap;
    if (map->keys == nullptr || map->values == nullptr || map->used == nullptr) {
        free(map->keys);
        free(map->values);
        free(map->used);
        map->keys = nullptr;
        map->values = nullptr;
        map->used = nullptr;
        map->cap = 0;
        return false;
    }
    return true;
}


static bool fits(size_t count, size_t cap)
{
    return count <= cap / 4 * 3;
}


// moves all entries into a map with twice the slots
static bool grow(hmap_t *map)
{
    if (map->cap > SIZE_MAX / 2 / sizeof(uint64_t)) return false;

    hmap_t bigger = { .count = map->count };
    if (!alloc_slots(&bigger, map->cap * 2)) return false;

    for (size_t i = hmap_next(map, 0); i < map->cap; i = hmap_next(map, i + 1)) {
        size_t slot = find_slot(&bigger, map->keys[i]);
        bigger.keys[slot] = map->keys[i];
        bigger.values[slot] = map->values[i];
        bigger.used[slot] = 1;
    }
    hmap_free(map);
    *map = bigger;
    return true;
}


bool hmap_init(hmap_t *map, size_t min_count)
{
    size_t cap = HMAP_MIN_CAP;
    while (!fits(min_count, cap)) {
        if (cap > SIZE_MAX / 2 / sizeof(uint64_t)) {
            *map = (hmap_t){ 0 };
            return false;
        }
        cap *= 2;
    }
    map->count = 0;
    return alloc_slots(map, cap);
}


void hmap_free(hmap_t *map)
{
    free(map->keys);
    free(map->values);
    free(map->used);
    *map = (hmap_t){ 0 };
}


bool hmap_get(const hmap_t *map, uint64_t key, uint64_t *value)
{
    if (map->cap == 0) return false;

    size_t slot = find_slot(map, key);
    if (!map->used[slot]) return false;
    if (value != nullptr) *value = map->values[slot];
    return true;
}


bool hmap_put(hmap_t *map, uint64_t key, uint64_t value)
{
    if (map->cap == 0 && !hmap_init(map, 0)) return false;

    size_t slot = find_slot(map, key);
    if (map->used[slot]) {
        map->values[slot] = value;
        return true;
    }
    if (!fits(map->count + 1, map->cap)) {
        if (!grow(map)) return false;
        slot = find_slot(map, key);
    }
    map->keys[slot] = key;
    map->values[slot] = value;
    map->used[slot] = 1;
    map->count++;
    return true;
}


bool hmap_remove(hmap_t *map, uint64_t key)
{
    if (map->cap == 0) return false;

    size_t hole = find_slot(map, key);
    if (!map->used[hole]) return false;

    // keep filling the hole with a later entry whose search passes it;
    // that entry's old slot becomes the new hole
    size_t next = hole;
    while (true) {
        next = (next + 1) & (map->cap - 1);
        if (!map->used[next]) break;

        size_t home = home_slot(map, map->keys[next]);
        if (distance(map, home, next) >= distance(map, hole, next)) {
            map->keys[hole] = map->keys[next];
            map->values[hole] = map->values[next];
            hole = next; // the hole moves to where the entry was
        }
    }
    map->used[hole] = 0;
    map->count--;
    return true;
}


void hmap_clear(hmap_t *map)
{
    if (map->cap > 0) memset(map->used, 0, map->cap * sizeof *map->used);
    map->count = 0;
}


size_t hmap_next(const hmap_t *map, size_t slot)
{
    while (slot < map->cap && !map->used[slot]) slot++;
    return slot;
}
