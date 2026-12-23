/*
    Tests for automata/internal/wishes: hand-made worlds, each with the wishes every mover
    should end up with. The expected wishes are the ones the evaluator lists for the same world.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/bodies.h"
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
    including the wishes.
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
    if (!decide_wishes(a)) {
        automata_free(a);
        return nullptr;
    }
    return a;
}


// the wish of the mover that holds (x, y): its direction, or -1 if it has none
static int wish_at(const automata_t *a, int x, int y)
{
    pos_t mover = bodies_mover(&a->bodies, at(x, y));
    for (size_t i = 0; i < a->wishes.count; i++) {
        if (pos_equal(a->wishes.items[i].mover, mover)) return (int)a->wishes.items[i].dir;
    }
    return -1;
}


/*
    Checks a world's wishes. `expected` lists the movers that wish to step, as (x, y, dir); every
    other mover must have no wish.
*/
typedef struct {
    int x, y;
    dir_t dir;
} expect_t;

static void expect_wishes(const char *what, const char *text, const expect_t *expected, size_t count)
{
    automata_t *a = make(text);
    bool ok = a != nullptr && a->wishes.count == count;
    for (size_t e = 0; e < count && ok; e++) {
        ok = wish_at(a, expected[e].x, expected[e].y) == (int)expected[e].dir;
    }
    // every wish is the cached step of its mover in its direction, and that step is possible
    for (size_t i = 0; ok && i < a->wishes.count; i++) {
        const wish_t *wish = &a->wishes.items[i];
        const step_t *step = &a->steps.built.items[wish->step];
        ok = step->possible && step->dir == wish->dir;
    }
    check(ok, what);
    automata_free(a);
}


static void test_gating(void)
{
    expect_wishes("attraction: the cheaper step keeps the arrow (N is light)", "P.N",
                  (expect_t[]){ { 2, 0, DIR_LEFT } }, 1);
    expect_wishes("repulsion on a tie: both keep their arrows", "PP",
                  (expect_t[]){ { 0, 0, DIR_LEFT }, { 1, 0, DIR_RIGHT } }, 2);
    expect_wishes("repulsion of two light blocks", "NN",
                  (expect_t[]){ { 0, 0, DIR_LEFT }, { 1, 0, DIR_RIGHT } }, 2);
    expect_wishes("repulsion: the dearer step (it pushes M) loses the arrow", "PPM",
                  (expect_t[]){ { 0, 0, DIR_LEFT } }, 1);
    expect_wishes("an impossible step never keeps; its partner keeps with an immovable weight", "SPP",
                  (expect_t[]){ { 2, 0, DIR_RIGHT } }, 1);
    expect_wishes("two impossible steps: no wishes", "SPPS", nullptr, 0);
}


static void test_resolve(void)
{
    expect_wishes("two equal arrows at a right angle are a diagonal: no wish", "PP\nP.",
                  (expect_t[]){ { 1, 0, DIR_RIGHT }, { 0, 1, DIR_DOWN } }, 2);
    expect_wishes("a repulsion inside one body cancels itself", "PP\nBB", nullptr, 0);
}


static void test_bodies(void)
{
    // the attraction is inside one body, so both steps are the body's and tie: the N decides
    expect_wishes("walker: an attraction inside a body ties, and the N keeps the arrow", "P.N\nBBB",
                  (expect_t[]){ { 1, 1, DIR_LEFT } }, 1);
    // each body's N keeps its pair's arrow, so the bodies wish towards each other (and will
    // lose the contest to each other later)
    expect_wishes("two-body walker: both bodies wish towards each other", "P.N\nB.B\nN.P",
                  (expect_t[]){ { 0, 1, DIR_RIGHT }, { 2, 1, DIR_LEFT } }, 2);
}


static void test_fallback(void)
{
    // the N keeps both arrows (it is lighter), they cancel, and each arrow passes to its P
    expect_wishes("fallback: a keeper with no direction passes the arrows to its partners", "P.N.P",
                  (expect_t[]){ { 0, 0, DIR_RIGHT }, { 4, 0, DIR_LEFT } }, 2);
    expect_wishes("no fallback when the keeper has a direction", "N.P.N",
                  (expect_t[]){ { 0, 0, DIR_RIGHT }, { 4, 0, DIR_LEFT } }, 2);
    expect_wishes("an extra arrow adds to the partner's own arrows", "PP.N.P",
                  (expect_t[]){ { 0, 0, DIR_LEFT }, { 1, 0, DIR_RIGHT }, { 5, 0, DIR_LEFT } }, 3);
    // both P are in bodies that S blocks: the N keeps two immovable arrows, which cancel, and
    // neither partner can step, so nobody wishes
    expect_wishes("no extra arrow for a partner that cannot step", "P.N.P\nBS.SB", nullptr, 0);
    expect_wishes("an attraction inside one body never falls back", "P.N.P\nBBBBB", nullptr, 0);
    // in a symmetric body like the one above, extra arrows would cancel anyway; these two
    // worlds were found by a random search for worlds where the evaluator gives different wishes
    // with and without the "different movers" condition, and the wishes are the evaluator's
    expect_wishes("an attraction inside one body never falls back (found by search)", "BMBN\nMNN.\nNNBP",
                  (expect_t[]){ { 1, 1, DIR_UP }, { 0, 2, DIR_LEFT } }, 2);
    expect_wishes("an attraction inside one body never falls back (found by search, 2)", "N.B.\nBMPB\n.B.B\nPNNB",
                  (expect_t[]){ { 0, 0, DIR_LEFT } }, 1);
}


int main(void)
{
    test_gating();
    test_resolve();
    test_bodies();
    test_fallback();

    if (failures > 0) {
        fprintf(stderr, "wishes: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("wishes: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
