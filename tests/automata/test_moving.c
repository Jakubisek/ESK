/*
    Tests for automata/internal/moving: hand-made worlds, each with the world one tick of moving
    should leave, the stage every winner moves in, and the tiles fusion destroys and creates.
    The expected worlds are the evaluator's.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/bodies.h"
#include "automata/internal/contests.h"
#include "automata/internal/interact.h"
#include "automata/internal/moving.h"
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


// the events of the last world make() moved
static events_t last_events;


static const pos_t CORNER = { 100, 100 };


static pos_t at(int x, int y)
{
    return (pos_t){ CORNER.x + (coord_t)x, CORNER.y + (coord_t)y };
}


/*
    Creates an automata from text placed at CORNER, with the player added three rows below it
    (a start needs one, and this far it takes no part), and runs the phases of a tick up to and
    including the moving.
*/
static automata_t *make(const char *text)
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
    automata_t *a = automata_create(setup, CACHE_OFF, w, h, start);
    free(start);
    if (a == nullptr) return nullptr;
    if (!find_bodies(a) || !find_interactions(a)) {
        automata_free(a);
        return nullptr;
    }
    step_cache_reset(&a->steps);
    last_events = (events_t){ 0 };
    if (!decide_wishes(a) || !hold_contests(a) || !move_tiles(a, &last_events)) {
        automata_free(a);
        return nullptr;
    }
    return a;
}


/*
    Checks the world after moving. `after` holds the rows of `before`, each widened by one cell
    on both sides (moves along a row may leave the original columns); the player, added below
    by make(), is not part of it.
*/
static void expect_world(const char *what, const char *before, const char *after)
{
    automata_t *a = make(before);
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


// the stage of the winner whose mover holds (x, y): 1 or 2, or 0 if it has no winning wish
static int stage_at(const automata_t *a, int x, int y)
{
    pos_t mover = bodies_mover(&a->bodies, at(x, y));
    for (size_t w = 0; w < a->wishes.count; w++) {
        if (!pos_equal(a->wishes.items[w].mover, mover)) continue;
        if (a->contests.outcomes[w] != OUTCOME_WON) return 0;
        return a->moving.late[w] ? 2 : 1;
    }
    return 0;
}


static void test_moves(void)
{
    expect_world("two P step towards the N", "P.N.P", "..PNP..");
    expect_world("light Ns push the P rows apart", "PPNNPP", "PPN..NPP");
    expect_world("a carried mover moves once, with its carrier", "BNNN", "BN..NN");
    expect_world("fusion blocks pushed onto empty cells", "FNNF..NN", "FN..NFN..N");
    expect_world("a body and the mover it carries", ".M.FB.\nFNNNNN", "..M..FB.\nFNNN..NN");
}


static void test_stages(void)
{
    automata_t *a = make("FNNF..NN");
    check(a != nullptr && stage_at(a, 1, 0) == 2 && stage_at(a, 2, 0) == 2
          && stage_at(a, 6, 0) == 1 && stage_at(a, 7, 0) == 1,
          "a winner moving a fusion block is late, the others are not");
    automata_free(a);

    // the body {F, B, N} moves right and carries the N at (5,1), which has no fusion block of
    // its own; the Ns on the left push the F at (0,1)
    a = make(".M.FB.\nFNNNNN");
    check(a != nullptr && stage_at(a, 3, 0) == 2 && stage_at(a, 5, 1) == 2 && stage_at(a, 1, 1) == 2
          && stage_at(a, 2, 1) == 2 && stage_at(a, 3, 1) == 2,
          "a winner carried by a late winner is late too: one motion moves in one stage");
    automata_free(a);

    a = make("P.N.P");
    check(a != nullptr && stage_at(a, 0, 0) == 1 && stage_at(a, 4, 0) == 1, "without fusion blocks everything is early");
    automata_free(a);
}


/*
    Checks the counts of destroyed and created tiles of the last world moved, given as text:
    every letter is one tile of that kind (so "MM" is two matter blocks); all other counts must
    be zero.
*/
static bool events_are(const char *destroyed, const char *created)
{
    uint64_t expected_destroyed[T_COUNT] = { 0 }, expected_created[T_COUNT] = { 0 };
    for (const char *c = destroyed; *c != '\0'; c++) expected_destroyed[tile_from_letter(*c)]++;
    for (const char *c = created; *c != '\0'; c++) expected_created[tile_from_letter(*c)]++;
    for (tile_t t = 0; t < T_COUNT; t++) {
        if (last_events.destroyed[t] != expected_destroyed[t] || last_events.created[t] != expected_created[t]) return false;
    }
    return true;
}


static void test_fusion(void)
{
    expect_world("fusion blocks destroy their near victims", "MFNNFM", ".FN..NF.");
    check(events_are("MM", ""), "two matter blocks destroyed");

    // M + M is N: each far M turns into N
    expect_world("a far victim turns into the recipe product", "MMFNNFMM", ".NFN..NFN.");
    check(events_are("MMMM", "NN"), "two near M destroyed, two far M converted into N");

    expect_world("a fusion block that destroys corrosion becomes a score block", "CFNNFC", ".SN..NS.");
    check(events_are("CCFF", "SS"), "two C destroyed, two F turned into S");

    // the N at (4,0) carries the N at (3,0), and both move the F at (2,0): it is one block
    // reaching the far M, so N + M is P
    expect_world("a fusion block moved by two winners of one motion counts once", "MNFNNNFF", ".PFNN.NFF.");
    check(events_are("NM", "P"), "the near N destroyed, the far M converted into P");

    // the P at (3,0) pushes the F at (4,0) onto the N at (5,0), which moves up in stage 1
    expect_world("a tile moving away in stage 1 is no victim", "MFPPFN\n..M.MN", ".FP..PF.\n...M.M..");
    check(events_are("M", ""), "only the near M on the left is destroyed");
}


int main(void)
{
    test_moves();
    test_stages();
    test_fusion();

    if (failures > 0) {
        fprintf(stderr, "moving: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("moving: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
