/*
    Tests for automata/hmap: a long sequence of random operations is applied both to
    the map and to a plain array that serves as the reference, and the two are
    compared after every step. Keys come from a small pool, so that the same keys
    are inserted, replaced and removed over and over, but the pool is spread over
    the whole 64-bit range and includes the awkward ones (0, UINT64_MAX, packed
    neighbouring positions).
*/
#include <stdio.h>
#include <stdlib.h>

#include "automata/internal/hmap.h"

constexpr size_t POOL_SIZE = 3000;
constexpr size_t STEPS = 400000;

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


// a small deterministic pseudo-random generator (splitmix64)
static uint64_t rng_state = 12345;

static uint64_t rng_next(void)
{
    uint64_t z = (rng_state += 0x9e3779b97f4a7c15);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9;
    z = (z ^ (z >> 27)) * 0x94d049bb133111eb;
    return z ^ (z >> 31);
}


// the reference: for each key of the pool, whether it is present and its value
typedef struct {
    uint64_t key;
    uint64_t value;
    bool present;
} ref_entry_t;

static ref_entry_t pool[POOL_SIZE];


static void fill_pool(void)
{
    size_t n = 0;
    pool[n++].key = 0;
    pool[n++].key = UINT64_MAX;
    // a 20x20 block of packed positions (x in the low half, y in the high half)
    for (uint64_t y = 1; y <= 20; y++) {
        for (uint64_t x = 1; x <= 20; x++) pool[n++].key = (y << 32) | x;
    }
    // positions just before the wrap of a 2^32 world (UINT64_MAX is already in)
    for (uint64_t i = 1; i <= 20; i++) pool[n++].key = (UINT64_C(0xffffffff) << 32) | (UINT64_C(0xffffffff) - i);
    while (n < POOL_SIZE) pool[n++].key = rng_next();
}


// the reference only works if no key is in the pool twice
static bool pool_keys_unique(void)
{
    for (size_t i = 0; i < POOL_SIZE; i++) {
        for (size_t j = i + 1; j < POOL_SIZE; j++) {
            if (pool[i].key == pool[j].key) return false;
        }
    }
    return true;
}


static size_t ref_count(void)
{
    size_t count = 0;
    for (size_t i = 0; i < POOL_SIZE; i++) count += pool[i].present;
    return count;
}


// every reference entry must be found in the map with its value, every absent one not at all
static bool map_matches_ref(const hmap_t *map)
{
    if (map->count != ref_count()) return false;
    for (size_t i = 0; i < POOL_SIZE; i++) {
        uint64_t value = 0;
        bool found = hmap_get(map, pool[i].key, &value);
        if (found != pool[i].present) return false;
        if (found && value != pool[i].value) return false;
    }
    return true;
}


// iterating must visit exactly `count` entries, each one present in the reference
static bool iteration_matches_ref(const hmap_t *map)
{
    size_t visited = 0;
    for (size_t i = hmap_next(map, 0); i < map->cap; i = hmap_next(map, i + 1)) {
        visited++;
        bool known = false;
        for (size_t j = 0; j < POOL_SIZE; j++) {
            if (pool[j].key == map->keys[i]) {
                known = pool[j].present && pool[j].value == map->values[i];
                break;
            }
        }
        if (!known) return false;
    }
    return visited == map->count;
}


// the map must never be more than 3/4 full
static bool fits_load(const hmap_t *map)
{
    return map->count <= map->cap / 4 * 3;
}


static void test_random_operations(void)
{
    hmap_t map = { 0 };     // zero-initialized: valid and empty
    check(!hmap_get(&map, 42, nullptr), "lookup in a zero-initialized map");
    check(!hmap_remove(&map, 42), "removal from a zero-initialized map");

    bool consistent = true;
    for (size_t step = 0; step < STEPS; step++) {
        ref_entry_t *e = &pool[rng_next() % POOL_SIZE];
        uint64_t op = rng_next() % 10;
        if (op < 5) {
            uint64_t value = rng_next();
            bool ok = hmap_put(&map, e->key, value);
            if (!ok) consistent = false;
            e->value = value;
            e->present = true;
        } else if (op < 9) {
            bool removed = hmap_remove(&map, e->key);
            if (removed != e->present) consistent = false;
            e->present = false;
        } else {
            uint64_t value = 0;
            bool found = hmap_get(&map, e->key, &value);
            if (found != e->present || (found && value != e->value)) consistent = false;
        }
        // the full comparison is slow, so it runs on a sample of the steps
        if (step % 997 == 0 && !map_matches_ref(&map)) consistent = false;
    }
    check(consistent, "random puts, removes and lookups agree with the reference");
    check(map_matches_ref(&map), "final contents agree with the reference");
    check(iteration_matches_ref(&map), "iteration visits exactly the entries");
    check(fits_load(&map), "the map stays at most 3/4 full");

    hmap_clear(&map);
    for (size_t i = 0; i < POOL_SIZE; i++) pool[i].present = false;
    check(map.count == 0 && map_matches_ref(&map), "clear empties the map");
    check(hmap_put(&map, 7, 8) && hmap_get(&map, 7, nullptr), "the map works after clear");

    hmap_free(&map);
    check(map.cap == 0 && map.count == 0 && !hmap_get(&map, 7, nullptr), "free leaves an empty map");
}


static void test_init_reserves_room(void)
{
    hmap_t map;
    check(hmap_init(&map, 1000), "init with room for 1000 entries");
    size_t cap = map.cap;
    for (uint64_t k = 0; k < 1000; k++) hmap_put(&map, k * 0x10001, k);
    check(map.cap == cap, "1000 entries fit without growing");
    hmap_put(&map, UINT64_MAX, 0);
    check(map.count == 1001, "count after 1001 puts");
    hmap_free(&map);
}


int main(void)
{
    fill_pool();
    check(pool_keys_unique(), "the test's keys are unique");
    test_random_operations();
    test_init_reserves_room();

    if (failures > 0) {
        fprintf(stderr, "hmap: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("hmap: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
