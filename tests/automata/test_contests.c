/*
    Tests for automata/internal/contests: hand-made worlds, each with the outcome every wish
    should get. The wishes and outcomes are the ones the evaluator lists for the same world.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/bodies.h"
#include "automata/internal/contests.h"
#include "automata/internal/interact.h"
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


static const pos_t CORNER = { 100, 100 };


static pos_t at(int x, int y)
{
    return (pos_t){ CORNER.x + (coord_t)x, CORNER.y + (coord_t)y };
}


/*
    Creates an automata from text placed at CORNER, with the player added three rows below it
    (a start needs one, and this far it takes no part), and runs the phases of a tick up to and
    including the contests.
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
    if (!decide_wishes(a) || !hold_contests(a)) {
        automata_free(a);
        return nullptr;
    }
    return a;
}


/*
    Checks a world's wishes and their outcomes. `expected` lists every wish, as the mover's
    tile (x, y), its direction and its outcome; there must be no other wish.
*/
typedef struct {
    int x, y;
    dir_t dir;
    outcome_t outcome;
} expect_t;

static void expect_outcomes(const char *what, const char *text, const expect_t *expected, size_t count)
{
    automata_t *a = make(text);
    bool ok = a != nullptr && a->wishes.count == count;
    for (size_t e = 0; e < count && ok; e++) {
        pos_t mover = bodies_mover(&a->bodies, at(expected[e].x, expected[e].y));
        bool found = false;
        for (size_t w = 0; w < a->wishes.count && !found; w++) {
            if (!pos_equal(a->wishes.items[w].mover, mover)) continue;
            found = a->wishes.items[w].dir == expected[e].dir && a->contests.outcomes[w] == expected[e].outcome;
        }
        ok = found;
    }
    check(ok, what);
    automata_free(a);
}


static void test_claims(void)
{
    expect_outcomes("nothing in common: every wish wins", "P..PP",
                    (expect_t[]){ { 3, 0, DIR_LEFT, OUTCOME_WON }, { 4, 0, DIR_RIGHT, OUTCOME_WON } }, 2);
    // the left N and the left P both land in the gap, and the P costs a heavy tile more
    expect_outcomes("the dearer wish wins a landing cell", "N.PP.N",
                    (expect_t[]){ { 0, 0, DIR_RIGHT, OUTCOME_LOST }, { 2, 0, DIR_LEFT, OUTCOME_WON },
                                  { 3, 0, DIR_RIGHT, OUTCOME_WON }, { 5, 0, DIR_LEFT, OUTCOME_LOST } }, 4);
    expect_outcomes("an equal cost: both lose", "PP.PP",
                    (expect_t[]){ { 0, 0, DIR_LEFT, OUTCOME_WON }, { 1, 0, DIR_RIGHT, OUTCOME_LOST },
                                  { 3, 0, DIR_LEFT, OUTCOME_LOST }, { 4, 0, DIR_RIGHT, OUTCOME_WON } }, 4);
    expect_outcomes("two-body walker: the bodies tie, and both lose", "P.N\nB.B\nN.P",
                    (expect_t[]){ { 0, 1, DIR_RIGHT, OUTCOME_LOST }, { 2, 1, DIR_LEFT, OUTCOME_LOST } }, 2);
    // the body (cost 3) loses to the P, and the N (cost 1) loses to the body all the same
    expect_outcomes("a wish that lost still beats a cheaper rival", "BN.NN\nN.PPN",
                    (expect_t[]){ { 0, 0, DIR_RIGHT, OUTCOME_LOST }, { 3, 0, DIR_LEFT, OUTCOME_LOST },
                                  { 2, 1, DIR_LEFT, OUTCOME_WON }, { 4, 1, DIR_DOWN, OUTCOME_WON } }, 4);
}


static void test_motions(void)
{
    // the N at (2,0) pushes the N at (3,0), which wishes the same way: one motion, no conflict
    expect_outcomes("a carried mover wishing the same way is one motion with its carrier", "BNNN",
                    (expect_t[]){ { 0, 0, DIR_LEFT, OUTCOME_WON }, { 2, 0, DIR_RIGHT, OUTCOME_WON },
                                  { 3, 0, DIR_RIGHT, OUTCOME_WON } }, 3);
    // the N at (1,1) would push the P at (2,1), which wishes down
    expect_outcomes("rigid row: carrying a mover that wishes another way blocks the row", "BPP\nNNP",
                    (expect_t[]){ { 1, 1, DIR_RIGHT, OUTCOME_ROW_BLOCKED }, { 2, 0, DIR_RIGHT, OUTCOME_WON },
                                  { 2, 1, DIR_DOWN, OUTCOME_WON } }, 3);
}


int main(void)
{
    test_claims();
    test_motions();

    if (failures > 0) {
        fprintf(stderr, "contests: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("contests: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
