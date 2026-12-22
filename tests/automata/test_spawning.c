/*
    Tests for automata/internal/spawning: hand-made worlds, each with the world one tick of
    moving and spawning should leave. The expected worlds are the evaluator's (which has no
    budget; the budget's all or nothing rule is checked on the same worlds).
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/bodies.h"
#include "automata/internal/contests.h"
#include "automata/internal/interact.h"
#include "automata/internal/moving.h"
#include "automata/internal/spawning.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/util.h"
#include "automata/internal/wishes.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


// the events of the last world make() ran
static events_t last_events;


static const pos_t CORNER = { 100, 100 };


static pos_t at(int x, int y)
{
    return (pos_t){ CORNER.x + (coord_t)x, CORNER.y + (coord_t)y };
}


/*
    Creates an automata from text placed at CORNER, with the player added three rows below it
    (a start needs one, and this far it takes no part), and runs the phases of a tick up to and
    including the spawning.
*/
static automata_t *make(const char *text, uint64_t max_spawns)
{
    size_t w = strcspn(text, "\n"), rows = 1;
    for (const char *c = text; *c != '\0'; c++) rows += *c == '\n';
    size_t h = rows + 3;
    tile_t *start = calloc(w * h, sizeof *start);
    size_t i = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c != '\n') start[i++] = tile_from_letter(*c);
    }
    start[(h - 1) * w] = T_PLAYER;
    setup_t setup = { .origin = { CORNER.x, CORNER.y + (coord_t)(h - 1) }, .side_bits = 16, .background = T_EMPTY };
    automata_t *a = automata_create(setup, w, h, start);
    free(start);
    if (a == nullptr) return nullptr;
    if (!find_bodies(a) || !find_interactions(a)) {
        automata_free(a);
        return nullptr;
    }
    step_cache_reset(&a->steps);
    last_events = (events_t){ 0 };
    if (!decide_wishes(a) || !hold_contests(a) || !find_spawns(a) || !move_tiles(a, &last_events)
        || !spawn(a, max_spawns, &last_events)) {
        automata_free(a);
        return nullptr;
    }
    return a;
}


/*
    Checks the world after moving and spawning. `after` holds the rows of `before`, each widened by one cell
    on both sides (moves along a row may leave the original columns); the player, added below
    by make(), is not part of it.
*/
static void expect_world(const char *what, const char *before, uint64_t max_spawns, const char *after)
{
    automata_t *a = make(before, max_spawns);
    bool ok = a != nullptr;
    size_t w = strcspn(before, "\n") + 2, rows = 1;
    for (const char *c = before; *c != '\0'; c++) rows += *c == '\n';

    tile_t row[64];
    const char *expected = after;
    for (size_t y = 0; y < rows && ok; y++) {
        automata_read_rect(a, at(-1, (int)y), w, 1, row);
        for (size_t x = 0; x < w && ok; x++) ok = tile_letter(row[x]) == expected[x];
        expected += w;
        if (*expected == '\n') expected++;
    }
    check(ok, what);
    automata_free(a);
}


static void test_spawns(void)
{
    // the body {G, B, N} moves right (the N is attracted by the P), away from the M
    expect_world("a generator moving away from matter spawns", "MGBN.P", UINT64_MAX, ".MMGBNP.");
    check(last_events.spawns == 1 && last_events.created[T_MATTER] == 1, "one spawn, counted as created matter");

    expect_world("a generator in warp space does not spawn", "MGBN.P\n.W....", UINT64_MAX, ".M.GBNP.\n..W.....");
    check(last_events.spawns == 0 && last_events.created[T_MATTER] == 0, "no spawn counted");

    // the two bodies repel: the G moves right, while the M behind it moves left with the
    // other body, so the matter does not stay put (and nothing refills the G's cell)
    expect_world("no spawn when the matter behind moves too", "BPP\nMGB", UINT64_MAX, "BP..P\nM..GB");
    check(last_events.spawns == 0, "no spawn counted");

    expect_world("two generators, two spawns", "MGBN.P\n......\nMGBN.P", UINT64_MAX,
                 ".MMGBNP.\n........\n.MMGBNP.");
    check(last_events.spawns == 2, "two spawns counted");
}


static void test_budget(void)
{
    expect_world("a spawn within the budget happens", "MGBN.P", 1, ".MMGBNP.");
    expect_world("with no budget, nothing spawns", "MGBN.P", 0, ".M.GBNP.");
    check(last_events.spawns == 0 && last_events.created[T_MATTER] == 0, "and nothing is counted");
    expect_world("all or nothing: two spawns over a budget of one, none happens", "MGBN.P\n......\nMGBN.P", 1,
                 ".M.GBNP.\n........\n.M.GBNP.");
    expect_world("two spawns within a budget of two both happen", "MGBN.P\n......\nMGBN.P", 2,
                 ".MMGBNP.\n........\n.MMGBNP.");
}


int main(void)
{
    test_spawns();
    test_budget();

    if (failures > 0) {
        fprintf(stderr, "spawning: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("spawning: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
