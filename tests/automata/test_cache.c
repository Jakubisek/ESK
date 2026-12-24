/*
    Tests for automata/internal/cache: which regions get cached, when, and what drops them.
    Worlds are written as text, one letter per tile, rows separated by newlines; the player is
    '@'. Every test runs whole ticks and actions through automata.h, with caching on, and
    looks at the cache afterwards; replay is compared with the same world calculated.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "automata/internal/cache/cache.h"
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
    check(run(a, 300, UINT64_MAX) && confirmed(a, nullptr) == 2 && a->cache.dropped == 0 && a->cache.overwritten == 0,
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
    check(run(a, 200, UINT64_MAX) && a->cache.overwritten == 0, "and it keeps being replayed");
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

    // replayed, against the same machine calculated: a budget that holds every spawn keeps it
    // replayed, a budget of none hands it back to the phases, and the worlds stay the same
    automata_t *on = create(EMPTY_16, CACHE_ON, GENERATOR_MACHINE);
    automata_t *off = create(EMPTY_16, CACHE_OFF, GENERATOR_MACHINE);
    if (on == nullptr || off == nullptr) {
        check(false, "the worlds are created");
        automata_free(on);
        automata_free(off);
        return;
    }
    check(run(on, 3 * CACHE_WINDOW, 10) && run(off, 3 * CACHE_WINDOW, 10) && cached_at(on, at(2, -7), 9)
          && automata_hash(on) == automata_hash(off), "a machine replayed under a budget that holds its spawns");
    events_t e_on, e_off;
    bool same = true;
    for (int k = 0; k < 9 && same; k++) {
        same = automata_step_world(on, 0, &e_on) == STEP_OK && automata_step_world(off, 0, &e_off) == STEP_OK
               && automata_hash(on) == automata_hash(off) && memcmp(&e_on, &e_off, sizeof e_on) == 0;
    }
    check(same && !cached_at(on, at(2, -7), 9), "with no budget it is calculated again, with the same world and events");
    automata_free(on);
    automata_free(off);
}


/*
    Replay: a replayed region's tiles are hidden from the phases (no interaction is found for
    its force blocks), while the world, its events and the score stay exactly those of the
    same world calculated. When the player's step drops the region, its tiles are calculated
    again, from where replay left them.
*/
static void test_replay(void)
{
    automata_t *on = create(EMPTY_16, CACHE_ON, OSCILLATOR);
    automata_t *off = create(EMPTY_16, CACHE_OFF, OSCILLATOR);
    if (on == nullptr || off == nullptr) {
        check(false, "the worlds are created");
        automata_free(on);
        automata_free(off);
        return;
    }
    bool same = true;
    events_t e_on, e_off;
    for (unsigned k = 0; k < 3 * CACHE_WINDOW && same; k++) {
        same = automata_step_world(on, UINT64_MAX, &e_on) == STEP_OK && automata_step_world(off, UINT64_MAX, &e_off) == STEP_OK
               && automata_hash(on) == automata_hash(off) && memcmp(&e_on, &e_off, sizeof e_on) == 0;
    }
    check(same && cached_at(on, at(3, 3), 2), "the oscillator is replayed, with the same world and events as calculated");
    size_t cursor = 0;
    pos_t pos;
    check(on->interactions.count == 0 && off->interactions.count > 0 && !world_next_of(&on->world, T_POS, &cursor, &pos),
          "its force blocks are hidden from the phases");

    // the player walks down and right, next to it: its band is written, and it is calculated again
    static const dir_t walk[] = { DIR_DOWN, DIR_DOWN, DIR_RIGHT };
    for (int k = 0; k < 3 && same; k++) {
        same = automata_step_action(on, walk[k], RULES_NORMAL, UINT64_MAX, &e_on) == STEP_OK
               && automata_step_action(off, walk[k], RULES_NORMAL, UINT64_MAX, &e_off) == STEP_OK;
    }
    check(same && !cached_at(on, at(3, 3), 2), "a step into its band drops it");
    for (int k = 0; k < 20 && same; k++) {
        same = automata_step_world(on, UINT64_MAX, &e_on) == STEP_OK && automata_step_world(off, UINT64_MAX, &e_off) == STEP_OK
               && automata_hash(on) == automata_hash(off);
    }
    check(same && on->interactions.count == off->interactions.count, "and it goes on calculated, as if it had never been replayed");
    automata_free(on);
    automata_free(off);
}


// a phase hook that writes down what it is told
typedef struct {
    phase_t *seen;
    size_t count;
} hook_log_t;

static void note_phase(void *context, phase_t next)
{
    hook_log_t *log = context;
    if (log->count < 2 * PHASE_COUNT) log->seen[log->count] = next;
    log->count++;
}


// what automata_stats() reports: the cache's regions and entries, the tiles; and the phase hook
static void test_stats(void)
{
    automata_t *a = create(EMPTY_16, CACHE_ON,
        "@..........\n"
        "...........\n"
        "...........\n"
        "...BN...BN.\n"
        "...MM...MM.\n");
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    automata_stats_t s;
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX), "the world runs");
    automata_stats(a, &s);
    check(s.tiles == 8 && s.replayed == 3 && s.recording == 0 && s.entries == 2 && s.replayed_tiles == 9,
          "two identical bodies and the player replayed, from two entries");
    check(s.memory == automata_memory(a) && s.cache_memory > 0 && s.cache_memory < s.memory, "the cache's memory is part of the whole");
    check(strcmp(automata_phase_name(PHASE_MOVING), "moving") == 0, "the phases are named");

    // the hook is told of every phase in order, then of the tick's end; removed, nothing more
    phase_t seen[2 * PHASE_COUNT];
    hook_log_t log = { .seen = seen };
    events_t e;
    automata_set_phase_hook(a, note_phase, &log);
    bool in_order = automata_step_world(a, UINT64_MAX, &e) == STEP_OK && log.count == PHASE_COUNT + 1;
    for (size_t i = 0; i < log.count && in_order; i++) in_order = seen[i] == (phase_t)i;
    automata_set_phase_hook(a, nullptr, nullptr);
    size_t before = log.count;
    check(in_order && automata_step_world(a, UINT64_MAX, &e) == STEP_OK && log.count == before,
          "a phase hook is told when each phase begins and when the tick ends");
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


/*
    The player stands still beside a body, so both are one cached region. An action that
    changes nothing (a push into a row of score blocks, which cannot move and cannot be
    grabbed) leaves the region cached: the
    player is just a tile that stays put. A failed push that grabs changes no cell either, but
    the region holding the grabbed tile is dropped, and it is not cached again while the
    player holds the tile.
*/
static void test_grab(void)
{
    automata_t *a = create(EMPTY_16, CACHE_ON,
        "SS@BB\n");
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    events_t e;
    check(run(a, 2 * CACHE_WINDOW + 2, UINT64_MAX) && cached_at(a, at(0, 0), 1) && cached_at(a, at(1, 0), 1),
          "the player and the body are cached together");
    check(automata_step_action(a, DIR_LEFT, RULES_NORMAL, UINT64_MAX, &e) == STEP_OK && !a->grabbing
          && cached_at(a, at(1, 0), 1) && a->cache.dropped == 0, "a push that does nothing leaves them cached");
    check(automata_step_action(a, DIR_RIGHT, RULES_NORMAL, UINT64_MAX, &e) == STEP_OK && a->grabbing
          && !cached_at(a, at(1, 0), 1) && a->cache.dropped == 1, "a push that grabs drops them");
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && a->grabbing && !cached_at(a, at(1, 0), 1),
          "and they are not cached while the player holds the tile");
    automata_free(a);
}


// the entry of the confirmed region at `pos`, or SIZE_MAX
static size_t entry_at(const automata_t *a, pos_t pos)
{
    uint64_t number;
    if (!hmap_get(&a->cache.cached_cell, pos_key(pos), &number) || a->cache.cached[number].recording) return SIZE_MAX;
    return a->cache.cached[number].entry;
}


/*
    Two identical bodies share one entry; dropping one of them leaves the entry to the other.
    Both are recorded at once, and the second one to be confirmed takes the first one's entry.
*/
static void test_sharing(void)
{
    automata_t *a = create(EMPTY_16, CACHE_ON,
        "@..........\n"
        "...........\n"
        "...........\n"
        "...BN...BN.\n"
        "...MM...MM.\n");
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    check(run(a, 2 * CACHE_WINDOW + 2, UINT64_MAX), "the world runs");
    size_t e = entry_at(a, at(3, 3));
    check(e != SIZE_MAX && entry_at(a, at(8, 3)) == e && a->cache.entries[e].users == 2 && a->cache.shared == 1,
          "two identical bodies share one entry");
    check(a->cache.entries[e].cells_count == 4 && a->cache.entries[e].band_count == 6 * 6 - 4,
          "its cells are the body's 4 cells, its band the 2 cells around them");
    size_t bytes = a->cache.bytes;
    check(world_set(&a->world, at(10, 2), T_MATTER) && cache_observe(a, true) && entry_at(a, at(8, 3)) == SIZE_MAX
          && entry_at(a, at(3, 3)) == e && a->cache.entries[e].users == 1 && a->cache.bytes == bytes,
          "dropping one leaves the entry to the other, which still counts against max_bytes");
    check(world_set(&a->world, at(1, 2), T_MATTER) && cache_observe(a, true) && entry_at(a, at(3, 3)) == SIZE_MAX
          && a->cache.entries[e].period == 0 && a->cache.bytes < bytes, "dropping the other frees the entry and its bytes");
    automata_free(a);
}


/*
    A copy of the score_v2 machine (period 3) placed beside the same machine one tick further
    on shares its entry, one phase apart. The machine's first tile in row order moves during
    its cycle, so the copy is matched at a phase whose first tile is not the anchor.
*/
static const char *SCORE_MACHINE =
    "....MMMMMMMMMN.NS......\n"
    "....B........BM........\n"
    "...BM....PBP..B........\n"
    "..BN..BBNB.BBNMBM......\n"
    "..M.NBM...S.....B......\n"
    "..B..FB.N.N..NB.M......\n"
    "..BGM.FBS.....G.B......\n"
    "..GMMN.F.BNB.N.MG......\n"
    "..BGMMP..F.F.SC.S......\n"
    "..GMMMNGGWWFFFC.N......\n"
    "..BGMM..S.W...F........\n"
    "...B..F.N.W...BBN......\n"
    "...M..B...W.....M......\n"
    "...B..NBN.W.....M......\n"
    "...MBN....W.....M......\n"
    "...B..NBN.W.....M......\n"
    "...M..B...W.SN.NM......\n"
    "...B..F.N.W....B.W.....\n"
    "..BGMM..SG.P.FBM.W.....\n"
    "..GMMMNGG..MN.FB.W.....\n"
    "..BGMMP..G.MMM.NM......\n"
    "..GMMN.F.B.GMG..N......\n"
    "..BGM.FBMBMBGBBMB......\n"
    "..B..FB................\n"
    "..M..BMBN..............\n"
    "..B..N..P..............\n"
    "SNNBN.NSB..............\n"
    ".....S.MB..............\n";

static void test_sharing_phases(void)
{
    // the machine alone, one tick on, read back with room around it
    enum { W = 23, H = 28, PAD = 4, GAP = 6 };
    automata_t *one = create(EMPTY_16, CACHE_OFF, SCORE_MACHINE);
    events_t e;
    if (one == nullptr || automata_step_world(one, UINT64_MAX, &e) != STEP_OK) {
        check(false, "the machine runs");
        automata_free(one);
        return;
    }
    // the world: the machine, then the machine one tick on, side by side
    size_t w = PAD + W + GAP + W + PAD, h = PAD + H + PAD;
    tile_t *tiles = calloc(w * h, sizeof *tiles);
    tile_t *later = calloc((W + 2 * PAD) * (H + 2 * PAD), sizeof *later);
    automata_read_rect(one, at(-PAD, -PAD), W + 2 * PAD, H + 2 * PAD, later);
    automata_free(one);
    size_t n = 0;
    for (const char *p = SCORE_MACHINE; *p != '\0'; p++) {
        if (*p == '\n') continue;
        tiles[(PAD + n / W) * w + PAD + n % W] = tile_from_letter(*p);
        n++;
    }
    for (size_t y = 0; y < H + 2 * PAD; y++) {
        for (size_t x = 0; x < W + 2 * PAD; x++) {
            tile_t tile = later[y * (W + 2 * PAD) + x];
            if (tile != T_PLAYER) tiles[y * w + W + GAP + x] = tile;
        }
    }
    automata_t *a = automata_create(EMPTY_16, CACHE_ON, w, h, tiles);
    free(tiles);
    free(later);
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    // the machines' top left M, placed at the origin plus their place in the start
    pos_t first = at(PAD + 4, PAD), second = at(PAD + W + GAP + 4, PAD);
    check(run(a, 3 * CACHE_WINDOW, UINT64_MAX) && a->cache.overwritten == 0, "the world runs");
    size_t ea = entry_at(a, first), eb = entry_at(a, second);
    uint64_t na = 0, nb = 0;
    hmap_get(&a->cache.cached_cell, pos_key(first), &na);
    hmap_get(&a->cache.cached_cell, pos_key(second), &nb);
    check(ea != SIZE_MAX && ea == eb && a->cache.shared >= 1, "the two machines share one entry");
    const cache_entry_t *entry = ea != SIZE_MAX ? &a->cache.entries[ea] : nullptr;
    check(entry != nullptr && entry->period == 3 && (a->cache.cached[na].phase + 1) % 3 == a->cache.cached[nb].phase,
          "one phase apart");
    bool moves = false;
    for (size_t k = 0; entry != nullptr && k < entry->period; k++) moves = moves || !pos_equal(entry->first_tile[k], (pos_t){ 0 });
    check(moves, "and the entry's first tile moves during the cycle");
    check(run(a, 100, UINT64_MAX) && a->cache.overwritten == 0, "both keep being replayed from the shared entry");
    automata_free(a);
}


// a region within 2 of the border band keeps its own entry, an identical one elsewhere does not share it
static void test_no_sharing_near_border(void)
{
    setup_t setup = EMPTY_16;
    setup.origin = (pos_t){ 5, 100 };
    automata_t *a = create(setup, CACHE_ON, "BN........BN\nMM........MM\n");
    if (a == nullptr) {
        check(false, "the world is created");
        return;
    }
    pos_t near = { 5, 100 }, far = { 15, 100 };
    check(run(a, 2 * CACHE_WINDOW + 2, UINT64_MAX) && entry_at(a, near) != SIZE_MAX && entry_at(a, far) != SIZE_MAX,
          "both bodies are cached");
    check(entry_at(a, near) != entry_at(a, far) && !a->cache.entries[entry_at(a, near)].shareable,
          "but the one beside the border has an entry of its own, which nothing shares");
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
    // compared at the same phase of the machine (period 9): the world's chunks follow its tiles
    size_t held = automata_memory(on);
    check(run(on, 9 * 30, UINT64_MAX) && automata_memory(on) == held, "and does not grow once the machine is cached");
    check(run(off, 9 * 30, UINT64_MAX) && automata_hash(on) == automata_hash(off), "caching does not change the world");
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
    test_grab();
    test_stats();
    test_replay();
    test_sharing();
    test_sharing_phases();
    test_no_sharing_near_border();
    test_memory();

    if (failures > 0) {
        fprintf(stderr, "cache: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("cache: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
