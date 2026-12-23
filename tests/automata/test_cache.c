/*
    Tests for automata/internal/cache: which regions get cached, when, and what drops them.
    Worlds are written as text, one letter per tile, rows separated by newlines; the player is
    '@'. Every test runs whole ticks and actions through automata.h, with caching on, and
    looks at the cache afterwards. Debug builds also assert, on every tick, that each cached
    region did exactly what its entry predicts.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "automata/internal/cache.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


static const setup_t EMPTY_16 = { .origin = { 1u << 15, 1u << 15 }, .border = 4, .side_bits = 16, .background = T_EMPTY };
static const cache_setup_t CACHE_ON = { .max_period = 32, .max_bytes = SIZE_MAX };


static automata_t *create(setup_t setup, cache_setup_t cache, const char *text)
{
    size_t len = strlen(text), w = strcspn(text, "\n"), n = 0;
    tile_t *tiles = malloc(len + 1);
    for (size_t i = 0; i < len; i++) {
        if (text[i] != '\n') tiles[n++] = tile_from_letter(text[i]);
    }
    automata_t *a = automata_create(setup, cache, w, w > 0 ? n / w : 0, tiles);
    free(tiles);
    return a;
}


// runs `ticks` ticks with the given spawn budget; false if one failed
static bool run(automata_t *a, unsigned ticks, uint64_t max_spawns)
{
    events_t e;
    for (unsigned k = 0; k < ticks; k++) {
        if (automata_step_world(a, max_spawns, &e) != STEP_OK) return false;
    }
    return true;
}


// how many regions are confirmed (and live), and the period of the last one
static size_t confirmed(const automata_t *a, size_t *period)
{
    size_t count = 0;
    for (size_t i = 0; i < a->cache.cached_count; i++) {
        const cached_t *cached = &a->cache.cached[i];
        if (!cached->live || cached->recording) continue;
        count++;
        if (period != nullptr) *period = a->cache.entries[cached->entry].period;
    }
    return count;
}


// whether the cell at `pos` is in a confirmed region whose entry has period `period`
static bool cached_at(const automata_t *a, pos_t pos, size_t period)
{
    uint64_t number;
    if (!hmap_get(&a->cache.cached_cell, pos_key(pos), &number)) return false;
    const cached_t *cached = &a->cache.cached[number];
    return cached->live && !cached->recording && a->cache.entries[cached->entry].period == period;
}


static pos_t at(int32_t dx, int32_t dy)
{
    return (pos_t){ EMPTY_16.origin.x + (coord_t)dx, EMPTY_16.origin.y + (coord_t)dy };
}


/*
    A static body far from the player: the first window collects the footprint, the second
    observes the regions, and at its end the body (period 1) starts recording; one tick later
    it is confirmed. The player is a static region of its own.
*/
static void test_static_body(void)
{
    automata_t *a = create(EMPTY_16, CACHE_ON,
        "@......\n"
        ".......\n"
        "......B\n"
        "......B\n");
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 2 * CACHE_WINDOW, UINT64_MAX) && confirmed(a, nullptr) == 0, "nothing is confirmed before two windows ended");
    check(run(a, 2, UINT64_MAX) && confirmed(a, nullptr) == 2, "then the body and the player are confirmed");
    check(cached_at(a, at(6, 2), 1) && cached_at(a, at(0, 0), 1), "both with period 1");
    const cached_t *body = nullptr;
    for (size_t i = 0; i < a->cache.cached_count; i++) {
        if (a->cache.cached[i].live && pos_equal(a->cache.cached[i].anchor, at(6, 2))) body = &a->cache.cached[i];
    }
    check(body != nullptr && a->cache.entries[body->entry].base_count == 2 && a->cache.entries[body->entry].changes_count == 0,
          "the body's anchor is its first tile, its base holds its two tiles, and it changes nothing");
    check(run(a, 300, UINT64_MAX) && confirmed(a, nullptr) == 2 && a->cache.dropped == 0 && a->cache.mispredicted == 0,
          "they stay cached, and are never found again");
    automata_free(a);
}


// FFP.PPFF oscillates with period 2: its entry records both ticks
static const char *OSCILLATOR =
    "@..........\n"
    "...........\n"
    "...........\n"
    "...FFP.PPFF\n";

static void test_oscillator(void)
{
    automata_t *a = create(EMPTY_16, CACHE_ON, OSCILLATOR);
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && cached_at(a, at(3, 3), 2), "the oscillator is cached with period 2");
    uint64_t number = 0;
    hmap_get(&a->cache.cached_cell, pos_key(at(3, 3)), &number);
    const cache_entry_t *entry = &a->cache.entries[a->cache.cached[number].entry];
    check(entry->first[1] > 0 && entry->first[2] > entry->first[1], "both of its ticks change cells");
    check(run(a, 200, UINT64_MAX) && a->cache.mispredicted == 0, "and it keeps doing what the entry says");
    automata_free(a);
}


/*
    A write into a cached region's band drops it (written here directly, then observed as if
    a tick had made it), a write 3 away does not. Once the band is empty again, the region is
    cached again after two windows, so its cells joined the footprint when it was dropped.
*/
static void test_band(void)
{
    automata_t *a = create(EMPTY_16, CACHE_ON,
        "@.......\n"
        "........\n"
        "........\n"
        ".....BB.\n");
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 2 * CACHE_WINDOW + 2, UINT64_MAX) && cached_at(a, at(5, 3), 1), "the body is cached");
    check(world_set(&a->world, at(5, 0), T_MATTER) && cache_observe(a, true) && cached_at(a, at(5, 3), 1),
          "a tile 3 away leaves it cached");
    check(world_set(&a->world, at(5, 0), T_EMPTY) && world_set(&a->world, at(4, 1), T_MATTER) && cache_observe(a, true)
          && !cached_at(a, at(5, 3), 1) && a->cache.dropped == 1, "a tile in its band, diagonally 2 away, drops it");
    check(world_set(&a->world, at(4, 1), T_EMPTY) && cache_observe(a, true), "the band is emptied again");
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && cached_at(a, at(5, 3), 1), "and the body is cached again");
    automata_free(a);
}


/*
    The player walks toward a cached body: the step that brings it within 2 of the body
    writes the body's band, so the body is dropped (and the player's own region, which the
    action wrote). After a window without actions, both are cached again.
*/
static void test_action_drops(void)
{
    automata_t *a = create(EMPTY_16, CACHE_ON,
        "@...BB\n");
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    events_t e;
    check(run(a, 2 * CACHE_WINDOW + 2, UINT64_MAX) && cached_at(a, at(4, 0), 1), "the body is cached");
    check(automata_step_action(a, DIR_RIGHT, RULES_NORMAL, UINT64_MAX, &e) == STEP_OK && cached_at(a, at(4, 0), 1),
          "a step that stays 3 away from it leaves it cached");
    check(automata_step_action(a, DIR_RIGHT, RULES_NORMAL, UINT64_MAX, &e) == STEP_OK && !cached_at(a, at(4, 0), 1)
          && confirmed(a, nullptr) == 0 && a->cache.dropped >= 2, "a step into its band drops it, and the player's region");
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && cached_at(a, at(4, 0), 1), "untouched again, it is cached again");
    automata_free(a);
}


/*
    A machine with a generator, which spawns every period (the player is the origin, so the
    machine's G at the left is at 2, -7). With no spawn budget, every one of
    its spawns is refused, so the machine never repeats on its own: it is never cached. With
    an unlimited budget it is cached, and a single refused spawn drops it.
*/
static const char *GENERATOR_MACHINE =
    ".............S.......\n"
    ".............N.......\n"
    "................S....\n"
    ".............NB.N....\n"
    ".............MF......\n"
    "..GMMMMPNPNPNP.FN.S..\n"
    "..BGMMMMS.M...GBBN.NS\n"
    "SNN.NSF.NM......N.N..\n"
    "......B..MPB..MN.N...\n"
    "......MBNMPB....SSN..\n"
    ".......N.N........M..\n"
    "........S.N..........\n"
    "@.........P..........\n";

static void test_spawn_budget(void)
{
    automata_t *a = create(EMPTY_16, CACHE_ON, GENERATOR_MACHINE);
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 4 * CACHE_WINDOW, 0) && !cached_at(a, at(2, -7), 9), "a machine whose spawns are refused is not cached");
    automata_free(a);

    a = create(EMPTY_16, CACHE_ON, GENERATOR_MACHINE);
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && cached_at(a, at(2, -7), 9), "with spawns, it is cached with period 9");
    size_t dropped = a->cache.dropped;
    check(run(a, 9, 0) && !cached_at(a, at(2, -7), 9) && a->cache.dropped > dropped, "a refused spawn drops it");
    automata_free(a);
}


// an entry that does not fit within max_bytes is not kept, and nothing at all with caching off
static void test_limits(void)
{
    const char *body = "@.....\n......\n.....B\n.....B\n";
    automata_t *a = create(EMPTY_16, (cache_setup_t){ .max_period = 32, .max_bytes = 1 }, body);
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && confirmed(a, nullptr) == 0 && a->cache.unconfirmed > 0 && a->cache.bytes == 0,
          "with too little memory, recorded regions are not confirmed");
    automata_free(a);

    a = create(EMPTY_16, CACHE_OFF, body);
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && !a->cache.started && a->cache.cached_count == 0, "caching off caches nothing");
    automata_free(a);

    setup_t matter = EMPTY_16;
    matter.background = T_MATTER;
    a = create(matter, CACHE_ON, "@.....\n......\n.....B\n.....B\n");
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && !a->cache.started, "a matter world caches nothing");
    automata_free(a);

    // a period longer than max_period is not looked for: the oscillator has period 2
    a = create(EMPTY_16, (cache_setup_t){ .max_period = 1, .max_bytes = SIZE_MAX }, OSCILLATOR);
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && !hmap_get(&a->cache.cached_cell, pos_key(at(3, 3)), nullptr)
          && confirmed(a, nullptr) == 1, "with max_period 1, the oscillator is not cached (the player is)");
    automata_free(a);
}


// the cache's memory is counted, and stays the same once everything is cached
static void test_memory(void)
{
    automata_t *off = create(EMPTY_16, CACHE_OFF, GENERATOR_MACHINE);
    automata_t *on = create(EMPTY_16, CACHE_ON, GENERATOR_MACHINE);
    if (off == nullptr || on == nullptr) {
        check(false, "the worlds are created");
        automata_free(off);
        automata_free(on);
        return;
    }
    check(run(off, 3 * CACHE_WINDOW, UINT64_MAX) && run(on, 3 * CACHE_WINDOW, UINT64_MAX)
          && automata_memory(on) > automata_memory(off) && on->cache.bytes > 0, "the cache's memory is counted");
    size_t held = automata_memory(on);
    check(run(on, 4 * CACHE_WINDOW, UINT64_MAX) && automata_memory(on) == held, "and does not grow once the machine is cached");
    check(run(off, 4 * CACHE_WINDOW, UINT64_MAX) && automata_hash(on) == automata_hash(off), "caching does not change the world");
    automata_free(off);
    automata_free(on);
}


int main(void)
{
    test_static_body();
    test_oscillator();
    test_band();
    test_action_drops();
    test_spawn_budget();
    test_limits();
    test_memory();

    if (failures > 0) {
        fprintf(stderr, "cache: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("cache: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
