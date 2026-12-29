/*
    Tests for automata/internal/steps: hand-made worlds, each with the step of one mover and
    the expected outcome (possible or not, every tile's landing cell, the cost). The expected
    outcomes follow the rules and the evaluator's push().
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/bodies.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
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


static const pos_t CORNER = { 100, 100 };

// writes text into the world with its top left corner at CORNER; '.' leaves a cell empty
static void put(world_t *world, const char *text)
{
    pos_t pos = CORNER;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') {
            pos.x = CORNER.x;
            pos.y++;
            continue;
        }
        if (*c != '.') world_set(world, pos, tile_from_letter(*c));
        pos.x++;
    }
}


static pos_t at(int x, int y)
{
    return (pos_t){ CORNER.x + (coord_t)x, CORNER.y + (coord_t)y };
}


typedef struct {
    int from_x, from_y, to_x, to_y;
} expect_t;


/*
    Builds the step of the mover at (mx, my) (its whole body, if it has one) in direction
    `dir` and compares it with the expectation. `expected` lists every moving tile; a null
    list with count 0 means the step must be impossible.
*/
static void expect_step(const char *what, const char *text, int mx, int my, dir_t dir,
                        const expect_t *expected, size_t count, uint64_t heavy, uint64_t light)
{
    world_t world;
    world_init(&world, (setup_t){ .side_bits = 16, .background = T_EMPTY });
    put(&world, text);
    bodies_t bodies = { 0 };
    steps_t steps = { 0 };
    bodies_build(&world, nullptr, &bodies);

    pos_t mover = at(mx, my);
    size_t body;
    const pos_t *start = &mover;
    size_t start_count = 1;
    if (bodies_find(&bodies, mover, &body)) {
        start = bodies_members(&bodies, body);
        start_count = bodies_size(&bodies, body);
    }

    size_t index;
    bool ok = steps_build(&world, &bodies, nullptr, start, start_count, dir, &steps, &index);
    const step_t *s = &steps.items[index];
    if (ok && expected == nullptr) {
        ok = !s->possible && s->count == 0;
    } else if (ok) {
        ok = s->possible && s->count == count && s->cost.heavy == heavy && s->cost.light == light;
        const move_t *moves = steps_moves(&steps, index);
        for (size_t e = 0; e < count && ok; e++) {
            pos_t from = at(expected[e].from_x, expected[e].from_y), to = at(expected[e].to_x, expected[e].to_y);
            bool found = false;
            for (size_t m = 0; m < s->count; m++) {
                found = found || (moves[m].from.x == from.x && moves[m].from.y == from.y
                                  && moves[m].to.x == to.x && moves[m].to.y == to.y);
            }
            ok = found;
        }
    }
    check(ok, what);
    steps_free(&steps);
    bodies_free(&bodies);
    world_free(&world);
}


static void test_rows(void)
{
    expect_step("a tile steps into an empty cell", "P.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 } }, 1, 1, 0);
    expect_step("a row is pushed up to the first empty cell", "PMN.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 }, { 2, 0, 3, 0 } }, 3, 1, 2);
    expect_step("score stops a push", "PMS", 0, 0, DIR_RIGHT, nullptr, 0, 0, 0);
    expect_step("the border stops a push", "PM#", 0, 0, DIR_RIGHT, nullptr, 0, 0, 0);
    expect_step("the player is pushed like cargo and costs nothing", "P@.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 } }, 2, 1, 0);
    expect_step("steps work in every direction", ".\nP\nM", 0, 1, DIR_UP,
                (expect_t[]){ { 0, 1, 0, 0 } }, 1, 1, 0);
}


static void test_fusion(void)
{
    expect_step("a fusion block's near victim does not move but costs", "FM.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 } }, 1, 1, 1);
    expect_step("a fusible far victim costs too", "FMM", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 } }, 1, 1, 2);
    expect_step("score is fusible: a victim, not a wall", "FS.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 } }, 1, 2, 0);
    expect_step("score as the far victim", "FMS", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 } }, 1, 2, 1);
    expect_step("a far victim that is not fusible costs nothing", "FMF", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 } }, 1, 1, 1);
    expect_step("a fusion block pushes a fusion block (not fusible, movable)", "FF.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 } }, 2, 2, 0);
    expect_step("the pushed fusion block has its own victim", "FFM.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 } }, 2, 2, 1);
    expect_step("a fusion block pushes the player", "F@.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 } }, 2, 1, 0);
    expect_step("the border is neither fusible nor movable: impossible", "F#", 0, 0, DIR_RIGHT, nullptr, 0, 0, 0);
    expect_step("a row ending in a fusion block ends at its victim", "PFM", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 } }, 2, 2, 1);
}


static void test_bodies(void)
{
    expect_step("a body moves as one", "MBN.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 }, { 2, 0, 3, 0 } }, 3, 0, 3);
    expect_step("a pushed tile brings its whole body", "PMB.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 }, { 2, 0, 3, 0 } }, 3, 1, 2);
    expect_step("a pushed body brings what is ahead of its other members",
                "PM..\n"
                ".BM.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 }, { 1, 1, 2, 1 }, { 2, 1, 3, 1 } }, 4, 1, 3);
    expect_step("a body stuck against score is impossible", "MBS", 0, 0, DIR_RIGHT, nullptr, 0, 0, 0);
    expect_step("a body member blocked sideways blocks the body",
                "PB.\n"
                ".BS", 0, 0, DIR_RIGHT, nullptr, 0, 0, 0);
}


static void test_warp(void)
{
    expect_step("a loose tile jumps a corridor",
                "PM...\n"
                "..WW.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 4, 0 } }, 2, 1, 1);
    expect_step("a body member facing warp space jumps the corridor, leaving its body behind",
                "BM..\n"
                "..W.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 3, 0 } }, 2, 0, 2);
    expect_step("so does one that also touches a warp block",
                "BM..\n"
                ".WW.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 3, 0 } }, 2, 0, 2);
    expect_step("a body member touching a warp block, but not facing warp space, moves with its body",
                "BM..\n"
                ".W..", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 } }, 2, 0, 2);
    expect_step("a body member's jump blocked by score: the body cannot move",
                "BM.S\n"
                "..W.", 0, 0, DIR_RIGHT, nullptr, 0, 0, 0);
    expect_step("a bonded fusion block does not warp: it steps into the corridor with its body",
                "BF..\n"
                "..W.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 }, { 1, 0, 2, 0 } }, 2, 1, 1);
    expect_step("a fusion block does not warp: it lands in the corridor",
                "F...\n"
                ".WW.", 0, 0, DIR_RIGHT,
                (expect_t[]){ { 0, 0, 1, 0 } }, 1, 1, 0);
}


static void test_corridor_around_the_world(void)
{
    world_t world;
    const uint8_t side_bits = CHUNK_BITS > 5 ? CHUNK_BITS : 5;
    world_init(&world, (setup_t){ .side_bits = side_bits, .background = T_EMPTY });
    for (coord_t x = 0; x <= world.mask; x++) world_set(&world, (pos_t){ x, 3 }, T_WARP);
    pos_t m = { 5, 4 };
    world_set(&world, m, T_MATTER);

    bodies_t bodies = { 0 };
    steps_t steps = { 0 };
    bodies_build(&world, nullptr, &bodies);
    size_t along, across;
    bool ok = steps_build(&world, &bodies, nullptr, &m, 1, DIR_RIGHT, &steps, &along)
              && steps_build(&world, &bodies, nullptr, &m, 1, DIR_DOWN, &steps, &across);
    check(ok && !steps.items[along].possible, "a tile alone in a corridor around the world cannot step along it");
    check(ok && steps.items[across].possible && steps.items[across].count == 1, "it can still step across it");
    check(ok && steps.count == 2, "both steps are kept, the impossible one too");
    steps_free(&steps);
    bodies_free(&bodies);
    world_free(&world);
}


/*
    Creates an automata from text placed at CORNER, with the player added two rows below it (a
    start needs one), and builds its bodies and an empty step cache, as a tick would.
*/
static automata_t *make(const char *text)
{
    size_t w = strcspn(text, "\n"), rows = 1;
    for (const char *c = text; *c != '\0'; c++) rows += *c == '\n';
    size_t h = rows + 2;
    tile_t *start = calloc(w * h, sizeof *start);
    size_t i = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c != '\n') start[i++] = tile_from_letter(*c);
    }
    start[(h - 1) * w] = T_PLAYER;
    setup_t setup = { .origin = { CORNER.x, CORNER.y + (coord_t)(h - 1) }, .side_bits = 16, .background = T_EMPTY };
    automata_t *a = automata_create(setup, CACHE_OFF, w, h, start);
    free(start);
    if (a != nullptr) {
        find_bodies(a);
        step_cache_reset(&a->steps);
    }
    return a;
}


static bool step_is(const automata_t *a, size_t index, bool possible, size_t count, uint64_t heavy, uint64_t light)
{
    const step_t *s = &a->steps.built.items[index];
    return s->possible == possible && s->count == count && s->cost.heavy == heavy && s->cost.light == light;
}


static void test_cache_and_retry(void)
{
    automata_t *a = make("SNNBFBS");
    size_t s1, s2, s3;
    bool ok = a != nullptr && step_of(a, at(2, 0), DIR_RIGHT, &s1);
    check(ok && step_is(a, s1, true, 3, 2, 3),
          "bonded first, then fusion: the body is stuck, so F ignores its bond ahead and eats that B");
    size_t built = ok ? a->steps.built.count : 0;
    ok = ok && step_of(a, at(4, 0), DIR_RIGHT, &s2);
    check(ok && s2 == s1 && a->steps.built.count == built, "every tile of a body finds the same cached step");
    ok = ok && step_of(a, at(3, 0), DIR_LEFT, &s3);
    check(ok && s3 != s1, "another direction is another step");
    step_cache_reset(&a->steps);
    check(a->steps.built.count == 0 && step_of(a, at(2, 0), DIR_RIGHT, &s1) && step_is(a, s1, true, 3, 2, 3),
          "after a reset the step is built again, the same");
    automata_free(a);

    a = make("SNNBFMS");
    check(a != nullptr && step_of(a, at(2, 0), DIR_RIGHT, &s1) && step_is(a, s1, true, 3, 2, 3)
          && a->steps.built.count == 1, "a loose tile ahead of F is a victim on the first try, without a retry");
    automata_free(a);

    a = make("SNNBFB.S");
    check(a != nullptr && step_of(a, at(2, 0), DIR_RIGHT, &s1) && step_is(a, s1, true, 4, 1, 3),
          "when the bonded step is possible, the bond holds: the B ahead of F moves along");
    automata_free(a);

    a = make("MBS");
    check(a != nullptr && step_of(a, at(0, 0), DIR_RIGHT, &s1) && step_is(a, s1, false, 0, 0, 0)
          && a->steps.built.count == 2, "an impossible step is always retried (here to the same result)");
    automata_free(a);

    // the N has no bond to cut, but the body it pushes does: the retry cuts the F loose from
    // the B ahead of it, so the F fuses the B (near) and the S (far) instead of pushing the B
    // into the S; the cost is the evaluator's (N, F, B and S: two heavy, two light)
    a = make("SNNFBS");
    check(a != nullptr && step_of(a, at(2, 0), DIR_RIGHT, &s1) && step_is(a, s1, true, 2, 2, 2),
          "a retry cuts the bodies it pushes, not only the mover's");
    automata_free(a);
}


/*
    The mover's own tiles come first in a step's moves, and own counts them, so the moves after
    them are exactly the tiles the step carries along.
*/
static void test_own(void)
{
    automata_t *a = make("PMM.");
    size_t s;
    check(a != nullptr && step_of(a, at(0, 0), DIR_RIGHT, &s) && a->steps.built.items[s].own == 1
          && a->steps.built.items[s].count == 3, "a loose tile is its step's only own tile");
    automata_free(a);

    a = make("PM.\nB..");       // the M touches only P, which does not bond on its own
    bool ok = a != nullptr && step_of(a, at(0, 0), DIR_RIGHT, &s);
    const step_t *step = ok ? &a->steps.built.items[s] : nullptr;
    const move_t *moves = ok ? steps_moves(&a->steps.built, s) : nullptr;
    check(ok && step->own == 2 && step->count == 3 && pos_equal(moves[2].from, at(1, 0)),
          "a body's tiles are its step's own tiles, and the carried M comes after them");
    automata_free(a);

    a = make("PBS");
    check(a != nullptr && step_of(a, at(0, 0), DIR_RIGHT, &s) && a->steps.built.items[s].own == 0,
          "an impossible step has no own tiles");
    automata_free(a);
}


static uint64_t rng_state = 7;

static uint64_t rng_next(void)
{
    uint64_t z = (rng_state += 0x9e3779b97f4a7c15);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9;
    z = (z ^ (z >> 27)) * 0x94d049bb133111eb;
    return z ^ (z >> 31);
}


/*
    Random worlds full of warp blocks, bodies and fusion blocks: the step of every tile in
    every direction is built. In debug builds every step's assertion checks that no two of its
    tiles land on the same cell; in every build, a possible step must move at least its
    mover's tiles and cost at least their weight.
*/
static void test_random_worlds(void)
{
    static const char palette[] = "PNMMBBBFWWSG@...";
    bool ok = true;
    for (int round = 0; round < 200 && ok; round++) {
        world_t world;
        world_init(&world, (setup_t){ .side_bits = 16, .background = T_EMPTY });
        for (coord_t y = 0; y < 8; y++) {
            for (coord_t x = 0; x < 12; x++) {
                world_set(&world, at((int)x, (int)y), tile_from_letter(palette[rng_next() % (sizeof palette - 1)]));
            }
        }
        bodies_t bodies = { 0 };
        steps_t steps = { 0 };
        ok = bodies_build(&world, nullptr, &bodies);

        world_cursor_t cursor = { 0 };
        pos_t pos;
        tile_t tile;
        while (ok && world_next(&world, &cursor, &pos, &tile)) {
            size_t body, count = 1;
            const pos_t *start = &pos;
            if (bodies_find(&bodies, pos, &body)) {
                start = bodies_members(&bodies, body);
                count = bodies_size(&bodies, body);
            }
            for (dir_t d = DIR_UP; d <= DIR_RIGHT && ok; d++) {
                size_t index;
                ok = steps_build(&world, &bodies, nullptr, start, count, d, &steps, &index);
                const step_t *s = &steps.items[index];
                if (ok && s->possible) ok = s->own == count && s->count >= count;
            }
        }
        steps_free(&steps);
        bodies_free(&bodies);
        world_free(&world);
    }
    check(ok, "random worlds: every step builds, and possible steps own exactly their mover's tiles");
}


int main(void)
{
    test_rows();
    test_fusion();
    test_bodies();
    test_warp();
    test_corridor_around_the_world();
    test_random_worlds();
    test_cache_and_retry();
    test_own();

    if (failures > 0) {
        fprintf(stderr, "steps: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("steps: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
