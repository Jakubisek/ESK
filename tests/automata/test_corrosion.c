/*
    Tests for automata/internal/corrosion: hand-made worlds and the world one step of corrosion
    leaves (corrosion is the only phase run). The expected worlds are the evaluator's.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/corrosion.h"
#include "automata/internal/state.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


// the events of the last world corroded
static events_t last_events;


static const pos_t CORNER = { 100, 100 };


static pos_t at(int x, int y)
{
    return (pos_t){ CORNER.x + (coord_t)x, CORNER.y + (coord_t)y };
}


/*
    Creates an automata from text placed at CORNER (a start without a player gets one far
    away), on the given background, and runs one step of corrosion.
*/
static automata_t *make(const char *text, tile_t background)
{
    size_t w = strcspn(text, "\n"), h = 1;
    for (const char *c = text; *c != '\0'; c++) h += *c == '\n';
    tile_t *start = calloc(w * h, sizeof *start);
    size_t i = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c != '\n') start[i++] = tile_from_letter(*c);
    }
    setup_t setup = { .origin = CORNER, .side_bits = 16, .background = background };
    automata_t *a = automata_create(setup, CACHE_OFF, w, h, start);
    free(start);
    last_events = (events_t){ 0 };
    if (a != nullptr && !corrode(a, &last_events)) {
        automata_free(a);
        return nullptr;
    }
    return a;
}


// checks the world after corrosion, row by row, in the columns and rows of `before`
static void expect_world(const char *what, const char *before, const char *after)
{
    automata_t *a = make(before, T_EMPTY);
    bool ok = a != nullptr;
    size_t w = strcspn(before, "\n"), y = 0;
    tile_t row[64];
    for (const char *expected = after; *expected != '\0' && ok; y++) {
        automata_read_rect(a, at(0, (int)y), w, 1, row);
        for (size_t x = 0; x < w && ok; x++) ok = tile_letter(row[x]) == expected[x];
        expected += w;
        if (*expected == '\n') expected++;
    }
    check(ok, what);
    automata_free(a);
}


static void test_spreading(void)
{
    expect_world("corrosion spreads into a corrodible neighbour", "MC", "CC");
    check(last_events.destroyed[T_MATTER] == 1 && last_events.created[T_CORR] == 1, "one M destroyed, one C created");
    expect_world("only one step per tick: new corrosion waits for the next tick", "CMM", "CCM");
    expect_world("generators and score blocks are not corrodible", "CGS", "CGS");
    check(last_events.created[T_CORR] == 0, "nothing counted");
    expect_world("a tile reached by two corrosion tiles converts once", "CMC", "CCC");
    check(last_events.destroyed[T_MATTER] == 1 && last_events.created[T_CORR] == 1, "counted once");
    expect_world("an empty cell is an obstacle", "C.M", "C.M");
    expect_world("across warp space it is not", "C.M\n.W.", "C.C\n.W.");
}


static void test_matter_world(void)
{
    // the four background cells around the C are matter that was never stored
    automata_t *a = make("C", T_MATTER);
    check(a != nullptr && automata_get(a, at(1, 0)) == T_CORR && automata_get(a, at(-1, 0)) == T_CORR
          && automata_get(a, at(0, 1)) == T_CORR && automata_get(a, at(0, -1)) == T_CORR
          && automata_get(a, at(1, 1)) == T_MATTER && last_events.destroyed[T_MATTER] == 4,
          "in a matter world, corrosion spreads into the untouched background");
    automata_free(a);
}


int main(void)
{
    test_spreading();
    test_matter_world();

    if (failures > 0) {
        fprintf(stderr, "corrosion: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("corrosion: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
