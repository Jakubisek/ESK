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
//   run_world WORLD.txt --cells TICKS [-i KEYS] [--reload | --cache]
//
// --cells   the world after each action of the -i keys (< > ^ v, and . for a
//           tick) and each of the first TICKS ticks (the keys' ticks included):
//           a line "action K" or "tick K", a line "score S" (the score so far:
//           every score block destroyed), then every tile as "X Y LETTER", in
//           file coordinates, sorted by y, then x. The player a world without
//           one gets is left out, since the evaluator has none.
//
// --reload  (after the other options) after every step, the automata is
//           replaced by one decoded from its own snapshot. The snapshot must
//           decode, encode to the same bytes again and keep the hash, or the
//           runner fails; the listing must then not change at all.
//
// --cache   (after the other options) the automata caches periodic regions
//           (max_period 32, no memory limit). The listing must not change at
//           all, and the runner fails if a tick ever wrote into a replayed
//           region (which a correct automata never does).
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
        if (*c == '\n' || *c == '/') {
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
        if (*c == '\n' || *c == '/') {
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


// the corner of the start: the origin, or the origin minus the player's place in the start
static pos_t start_corner(const automata_t *a, const start_t *s)
{
    pos_t corner = automata_setup(a).origin;
    if (s->has_player) corner = (pos_t){ corner.x - (coord_t)s->player_x, corner.y - (coord_t)s->player_y };
    return corner;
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

    pos_t corner = start_corner(a, s);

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


typedef struct {
    int64_t x, y;
    tile_t tile;
} cell_t;


static int compare_cells(const void *pa, const void *pb)
{
    const cell_t *a = pa, *b = pb;
    if (a->y != b->y) return a->y < b->y ? -1 : 1;
    if (a->x != b->x) return a->x < b->x ? -1 : 1;
    return 0;
}


// the direction of a key, or false for a tick ('.') or anything else
static bool key_dir(char key, dir_t *dir)
{
    switch (key) {
        case '^': *dir = DIR_UP; return true;
        case 'v': *dir = DIR_DOWN; return true;
        case '<': *dir = DIR_LEFT; return true;
        case '>': *dir = DIR_RIGHT; return true;
        default: return false;
    }
}


/*
    The --cells listing: the keys first (actions, and ticks for '.'), then ticks until there
    were `ticks` of them, printing every tile after each step.
*/
/*
    Replaces the automata by one decoded from its snapshot, and checks that nothing was lost:
    the new one encodes to the same bytes and has the same hash.
*/
static automata_t *reload(automata_t *a)
{
    uint8_t *bytes = nullptr, *again = nullptr;
    size_t len = 0, len_again = 0;
    if (!automata_encode(a, &bytes, &len)) fail("encoding failed", nullptr);
    automata_t *b = automata_decode(bytes, len, CACHE_OFF);
    if (b == nullptr) fail("a snapshot was refused", nullptr);
    if (!automata_encode(b, &again, &len_again)) fail("encoding failed", nullptr);
    if (len != len_again || memcmp(bytes, again, len) != 0) fail("a decoded snapshot encodes differently", nullptr);
    if (automata_hash(a) != automata_hash(b)) fail("a decoded snapshot has a different hash", nullptr);
    free(bytes);
    free(again);
    automata_free(a);
    return b;
}


static automata_t *print_cells(automata_t *a, const start_t *s, unsigned long ticks, const char *keys, bool reloads)
{
    pos_t corner = start_corner(a, s);
    cell_t *cells = nullptr;
    size_t cap = 0;
    unsigned long done = 0, actions = 0;
    uint64_t score = 0;
    while (*keys != '\0' || done < ticks) {
        char key = *keys != '\0' ? *keys++ : '.';
        dir_t dir;
        bool action = key_dir(key, &dir);
        if (!action && key != '.') continue;

        events_t events;
        step_status_t status = action ? automata_step_action(a, dir, RULES_NORMAL, UINT64_MAX, &events)
                                      : automata_step_world(a, UINT64_MAX, &events);
        if (status != STEP_OK) fail("a step failed", status == STEP_OUT_OF_MEMORY ? "out of memory" : "invalid state");
        score += events.destroyed[T_SCORE];
        if (reloads) a = reload(a);

        size_t count = 0;
        world_cursor_t cursor = { 0 };
        pos_t pos;
        tile_t tile;
        while (world_next(&a->world, &cursor, &pos, &tile)) {
            if (tile == T_EMPTY || (tile == T_PLAYER && !s->has_player)) continue;
            if (count == cap) {
                cap = cap ? cap * 2 : 256;
                cells = realloc(cells, cap * sizeof *cells);
                if (cells == nullptr) fail("out of memory", nullptr);
            }
            offset_t o = world_offset(&a->world, corner, pos);
            cells[count++] = (cell_t){ .x = o.x, .y = o.y, .tile = tile };
        }
        if (count > 0) qsort(cells, count, sizeof *cells, compare_cells);
        if (action) printf("action %lu\n", ++actions);
        else printf("tick %lu\n", ++done);
        printf("score %llu\n", (unsigned long long)score);
        for (size_t i = 0; i < count; i++) printf("%lld %lld %c\n", (long long)cells[i].x, (long long)cells[i].y, tile_letter(cells[i].tile));
    }
    free(cells);
    return a;
}


int main(int argc, char **argv)
{
    bool wishes = argc == 3 && strcmp(argv[2], "--wishes") == 0;
    bool reloads = argc > 4 && strcmp(argv[argc - 1], "--reload") == 0;
    bool caches = argc > 4 && strcmp(argv[argc - 1], "--cache") == 0;
    int args = reloads || caches ? argc - 1 : argc;
    bool cells = (args == 4 || (args == 6 && strcmp(argv[4], "-i") == 0)) && strcmp(argv[2], "--cells") == 0;
    if (!wishes && !cells) {
        fprintf(stderr, "usage: run_world WORLD.txt --wishes\n"
                        "       run_world WORLD.txt --cells TICKS [-i KEYS] [--reload | --cache]\n");
        return EXIT_FAILURE;
    }
    char *text = read_file(argv[1]);
    start_t s = parse(text);
    free(text);

    // the origin in the middle of the world, so the player of a world without one (put at
    // 0,0 with no border) is as far from it as possible
    setup_t setup = { .origin = { 1u << 15, 1u << 15 }, .border = 0, .side_bits = 16, .background = T_EMPTY };
    cache_setup_t cache = caches ? (cache_setup_t){ .max_period = 32, .max_bytes = SIZE_MAX } : CACHE_OFF;
    automata_t *a = automata_create(setup, cache, s.w, s.h, s.tiles);
    free(s.tiles);
    if (a == nullptr) fail("the automata refused the world", argv[1]);

    if (wishes) print_wishes(a, &s);
    else a = print_cells(a, &s, strtoul(argv[3], nullptr, 10), args == 6 ? argv[5] : "", reloads);
    if (a->cache.overwritten > 0) fail("a tick wrote into a replayed region", nullptr);
    automata_free(a);
    return EXIT_SUCCESS;
}
