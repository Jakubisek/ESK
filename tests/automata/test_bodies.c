/*
    Tests for automata/internal/bodies: hand-made cases for the bonding rules, and random
    worlds compared with a second, deliberately simple implementation (a flood fill over a
    small grid), with and without cut bonds, across the seam.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/bodies.h"
#include "automata/internal/state.h"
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


static uint64_t rng_state = 2024;

static uint64_t rng_next(void)
{
    uint64_t z = (rng_state += 0x9e3779b97f4a7c15);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9;
    z = (z ^ (z >> 27)) * 0x94d049bb133111eb;
    return z ^ (z >> 31);
}


// writes text into the world with its top left corner at `corner`; '.' leaves a cell as it is
static void put(world_t *world, pos_t corner, const char *text)
{
    pos_t pos = corner;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') {
            pos.x = corner.x;
            pos.y++;
            continue;
        }
        if (*c != '.') world_set(world, pos, tile_from_letter(*c));
        pos.x++;
    }
}


static pos_t at(pos_t corner, coord_t x, coord_t y)
{
    return (pos_t){ corner.x + x, corner.y + y };
}


// builds the bodies of a text world and returns how many there are
static size_t count_bodies(const char *text, const dir_t *cut, bodies_t *bodies, pos_t *corner)
{
    world_t world;
    world_init(&world, (setup_t){ .side_bits = 16, .background = T_EMPTY });
    *corner = (pos_t){ 100, 100 };
    put(&world, *corner, text);
    bool ok = bodies_build(&world, cut, bodies);
    world_free(&world);
    return ok ? bodies->count : SIZE_MAX;
}


static bool same_body(const bodies_t *bodies, pos_t a, pos_t b)
{
    size_t ba, bb;
    return bodies_find(bodies, a, &ba) && bodies_find(bodies, b, &bb) && ba == bb;
}


static void test_bonds(void)
{
    bodies_t b = { 0 };
    pos_t c;

    check(count_bodies("BM", nullptr, &b, &c) == 1 && same_body(&b, at(c, 0, 0), at(c, 1, 0)),
          "a bonding block bonds to matter next to it");
    check(count_bodies("MBM", nullptr, &b, &c) == 1 && bodies_size(&b, 0) == 3, "to both sides");
    check(count_bodies("BMB", nullptr, &b, &c) == 1 && bodies_size(&b, 0) == 3,
          "a matter block between two bonding blocks joins them");
    check(count_bodies("B\nM\nP", nullptr, &b, &c) == 1 && bodies_size(&b, 0) == 2
          && !bodies_find(&b, at(c, 0, 2), nullptr), "bonds are only ever to a bonding block: M and P below it stay apart");
    check(count_bodies("MM", nullptr, &b, &c) == 0, "two matter blocks do not bond");
    check(count_bodies("B.B", nullptr, &b, &c) == 0, "bonds need touching tiles");
    check(count_bodies("BM.BM", nullptr, &b, &c) == 2, "separate structures are separate bodies");
    check(count_bodies("B", nullptr, &b, &c) == 0 && !bodies_find(&b, at(c, 0, 0), nullptr),
          "a bonding block with nothing to bond to is loose");

    check(count_bodies("BMB.P", nullptr, &b, &c) == 1
          && pos_equal(bodies_mover(&b, at(c, 0, 0)), bodies_members(&b, 0)[0])
          && pos_equal(bodies_mover(&b, at(c, 1, 0)), bodies_members(&b, 0)[0])
          && pos_equal(bodies_mover(&b, at(c, 2, 0)), bodies_members(&b, 0)[0]),
          "every tile of a body is known by the body's first member");
    check(pos_equal(bodies_mover(&b, at(c, 4, 0)), at(c, 4, 0)), "a loose tile is known by itself");

    const char *unbondable[] = { "BW", "BS", "BC", "B#", "B@" };
    for (size_t i = 0; i < sizeof unbondable / sizeof unbondable[0]; i++) {
        char what[60];
        snprintf(what, sizeof what, "\"%s\": no bond", unbondable[i]);
        check(count_bodies(unbondable[i], nullptr, &b, &c) == 0, what);
    }
    const char *bondable[] = { "BB", "BM", "BP", "BN", "BF", "BG" };
    for (size_t i = 0; i < sizeof bondable / sizeof bondable[0]; i++) {
        char what[60];
        snprintf(what, sizeof what, "\"%s\": one body", bondable[i]);
        check(count_bodies(bondable[i], nullptr, &b, &c) == 1, what);
    }

    // the empty cell between B and M is warp space: bonds use real cells, so no bond
    check(count_bodies("B.M\n.W.", nullptr, &b, &c) == 0, "bonds never reach across warp space");
    check(count_bodies("BM\nW.", nullptr, &b, &c) == 1, "a warp block next to a body does not break its bonds");
    bodies_free(&b);
}


static void test_cut(void)
{
    bodies_t b = { 0 };
    pos_t c;
    dir_t right = DIR_RIGHT, left = DIR_LEFT, down = DIR_DOWN;

    check(count_bodies("FB", &right, &b, &c) == 0, "pushed right, F ignores its bond to the B ahead of it");
    check(count_bodies("FB", &left, &b, &c) == 1, "pushed left, the B is behind F: the bond stays");
    check(count_bodies("FB", &down, &b, &c) == 1, "pushed down, the B is beside F: the bond stays");
    check(count_bodies("BFB", &right, &b, &c) == 1 && bodies_size(&b, 0) == 2, "only the bond ahead is cut");
    check(count_bodies("MB", &right, &b, &c) == 1, "only fusion blocks cut bonds");
    bodies_free(&b);
}


/*
    Cut bodies found lazily, one tick body at a time, against the same cut built for the whole
    world: the cells are looked up in a scrambled order, so tick bodies are split in no
    particular order, and every lookup must already agree with the whole-world build.
*/
static bool lazy_agrees(const world_t *world, const bodies_t *tick, dir_t dir, const bodies_t *whole, int n)
{
    cut_bodies_t cut = { 0 };
    bool ok = true;
    for (int k = 0; k < n * n && ok; k++) {
        int i = (int)(((uint64_t)k * 7919u) % (uint64_t)(n * n));    // 7919 is prime, so every cell comes once
        pos_t pos = { (coord_t)(i % n), (coord_t)(i / n) };
        size_t lazy_body, whole_body;
        bool found;
        ok = cut_bodies_find(&cut, world, tick, dir, pos, &lazy_body, &found);
        if (!ok) break;
        bool stored = bodies_find(whole, pos, &whole_body);
        if (found != stored) ok = false;
        else if (found && bodies_size(&cut.bodies, lazy_body) != bodies_size(whole, whole_body)) ok = false;
    }
    ok = ok && cut.bodies.count == whole->count;
    cut_bodies_free(&cut);
    return ok;
}


static void test_matter_background(void)
{
    world_t world;
    world_init(&world, (setup_t){ .side_bits = 16, .background = T_MATTER });
    pos_t c = { 500, 500 };
    put(&world, c, "B");                 // a bonding block in untouched matter
    bodies_t b = { 0 };
    check(bodies_build(&world, nullptr, &b) && b.count == 1 && bodies_size(&b, 0) == 5,
          "a bonding block in a matter world bonds to the untouched matter around it");
    bodies_free(&b);
    world_free(&world);
}


/*
    The reference: an n x n grid of tiles, as wide as the whole world, with the bodies found by
    a flood fill. Two cells are joined when one of them is a bonding block, the other is
    bondable, and the bond is not cut. The grid wraps around at its edges exactly as the world
    does, because it is the world.
*/
static const int DX[] = { 0, 0, -1, 1 }, DY[] = { -1, 1, 0, 0 };     // in dir_t order

static int wrap(int v, int n)
{
    return (v % n + n) % n;
}


static bool ref_bonded(const tile_t *grid, int n, int a, int b, const dir_t *cut)
{
    if (grid[a] != T_BOND) {
        int t = a;
        a = b;
        b = t;
    }
    if (grid[a] != T_BOND || !tile_is(grid[b], TAG_BONDABLE)) return false;
    if (cut != nullptr && grid[b] == T_FUSION) {
        int ahead = wrap(b / n + DY[*cut], n) * n + wrap(b % n + DX[*cut], n);
        if (ahead == a) return false;
    }
    return true;
}


static void ref_bodies(const tile_t *grid, int n, const dir_t *cut, int *label, int *stack)
{
    for (int i = 0; i < n * n; i++) label[i] = -1;
    int next_label = 0;
    for (int start = 0; start < n * n; start++) {
        if (label[start] != -1) continue;
        label[start] = next_label;
        int top = 0;
        stack[top++] = start;
        while (top > 0) {
            int cell = stack[--top];
            for (int d = 0; d < 4; d++) {
                int other = wrap(cell / n + DY[d], n) * n + wrap(cell % n + DX[d], n);
                if (label[other] == -1 && ref_bonded(grid, n, cell, other, cut)) {
                    label[other] = next_label;
                    stack[top++] = other;
                }
            }
        }
        next_label++;
    }
}


/*
    Compares the stored bodies with the reference labels: every reference body of two or more
    tiles must be exactly one stored body of the same size, and every lone tile must be loose.
    `seen` maps reference labels to body numbers (-1: not seen yet).
*/
static bool agrees(const bodies_t *b, const int *label, int n, long *seen)
{
    int cells = n * n;
    int *size = calloc((size_t)cells, sizeof *size);
    for (int i = 0; i < cells; i++) size[label[i]]++;
    for (int i = 0; i < cells; i++) seen[i] = -1;
    bool ok = true;
    for (int i = 0; i < cells && ok; i++) {
        size_t body;
        bool stored = bodies_find(b, (pos_t){ (coord_t)(i % n), (coord_t)(i / n) }, &body);
        if (stored != (size[label[i]] >= 2)) ok = false;
        if (!stored || !ok) continue;
        if (bodies_size(b, body) != (size_t)size[label[i]]) ok = false;
        if (seen[label[i]] == -1) seen[label[i]] = (long)body;
        else if (seen[label[i]] != (long)body) ok = false;      // one reference body, two numbers
    }
    // the member lists hold exactly the cells that map to each body
    for (size_t body = 0; body < b->ids && ok; body++) {
        if (bodies_size(b, body) == 0) continue;    // a free number
        const pos_t *m = bodies_members(b, body);
        for (size_t k = 0; k < bodies_size(b, body); k++) {
            size_t found;
            if (!bodies_find(b, m[k], &found) || found != body) ok = false;
        }
    }
    free(size);
    return ok;
}


static void test_random_worlds(void)
{
    // a world exactly as wide as the grid, so the grid's wrap-around is the world's
    const uint8_t side_bits = CHUNK_BITS > 4 ? CHUNK_BITS : 4;
    const int n = 1 << side_bits;
    const int rounds = n <= 32 ? 200 : 3;
    static const char palette[] = "BBBBMMPNFGWSC..";

    tile_t *grid = malloc((size_t)(n * n) * sizeof *grid);
    int *label = malloc((size_t)(n * n) * sizeof *label);
    int *stack = malloc((size_t)(n * n) * sizeof *stack);
    long *seen = malloc((size_t)(n * n) * sizeof *seen);
    bool ok = true, lazy_ok = true;
    bodies_t b = { 0 }, tick = { 0 };
    for (int round = 0; round < rounds && ok; round++) {
        world_t world;
        world_init(&world, (setup_t){ .side_bits = side_bits, .background = T_EMPTY });
        for (int i = 0; i < n * n; i++) {
            grid[i] = tile_from_letter(palette[rng_next() % (sizeof palette - 1)]);
            world_set(&world, (pos_t){ (coord_t)(i % n), (coord_t)(i / n) }, grid[i]);
        }
        ok = bodies_build(&world, nullptr, &tick);
        for (int variant = -1; variant < 4 && ok; variant++) {
            dir_t cut_dir = (dir_t)(variant < 0 ? 0 : variant);
            const dir_t *cut = variant < 0 ? nullptr : &cut_dir;
            ref_bodies(grid, n, cut, label, stack);
            ok = bodies_build(&world, cut, &b) && agrees(&b, label, n, seen);
            if (ok && cut != nullptr) lazy_ok = lazy_ok && lazy_agrees(&world, &tick, cut_dir, &b, n);
        }
        world_free(&world);
    }
    bodies_free(&b);
    bodies_free(&tick);
    free(grid);
    free(label);
    free(stack);
    free(seen);
    check(ok, "random worlds (wrapping at the edges): bodies agree with a flood fill, with and without cuts");
    check(ok && lazy_ok, "random worlds: cut bodies split one tick body at a time agree with the whole-world cut");
}


/*
    Kept bodies, updated from the log of written cells, against a full rebuild of the same
    world. The automata starts empty (its player far away), and every change goes through
    world_set(), as moves and actions do.
*/
static automata_t *kept_world(void)
{
    setup_t setup = { .origin = { 1u << 15, 1u << 15 }, .side_bits = 16, .background = T_EMPTY };
    tile_t empty = T_EMPTY;
    return automata_create(setup, CACHE_OFF, 1, 1, &empty);
}


// updates the kept bodies and compares them with a full rebuild
static bool update_matches(automata_t *a)
{
    bodies_t rebuilt = { 0 };
    bool same = find_bodies(a) && bodies_build(&a->world, nullptr, &rebuilt) && bodies_same(&a->bodies, &rebuilt);
    bodies_free(&rebuilt);
    return same;
}


static void test_kept(void)
{
    automata_t *a = kept_world();
    pos_t here = { 100, 100 }, far = { 200, 100 };
    put(&a->world, here, "MBM");
    put(&a->world, far, "NBN");
    check(update_matches(a) && a->bodies.count == 2, "the first update builds every body");
    size_t far_id;
    bodies_find(&a->bodies, far, &far_id);

    world_set(&a->world, at(here, 1, 0), T_EMPTY);
    size_t still;
    check(update_matches(a) && a->bodies.count == 1 && bodies_find(&a->bodies, far, &still) && still == far_id,
          "a body losing its bonding block dissolves, a body far away keeps its number");

    world_set(&a->world, at(here, 1, 0), T_BOND);
    check(update_matches(a) && a->bodies.count == 2, "a bonding block put back makes the body again");

    put(&a->world, at(here, 3, 0), "BN");
    check(update_matches(a) && a->bodies.count == 2 && bodies_size(&a->bodies, (bodies_find(&a->bodies, here, &still), still)) == 5,
          "a bonding block next to a body joins it, with what it bonds to");

    put(&a->world, at(here, 0, 1), "B");
    world_set(&a->world, at(here, 0, 0), T_EMPTY);
    check(update_matches(a), "a body losing a member next to a new bonding block");

    // a long run of splits and joins: the numbers are reused, so they stay few
    for (int i = 0; i < 1000; i++) world_set(&a->world, at(here, 1, 0), i % 2 ? T_BOND : T_MATTER), update_matches(a);
    check(update_matches(a) && a->bodies.ids <= 4, "splitting and joining for a long time reuses body numbers");
    automata_free(a);
}


static void test_kept_random(void)
{
    automata_t *a = kept_world();
    static const char palette[] = "BBBMMNPF...";
    bool ok = update_matches(a);
    for (int round = 0; round < 300 && ok; round++) {
        int writes = 1 + (int)(rng_next() % 20);
        for (int i = 0; i < writes; i++) {
            pos_t pos = { 100 + (coord_t)(rng_next() % 24), 100 + (coord_t)(rng_next() % 24) };
            world_set(&a->world, pos, tile_from_letter(palette[rng_next() % (sizeof palette - 1)]));
        }
        ok = update_matches(a);
    }
    check(ok, "random writes: kept bodies always group the tiles like a full rebuild");
    automata_free(a);
}


/*
    A body whose tiles are hidden (as a replayed region's are) is forgotten, and a full rebuild
    agrees, since it walks the bonding blocks the world tracks. Hidden writes move its tiles
    without the bodies noticing; once its cells are revealed, the next update finds its body
    again, where its tiles are now.
*/
static void test_forget(void)
{
    automata_t *a = kept_world();
    pos_t here = { 100, 100 }, far = { 200, 100 };
    put(&a->world, here, "MBM");
    put(&a->world, far, "NBN");
    check(update_matches(a) && a->bodies.count == 2, "two bodies");
    size_t far_id, still;
    bodies_find(&a->bodies, far, &far_id);

    pos_t cells[4] = { here, at(here, 1, 0), at(here, 2, 0), at(here, 3, 0) };
    for (int i = 0; i < 3; i++) world_hide(&a->world, cells[i]);
    check(bodies_forget(&a->bodies, cells, 3) && a->bodies.count == 1 && !bodies_find(&a->bodies, here, nullptr)
          && bodies_find(&a->bodies, far, &still) && still == far_id, "a hidden body is forgotten, the other one kept");
    check(update_matches(a) && a->bodies.count == 1, "and a full rebuild does not find it either");

    // the hidden body moves one cell right, unseen
    bool ok = world_set_hidden(&a->world, cells[3], T_MATTER) && world_set_hidden(&a->world, cells[2], T_BOND)
              && world_set_hidden(&a->world, cells[1], T_MATTER) && world_set_hidden(&a->world, cells[0], T_EMPTY);
    check(ok && update_matches(a) && a->bodies.count == 1, "hidden writes go unnoticed");
    for (int i = 0; i < 4 && ok; i++) ok = world_reveal(&a->world, cells[i]);
    check(ok && update_matches(a) && a->bodies.count == 2 && bodies_find(&a->bodies, cells[2], &still)
          && bodies_size(&a->bodies, still) == 3 && !bodies_find(&a->bodies, here, nullptr),
          "revealed, it is found again where it is now");
    automata_free(a);
}


int main(void)
{
    test_bonds();
    test_cut();
    test_matter_background();
    test_random_worlds();
    test_kept();
    test_kept_random();
    test_forget();

    if (failures > 0) {
        fprintf(stderr, "bodies: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("bodies: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
