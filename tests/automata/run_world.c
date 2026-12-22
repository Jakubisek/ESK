// Generated and maintained by Claude; not reviewed by Jakubisek.
// A test-only runner for the crosscheck (tools/crosscheck.sh): loads a world file
// and prints what the automata decides, in the same format as tools/esk_rules.py.
//
//   run_world WORLD.txt --wishes
//
// --wishes  the wishes of the world as loaded, one per line, sorted:
//           X Y DIR HEAVY LIGHT OUTCOME
//           X Y is the mover's top left tile (lowest y, then lowest x) in file
//           coordinates, HEAVY and LIGHT the counts of its step's cost, OUTCOME
//           what its contest decided: ok, row (row blocked) or lost.
//
// The world file format is described in tests/worlds/README.md.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "automata/internal/bodies.h"
#include "automata/internal/contests.h"
#include "automata/internal/interact.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/wishes.h"
#include "automata/internal/world.h"

static const char *DIR_NAMES[] = { "up", "down", "left", "right" };
static const char *OUTCOME_NAMES[] = { [OUTCOME_WON] = "ok", [OUTCOME_ROW_BLOCKED] = "row", [OUTCOME_LOST] = "lost" };

typedef struct {
    tile_t *tiles;      // w * h, row by row
    size_t w, h;
    bool has_player;
    size_t player_x, player_y;
} start_t;


static void fail(const char *message, const char *detail)
{
    fprintf(stderr, "run_world: %s%s%s\n", message, detail ? ": " : "", detail ? detail : "");
    exit(EXIT_FAILURE);
}


// reads the whole file; the caller frees it
static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == nullptr) fail("cannot open", path);
    size_t cap = 4096, len = 0;
    char *text = malloc(cap);
    size_t got;
    while (text != nullptr && (got = fread(text + len, 1, cap - len - 1, f)) > 0) {
        len += got;
        if (cap - len - 1 == 0) text = realloc(text, cap *= 2);
    }
    fclose(f);
    if (text == nullptr) fail("out of memory", nullptr);
    text[len] = '\0';
    return text;
}


// whether a character is skipped inside a row (alignment only)
static bool is_spacing(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}


/*
    Parses a world file into a rectangle: rows are lines, spacing is skipped, shorter rows are
    padded with empty cells. A final line break does not start another row.
*/
static start_t parse(const char *text)
{
    start_t s = { 0 };
    size_t row = 0, col = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') {
            row++;
            col = 0;
            continue;
        }
        if (is_spacing(*c)) continue;
        col++;
        if (col > s.w) s.w = col;
        s.h = row + 1;
    }
    if (s.w == 0) fail("the world is empty", nullptr);

    s.tiles = calloc(s.w * s.h, sizeof *s.tiles);      // T_EMPTY is 0
    if (s.tiles == nullptr) fail("out of memory", nullptr);
    row = col = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') {
            row++;
            col = 0;
            continue;
        }
        if (is_spacing(*c)) continue;
        tile_t tile = tile_from_letter(*c);
        if (tile >= T_COUNT) {
            char letter[2] = { *c, '\0' };
            fail("unknown tile", letter);
        }
        if (tile == T_PLAYER) {
            if (s.has_player) fail("more than one player", nullptr);
            s.has_player = true;
            s.player_x = col;
            s.player_y = row;
        }
        s.tiles[row * s.w + col] = tile;
        col++;
    }
    return s;
}


typedef struct {
    int64_t x, y;       // the mover's top left tile, in file coordinates
    dir_t dir;
    cost_t cost;
    outcome_t outcome;
} listed_t;


static int compare_listed(const void *pa, const void *pb)
{
    const listed_t *a = pa, *b = pb;
    if (a->y != b->y) return a->y < b->y ? -1 : 1;
    if (a->x != b->x) return a->x < b->x ? -1 : 1;
    return 0;
}


/*
    The wishes listing. File coordinates are offsets from the start's top left corner, which
    automata_create() put on the origin, or on the origin minus the player's place when the
    start has a player.
*/
static void print_wishes(automata_t *a, const start_t *s)
{
    if (!find_bodies(a) || !find_interactions(a)) fail("out of memory", nullptr);
    step_cache_reset(&a->steps);
    if (!decide_wishes(a) || !hold_contests(a)) fail("out of memory", nullptr);

    pos_t corner = a->world.setup.origin;
    if (s->has_player) corner = (pos_t){ corner.x - (coord_t)s->player_x, corner.y - (coord_t)s->player_y };

    listed_t *listed = calloc(a->wishes.count + 1, sizeof *listed);
    if (listed == nullptr) fail("out of memory", nullptr);
    for (size_t i = 0; i < a->wishes.count; i++) {
        const wish_t *wish = &a->wishes.items[i];
        const pos_t *members = &wish->mover;
        size_t count = 1, body;
        if (bodies_find(&a->bodies, wish->mover, &body)) {
            members = bodies_members(&a->bodies, body);
            count = bodies_size(&a->bodies, body);
        }
        listed_t top_left = { .x = INT64_MAX, .y = INT64_MAX };
        for (size_t m = 0; m < count; m++) {
            offset_t o = world_offset(&a->world, corner, members[m]);
            listed_t here = { .x = o.x, .y = o.y };
            if (compare_listed(&here, &top_left) < 0) top_left = here;
        }
        top_left.dir = wish->dir;
        top_left.cost = a->steps.built.items[wish->step].cost;
        top_left.outcome = a->contests.outcomes[i];
        listed[i] = top_left;
    }
    qsort(listed, a->wishes.count, sizeof *listed, compare_listed);
    for (size_t i = 0; i < a->wishes.count; i++) {
        const listed_t *l = &listed[i];
        printf("%lld %lld %s %llu %llu %s\n", (long long)l->x, (long long)l->y, DIR_NAMES[l->dir],
               (unsigned long long)l->cost.heavy, (unsigned long long)l->cost.light, OUTCOME_NAMES[l->outcome]);
    }
    free(listed);
}


int main(int argc, char **argv)
{
    if (argc != 3 || strcmp(argv[2], "--wishes") != 0) {
        fprintf(stderr, "usage: run_world WORLD.txt --wishes\n");
        return EXIT_FAILURE;
    }
    char *text = read_file(argv[1]);
    start_t s = parse(text);
    free(text);

    // the origin in the middle of the world, so the player of a world without one (put at
    // 0,0 with no border) is as far from it as possible
    setup_t setup = { .origin = { 1u << 15, 1u << 15 }, .border = 0, .side_bits = 16, .background = T_EMPTY };
    automata_t *a = automata_create(setup, s.w, s.h, s.tiles);
    free(s.tiles);
    if (a == nullptr) fail("the automata refused the world", argv[1]);

    print_wishes(a, &s);
    automata_free(a);
    return EXIT_SUCCESS;
}
