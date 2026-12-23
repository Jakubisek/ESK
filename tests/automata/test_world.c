/*
    Tests for automata/world: random writes are applied both to the world and to a
    reference (a plain hash map of every cell ever written), and the two must agree on
    every cell, on the totals and on the chunks. Writes cluster around the middle of the
    world and around the seam, where coordinates wrap and the border band lies, so most
    of them land next to a chunk boundary, the seam, or both.

    Built with CHUNK_BITS=2 (make test CHUNK_BITS=2), nearly every write is next to a
    chunk boundary.
*/
#include <stdio.h>
#include <stdlib.h>

#include "automata/tiles.h"
#include "automata/internal/util.h"
#include "automata/internal/world.h"

constexpr size_t STEPS = 200000;
constexpr coord_t SPREAD = 40;      // writes land within this distance of a hot spot

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


static uint64_t rng_state = 99;

static uint64_t rng_next(void)
{
    uint64_t z = (rng_state += 0x9e3779b97f4a7c15);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9;
    z = (z ^ (z >> 27)) * 0x94d049bb133111eb;
    return z ^ (z >> 31);
}


// a position near the middle, near the seam (both sides), or anywhere
static pos_t random_pos(const world_t *world)
{
    uint64_t r = rng_next();
    coord_t dx = (coord_t)(rng_next() % (2 * SPREAD)) - SPREAD;
    coord_t dy = (coord_t)(rng_next() % (2 * SPREAD)) - SPREAD;
    pos_t pos;
    if (r % 3 == 0) pos = (pos_t){ world->mask / 2 + dx, world->mask / 2 + dy };
    else if (r % 3 == 1) pos = (pos_t){ dx, dy };
    else pos = (pos_t){ (coord_t)rng_next(), (coord_t)rng_next() };
    return world_wrap(world, pos);
}


// the tile the reference expects at `pos`
static tile_t ref_get(const world_t *world, const hmap_t *ref, pos_t pos)
{
    uint64_t value;
    if (hmap_get(ref, pos_key(world_wrap(world, pos)), &value)) return (tile_t)value;
    return world_background(world, pos);
}


// the totals the reference expects: the untouched totals, adjusted for every written cell
static bool totals_match(const world_t *world, const hmap_t *ref, const uint64_t *untouched)
{
    uint64_t expected[T_COUNT];
    for (size_t t = 0; t < T_COUNT; t++) expected[t] = untouched[t];
    for (size_t i = hmap_next(ref, 0); i < ref->cap; i = hmap_next(ref, i + 1)) {
        pos_t pos = key_pos(ref->keys[i]);
        expected[world_background(world, pos)]--;
        expected[ref->values[i]]++;
    }
    for (size_t t = 0; t < T_COUNT; t++) {
        if (world_total(world, t) != expected[t]) return false;
    }
    return true;
}


// every written cell and its neighbours must read as the reference says
static bool cells_match(const world_t *world, const hmap_t *ref)
{
    for (size_t i = hmap_next(ref, 0); i < ref->cap; i = hmap_next(ref, i + 1)) {
        pos_t pos = key_pos(ref->keys[i]);
        for (coord_t dy = -1; dy != 2; dy++) {
            for (coord_t dx = -1; dx != 2; dx++) {
                pos_t p = { pos.x + dx, pos.y + dy };
                if (world_get(world, p) != ref_get(world, ref, p)) return false;
            }
        }
    }
    return true;
}


static void test_setup(setup_t setup, const char *name)
{
    char what[200];
    world_t world;
    bool ok = world_init(&world, setup);
    snprintf(what, sizeof what, "%s: init", name);
    check(ok, what);
    if (!ok) return;

    uint64_t untouched[T_COUNT];
    for (size_t t = 0; t < T_COUNT; t++) untouched[t] = world_total(&world, t);

    // the band: the first and last `border` rows and columns
    coord_t b = setup.border;
    bool band_ok = world_get(&world, (pos_t){ world.mask / 2, world.mask / 2 }) == setup.background;
    if (b > 0) {
        band_ok = band_ok && world_get(&world, (pos_t){ 0, world.mask / 2 }) == T_BORDER
                          && world_get(&world, (pos_t){ world.mask / 2, b - 1 }) == T_BORDER
                          && world_get(&world, (pos_t){ world.mask - (b - 1), world.mask / 2 }) == T_BORDER
                          && world_get(&world, (pos_t){ b, b }) == setup.background
                          && world_get(&world, (pos_t){ world.mask - b, world.mask - b }) == setup.background;
    }
    snprintf(what, sizeof what, "%s: the untouched world holds the border band and the background", name);
    check(band_ok, what);

    // random writes
    hmap_t ref = { 0 };
    bool consistent = true;
    bool band_refused = true;
    pos_t last_player = world.player;
    for (size_t step = 0; step < STEPS; step++) {
        pos_t pos = random_pos(&world);
        tile_t tile = rng_next() % 3 == 0 ? world_background(&world, pos) : (tile_t)(rng_next() % T_COUNT);
        if (world_in_band(&world, pos)) {
            uint64_t hash = world.hash;
            size_t chunks = world_chunk_count(&world);
            if (world_set(&world, pos, tile) || world.hash != hash || world_chunk_count(&world) != chunks) {
                band_refused = false;
            }
            continue;
        }
        if (!world_set(&world, pos, tile)) consistent = false;
        hmap_put(&ref, pos_key(pos), tile);
        if (tile == T_PLAYER) last_player = pos;
        if (world_get(&world, pos) != tile) consistent = false;
    }
    snprintf(what, sizeof what, "%s: every write reads back", name);
    check(consistent, what);
    snprintf(what, sizeof what, "%s: writes into the border band are refused and change nothing", name);
    check(band_refused, what);
    snprintf(what, sizeof what, "%s: cells and their neighbours agree with the reference", name);
    check(cells_match(&world, &ref), what);
    snprintf(what, sizeof what, "%s: totals agree with the reference", name);
    check(totals_match(&world, &ref, untouched), what);
    snprintf(what, sizeof what, "%s: the player is where it was last written", name);
    check(world.player.x == last_player.x && world.player.y == last_player.y, what);

    // positions beyond the side wrap around (only possible below 32 bits)
    if (setup.side_bits < 32) {
        pos_t inside = { world.mask / 2 + 3, world.mask / 2 - 5 };
        pos_t beyond = { inside.x + world.mask + 1, inside.y - 3 * (world.mask + 1) };
        snprintf(what, sizeof what, "%s: positions wrap around the side", name);
        check(world_get(&world, beyond) == world_get(&world, inside), what);
    }

    // the same contents written in another order give the same hash
    world_t again;
    world_init(&again, setup);
    for (size_t i = ref.cap; i-- > 0;) {
        if (ref.used[i]) world_set(&again, key_pos(ref.keys[i]), (tile_t)ref.values[i]);
    }
    snprintf(what, sizeof what, "%s: the hash depends on the contents, not the order of writes", name);
    check(again.hash == world.hash && world_chunk_count(&again) == world_chunk_count(&world), what);

    // a single different cell changes the hash
    pos_t probe = { world.mask / 2, world.mask / 2 };
    tile_t was = world_get(&again, probe);
    world_set(&again, probe, was == T_SCORE ? T_CORR : T_SCORE);
    snprintf(what, sizeof what, "%s: changing one cell changes the hash", name);
    check(again.hash != world.hash, what);
    world_free(&again);

    // the walk visits exactly the cells that differ from their background, each once
    size_t expected = 0;
    for (size_t i = hmap_next(&ref, 0); i < ref.cap; i = hmap_next(&ref, i + 1)) {
        expected += ref.values[i] != world_background(&world, key_pos(ref.keys[i]));
    }
    hmap_t seen = { 0 };
    bool walk_ok = true;
    world_cursor_t cursor = { 0 };
    pos_t pos;
    tile_t tile;
    while (world_next(&world, &cursor, &pos, &tile)) {
        if (hmap_get(&seen, pos_key(pos), nullptr)) walk_ok = false;                // twice
        if (tile == world_background(&world, pos) || tile != ref_get(&world, &ref, pos)) walk_ok = false;
        hmap_put(&seen, pos_key(pos), tile);
    }
    snprintf(what, sizeof what, "%s: the walk visits every changed cell once and nothing else", name);
    check(walk_ok && seen.count == expected, what);
    hmap_free(&seen);

    // undoing every write leaves an untouched world: no chunks, untouched totals, hash 0
    for (size_t i = hmap_next(&ref, 0); i < ref.cap; i = hmap_next(&ref, i + 1)) {
        pos_t pos = key_pos(ref.keys[i]);
        world_set(&world, pos, world_background(&world, pos));
    }
    bool clean = world_chunk_count(&world) == 0 && world.hash == 0;
    for (size_t t = 0; t < T_COUNT; t++) clean = clean && world_total(&world, t) == untouched[t];
    snprintf(what, sizeof what, "%s: undoing every write frees every chunk and restores totals and hash", name);
    check(clean, what);
    cursor = (world_cursor_t){ 0 };
    snprintf(what, sizeof what, "%s: the walk over an untouched world visits nothing", name);
    check(!world_next(&world, &cursor, &pos, &tile), what);

    hmap_free(&ref);
    world_free(&world);
}


static void test_rejected_setups(void)
{
    world_t world;
    check(!world_init(&world, (setup_t){ .side_bits = CHUNK_BITS - 1, .background = T_EMPTY }),
          "a side smaller than a chunk is refused");
    check(!world_init(&world, (setup_t){ .side_bits = 33, .background = T_EMPTY }),
          "a side above 32 bits is refused");
    check(!world_init(&world, (setup_t){ .side_bits = 16, .border = 1u << 15, .background = T_EMPTY }),
          "a border of half the side is refused");
    check(!world_init(&world, (setup_t){ .side_bits = 16, .background = T_POS }),
          "a background other than empty or matter is refused");
}


// the totals of a 2^32 world without a border become exact once a player is in
static void test_totals_wrap(void)
{
    world_t world;
    world_init(&world, (setup_t){ .side_bits = 32, .background = T_EMPTY });
    check(world_total(&world, T_EMPTY) == 0, "an untouched 2^32 world stores 2^64 empty cells as 0");
    world_set(&world, (pos_t){ 5, 5 }, T_PLAYER);
    world_set(&world, (pos_t){ 6, 5 }, T_MATTER);
    check(world_total(&world, T_EMPTY) == UINT64_MAX - 1 && world_total(&world, T_PLAYER) == 1
          && world_total(&world, T_MATTER) == 1, "with a player and a block, every total is exact");
    world_free(&world);
}


/*
    The last chunk looked up is remembered, also when it is untouched. Writing a cell creates or
    frees chunks, and a read right after must still see the truth: a remembered "untouched"
    must not hide a chunk just created, nor a remembered chunk outlive its freeing.
*/
static void test_chunk_cache(void)
{
    world_t world;
    world_init(&world, (setup_t){ .side_bits = 16, .background = T_EMPTY });
    pos_t a = { 1000, 1000 }, b = { 1001, 1000 };       // two cells of one chunk
    bool ok = world_get(&world, a) == T_EMPTY;          // remembers the chunk as untouched
    ok = ok && world_set(&world, b, T_MATTER) && world_get(&world, b) == T_MATTER;
    ok = ok && world_get(&world, a) == T_EMPTY;         // remembers the new chunk
    ok = ok && world_set(&world, b, T_EMPTY) && world_get(&world, b) == T_EMPTY && world_get(&world, a) == T_EMPTY;
    check(ok && world_chunk_count(&world) == 0, "reads right after a chunk is created or freed see the change");

    // a remembered chunk, then a read elsewhere, then back: always the right chunk
    pos_t far = { 5000, 5000 };
    ok = world_set(&world, a, T_POS) && world_set(&world, far, T_NEG);
    ok = ok && world_get(&world, a) == T_POS && world_get(&world, far) == T_NEG && world_get(&world, b) == T_EMPTY
         && world_get(&world, a) == T_POS;
    check(ok, "reads that switch between chunks see each chunk's own cells");
    world_free(&world);
}


/*
    The sets of tracked tiles must always hold exactly the cells holding that tile: after random
    writes (overwriting, changing back, freeing chunks), in an empty and a matter world.
*/
static void test_tracked(tile_t background)
{
    world_t world;
    world_init(&world, (setup_t){ .side_bits = 16, .background = background });
    static const char palette[] = "PNBCMGF..";
    bool ok = true;
    for (int i = 0; i < 4000; i++) {
        pos_t pos = { (coord_t)(rng_next() % 96), (coord_t)(rng_next() % 96) };
        ok = ok && world_set(&world, pos, tile_from_letter(palette[rng_next() % (sizeof palette - 1)]));
    }
    for (tile_t t = 0; t < T_COUNT && ok; t++) {
        if (!world_tracks(t)) continue;
        size_t cursor = 0;
        uint64_t visited = 0;
        pos_t pos;
        while (world_next_of(&world, t, &cursor, &pos)) {
            visited++;
            if (world_get(&world, pos) != t) ok = false;
        }
        if (visited != world_total(&world, t)) ok = false;
    }
    check(ok, background == T_EMPTY ? "tracked sets hold exactly their tiles (empty world)"
                                    : "tracked sets hold exactly their tiles (matter world)");
    world_free(&world);
}


// the log of written cells lists every change, in order, and nothing else
static void test_written(void)
{
    world_t world;
    world_init(&world, (setup_t){ .side_bits = 16, .background = T_EMPTY });
    pos_t a = { 10, 10 }, b = { 300, 7 };
    world_set(&world, a, T_MATTER);
    world_set(&world, b, T_POS);
    world_set(&world, a, T_MATTER);     // no change: not listed
    world_set(&world, a, T_EMPTY);      // listed again
    size_t count;
    const write_t *log = world_written(&world, &count);
    check(count == 3 && pos_equal(log[0].pos, a) && pos_equal(log[1].pos, b) && pos_equal(log[2].pos, a),
          "every change is logged in order, a write without a change is not");
    check(log[0].old == T_EMPTY && log[0].tile == T_MATTER && log[1].tile == T_POS
          && log[2].old == T_MATTER && log[2].tile == T_EMPTY, "with the tile before and after");

    // the world's hash is the XOR of world_cell_hash() over its cells
    check(world.hash == world_cell_hash(b, T_POS), "a world's hash is the XOR of its cells' contributions");
    world_clear_written(&world);
    world_written(&world, &count);
    check(count == 0, "clearing empties the log");
    world_free(&world);
}


// whether a tracked set holds a cell
static bool in_set(const world_t *world, tile_t tile, pos_t cell)
{
    size_t cursor = 0;
    pos_t pos;
    while (world_next_of(world, tile, &cursor, &pos)) {
        if (pos_equal(pos, cell)) return true;
    }
    return false;
}


/*
    Hidden cells: a hidden write changes the cell, the totals, the hash and the player's place
    like any write, but its tile stays out of the tracked sets and the write is not logged.
    Hiding takes a tile out of its set; revealing puts it back and logs the cell.
*/
static void test_hidden(void)
{
    world_t seen, hidden;
    world_init(&seen, (setup_t){ .side_bits = 16, .background = T_EMPTY });
    world_init(&hidden, (setup_t){ .side_bits = 16, .background = T_EMPTY });
    pos_t a = { 10, 10 }, b = { 11, 10 }, p = { 40, 40 };
    bool ok = world_set(&seen, a, T_POS) && world_set(&seen, b, T_BOND) && world_set(&seen, p, T_PLAYER)
              && world_set_hidden(&hidden, a, T_POS) && world_set_hidden(&hidden, b, T_BOND)
              && world_set_hidden(&hidden, p, T_PLAYER);
    size_t count;
    world_written(&hidden, &count);
    check(ok && count == 0 && world_get(&hidden, a) == T_POS && world_total(&hidden, T_BOND) == 1
          && hidden.hash == seen.hash && pos_equal(hidden.player, p), "a hidden write changes the world like any write");
    check(!in_set(&hidden, T_POS, a) && !in_set(&hidden, T_BOND, b), "but its tile stays out of the tracked sets, and it is not logged");
    check(world_set_hidden(&hidden, a, T_EMPTY) && world_set_hidden(&hidden, b, T_EMPTY) && hidden.chunks.count == 1
          && world_set_hidden(&hidden, p, T_EMPTY) && hidden.chunks.count == 0, "hidden writes free chunks like any write");

    world_clear_written(&seen);
    world_hide(&seen, a);
    check(world_get(&seen, a) == T_POS && !in_set(&seen, T_POS, a) && in_set(&seen, T_BOND, b), "hiding takes a tile out of its set only");
    check(world_set_hidden(&seen, a, T_NEG) && !in_set(&seen, T_NEG, a) && !in_set(&seen, T_POS, a),
          "a hidden cell stays hidden through hidden writes");
    check(world_reveal(&seen, a) && in_set(&seen, T_NEG, a), "revealing puts its tile in its set again");
    const write_t *log = world_written(&seen, &count);
    check(count == 1 && pos_equal(log[0].pos, a) && log[0].old == T_NEG && log[0].tile == T_NEG,
          "and logs the cell, with the same tile before and after");
    world_free(&seen);
    world_free(&hidden);
}


int main(void)
{
    test_rejected_setups();
    test_totals_wrap();
    test_chunk_cache();
    test_tracked(T_EMPTY);
    test_tracked(T_MATTER);
    test_written();
    test_hidden();
    test_setup((setup_t){ .side_bits = 16, .border = 8, .background = T_MATTER }, "2^16, border 8, matter");
    test_setup((setup_t){ .side_bits = 32, .border = 0, .background = T_EMPTY }, "2^32, no border, empty");
    test_setup((setup_t){ .side_bits = 32, .border = 3, .background = T_EMPTY }, "2^32, border 3, empty");
    test_setup((setup_t){ .side_bits = CHUNK_BITS + 1, .border = 1, .background = T_EMPTY }, "two chunks wide, border 1");

    if (failures > 0) {
        fprintf(stderr, "world: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("world (CHUNK_BITS %d): all %zu checks passed\n", CHUNK_BITS, checks);
    return EXIT_SUCCESS;
}
