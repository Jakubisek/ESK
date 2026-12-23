// Generated and maintained by Claude; not reviewed by Jakubisek.
// Benchmarks of whole ticks, with the time split by phase. Not a test: run it
// with `make bench` (a release build), never part of `make test`.
//
//   bench                  every built-in case
//   bench WORLD.txt TICKS  one world file (format: tests/worlds/README.md)
//
// Each case runs twice from the same start: once through automata_step_world(),
// which gives the times per tick and the memory held (automata_memory()), and
// once phase by phase, which gives the split. The two must reach the same world after every tick (compared by hash),
// so the split always describes the real tick.

#define _POSIX_C_SOURCE 199309L     // clock_gettime(), a monotonic clock

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "automata/internal/bodies.h"
#include "automata/internal/contests.h"
#include "automata/internal/corrosion.h"
#include "automata/internal/interact.h"
#include "automata/internal/moving.h"
#include "automata/internal/spawning.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/wishes.h"

static void fail(const char *message, const char *detail)
{
    fprintf(stderr, "bench: %s%s%s\n", message, detail ? ": " : "", detail ? detail : "");
    exit(EXIT_FAILURE);
}


static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}


// a start: w * h tiles, row by row; T_PLAYER somewhere, or none (the automata adds one far away)
typedef struct {
    tile_t *tiles;
    size_t w, h;
} start_t;


static start_t blank(size_t w, size_t h)
{
    start_t s = { calloc(w * h, sizeof(tile_t)), w, h };
    if (s.tiles == nullptr) fail("out of memory", nullptr);
    return s;
}


// a world file: rows are lines, spaces ignored, short rows padded with empty cells
static start_t load(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == nullptr) fail("cannot open", path);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = malloc((size_t)size + 1);
    if (text == nullptr || fread(text, 1, (size_t)size, f) != (size_t)size) fail("cannot read", path);
    text[size] = '\0';
    fclose(f);

    size_t w = 0, h = 0, col = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') { col = 0; continue; }
        if (*c == ' ' || *c == '\t' || *c == '\r') continue;
        if (++col > w) w = col;
        if (col == 1) h++;
    }
    start_t s = blank(w, h);
    size_t row = 0;
    col = 0;
    bool any = false;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') {
            if (any) row++;
            col = 0;
            any = false;
            continue;
        }
        if (*c == ' ' || *c == '\t' || *c == '\r') continue;
        tile_t t = tile_from_letter(*c);
        if (t >= T_COUNT) fail("unknown tile in", path);
        s.tiles[row * w + col++] = t;
        any = true;
    }
    free(text);
    return s;
}


// copies a machine into a grid, `gap` empty cells apart, without its player
static start_t grid(start_t machine, size_t across, size_t down, size_t gap)
{
    size_t cw = machine.w + gap, ch = machine.h + gap;
    start_t s = blank(cw * across, ch * down);
    for (size_t gy = 0; gy < down; gy++) {
        for (size_t gx = 0; gx < across; gx++) {
            for (size_t y = 0; y < machine.h; y++) {
                for (size_t x = 0; x < machine.w; x++) {
                    tile_t t = machine.tiles[y * machine.w + x];
                    s.tiles[(gy * ch + y) * s.w + gx * cw + x] = t == T_PLAYER ? T_EMPTY : t;
                }
            }
        }
    }
    return s;
}


static start_t square(tile_t tile, size_t side)
{
    start_t s = blank(side, side);
    for (size_t i = 0; i < side * side; i++) s.tiles[i] = tile;
    return s;
}


// S P . P P ... P P . P S, with `n` P in the middle row
static start_t long_row(size_t n)
{
    start_t s = blank(n + 7, 1);
    const char *ends = "SP.";
    for (size_t i = 0; i < 3; i++) {
        s.tiles[i] = tile_from_letter(ends[i]);
        s.tiles[n + 6 - i] = tile_from_letter(ends[i]);
    }
    for (size_t i = 0; i < n; i++) s.tiles[3 + i] = T_POS;
    return s;
}


static automata_t *create(start_t s)
{
    setup_t setup = { .origin = { 1u << 15, 1u << 15 }, .border = 0, .side_bits = 16, .background = T_EMPTY };
    automata_t *a = automata_create(setup, CACHE_OFF, s.w, s.h, s.tiles);
    if (a == nullptr) fail("the automata refused a start", nullptr);
    return a;
}


/*
    A field of 24 x 24 blocks of 10 x 10 bonded tiles (B and M in a checkerboard), two cells
    apart, with a 2 x 2 grid of score_v2 machines beside it: the blocks never move, so a tick's
    work is the machines, plus whatever the bodies cost.
*/
static start_t static_field(void)
{
    start_t machine = load("tests/worlds/machines/3t_score_v2.txt");
    start_t machines = grid(machine, 2, 2, 4);
    free(machine.tiles);
    size_t field_w = 24 * 12, field_h = 24 * 12;
    start_t s = blank(field_w + 4 + machines.w, field_h > machines.h ? field_h : machines.h);
    for (size_t by = 0; by < 24; by++) {
        for (size_t bx = 0; bx < 24; bx++) {
            for (size_t y = 0; y < 10; y++) {
                for (size_t x = 0; x < 10; x++) {
                    s.tiles[(by * 12 + y) * s.w + bx * 12 + x] = (x + y) % 2 ? T_MATTER : T_BOND;
                }
            }
        }
    }
    for (size_t y = 0; y < machines.h; y++) {
        for (size_t x = 0; x < machines.w; x++) s.tiles[y * s.w + field_w + 4 + x] = machines.tiles[y * machines.w + x];
    }
    free(machines.tiles);
    return s;
}


enum { BODIES, INTERACTIONS, WISHES, CONTESTS, MOVING, SPAWNING, CORROSION, PHASES };
static const char *PHASE_NAMES[PHASES] = {
    "bodies", "interactions", "wishes + steps", "contests", "moving", "spawning", "corrosion",
};


/*
    One tick, phase by phase, as tick() in automata.c runs it (the grab aside: no case grabs).
    The step cache is reset with the bodies, and steps are built on demand while the wishes are
    decided, so "wishes + steps" holds the building of every step.
*/
static void timed_tick(automata_t *a, double spent[PHASES])
{
    events_t events = { 0 };
    double t0 = now();
    bool ok = find_bodies(a);
    step_cache_reset(&a->steps);
    double t1 = now();
    ok = ok && find_interactions(a);
    double t2 = now();
    ok = ok && decide_wishes(a);
    double t3 = now();
    ok = ok && hold_contests(a);
    double t4 = now();
    ok = ok && find_spawns(a) && move_tiles(a, &events);
    double t5 = now();
    ok = ok && spawn(a, UINT64_MAX, &events);
    double t6 = now();
    ok = ok && corrode(a, &events);
    double t7 = now();
    if (!ok) fail("out of memory", nullptr);
    double t[] = { t0, t1, t2, t3, t4, t5, t6, t7 };
    for (int p = 0; p < PHASES; p++) spent[p] += t[p + 1] - t[p];
}


static int compare_doubles(const void *pa, const void *pb)
{
    double a = *(const double *)pa, b = *(const double *)pb;
    return (a > b) - (a < b);
}


static void run(const char *name, start_t s, unsigned ticks)
{
    automata_t *a = create(s), *b = create(s);
    free(s.tiles);
    double *times = malloc(ticks * sizeof *times), spent[PHASES] = { 0 };
    if (times == nullptr) fail("out of memory", nullptr);

    size_t peak = automata_memory(a);
    for (unsigned k = 0; k < ticks; k++) {
        events_t e;
        double t0 = now();
        if (automata_step_world(a, UINT64_MAX, &e) != STEP_OK) fail("a tick failed", name);
        times[k] = now() - t0;
        size_t held = automata_memory(a);
        if (held > peak) peak = held;
        timed_tick(b, spent);
        if (automata_hash(a) != automata_hash(b)) fail("the phases did not reach the tick's world", name);
    }

    double total = 0;
    for (unsigned k = 0; k < ticks; k++) total += times[k];
    double first = times[0], last = times[ticks - 1];
    qsort(times, ticks, sizeof *times, compare_doubles);
    double split = 0;
    for (int p = 0; p < PHASES; p++) split += spent[p];

    uint64_t tiles = 0;
    for (tile_t t = T_EMPTY + 1; t < T_COUNT; t++) tiles += t == T_BORDER ? 0 : automata_count(a, t);
    printf("%s: %u ticks, %llu tiles at the end\n", name, ticks, (unsigned long long)tiles);
    printf("  per tick: mean %.3f ms, median %.3f, min %.3f, max %.3f (first %.3f, last %.3f)\n",
           total / ticks * 1e3, times[ticks / 2] * 1e3, times[0] * 1e3, times[ticks - 1] * 1e3, first * 1e3, last * 1e3);
    printf("  memory: %.2f MB held at the end, %.2f MB at most\n", automata_memory(a) / 1048576.0, peak / 1048576.0);
    printf("  split:");
    for (int p = 0; p < PHASES; p++) printf(" %s %.0f%%%s", PHASE_NAMES[p], spent[p] / split * 100, p + 1 < PHASES ? "," : "\n");
    free(times);
    automata_free(a);
    automata_free(b);
}


int main(int argc, char **argv)
{
    if (argc == 3) {
        run(argv[1], load(argv[1]), (unsigned)strtoul(argv[2], nullptr, 10));
        return EXIT_SUCCESS;
    }
    if (argc != 1) {
        fprintf(stderr, "usage: bench               every built-in case\n"
                        "       bench WORLD.txt TICKS one world file\n");
        return EXIT_FAILURE;
    }

    run("square of P, 32 x 32", square(T_POS, 32), 200);
    run("square of P, 64 x 64", square(T_POS, 64), 200);
    start_t machine = load("tests/worlds/machines/3t_score_v2.txt");
    run("score_v2 machines, 16 x 16 grid", grid(machine, 16, 16, 4), 60);
    free(machine.tiles);
    // big bodies that never move next to running machines: what kept bodies are for
    run("static bodies (576 blocks of 100 tiles) beside 4 machines", static_field(), 60);
    for (size_t n = 100; n <= 800; n *= 2) {
        char name[64];
        snprintf(name, sizeof name, "long row, SP.P...P.PS with %zu P", n);
        run(name, long_row(n), n <= 200 ? 20 : 5);
    }
    return EXIT_SUCCESS;
}
