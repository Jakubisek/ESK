/*
    Tests for automata/internal/lines: warp space and the search for the next cell along a
    line, including corridors that cross the seam and corridors that run all the way around
    the world.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/lines.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


// the smallest world the build allows, but at least 16 cells wide
constexpr uint8_t SIDE_BITS = CHUNK_BITS > 4 ? CHUNK_BITS : 4;


static void new_world(world_t *world)
{
    world_init(world, (setup_t){ .side_bits = SIDE_BITS, .background = T_EMPTY });
}


// writes text into the world with its top left corner at (x, y); '.' leaves a cell empty
static void put(world_t *world, coord_t x, coord_t y, const char *text)
{
    coord_t cx = x;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') {
            cx = x;
            y++;
            continue;
        }
        if (*c != '.') world_set(world, (pos_t){ cx, y }, tile_from_letter(*c));
        cx++;
    }
}


static bool finds(const world_t *world, pos_t from, dir_t dir, bool warpable, pos_t expected)
{
    pos_t next;
    return line_ahead(world, from, dir, warpable, &next) && next.x == expected.x && next.y == expected.y;
}


static void test_neighbours(void)
{
    world_t world;
    new_world(&world);
    put(&world, 0, 0, "P.N");
    check(finds(&world, (pos_t){ 0, 0 }, DIR_RIGHT, true, (pos_t){ 1, 0 }), "without warp the next cell is the neighbour");
    check(finds(&world, (pos_t){ 2, 0 }, DIR_LEFT, true, (pos_t){ 1, 0 }), "the same to the left");
    world_free(&world);
}


static void test_corridor(void)
{
    world_t world;
    new_world(&world);
    put(&world, 0, 0,
        "P...N\n"
        ".WWW.\n");
    check(line_pos_in_wspace(&world, (pos_t){ 1, 0 }) && line_pos_in_wspace(&world, (pos_t){ 3, 0 }),
          "empty cells next to warp blocks are warp space");
    check(!line_pos_in_wspace(&world, (pos_t){ 0, 0 }) && !line_pos_in_wspace(&world, (pos_t){ 1, 1 }),
          "tiles are never warp space, warp blocks included");
    check(finds(&world, (pos_t){ 0, 0 }, DIR_RIGHT, true, (pos_t){ 4, 0 }), "a warpable tile jumps the corridor");
    check(finds(&world, (pos_t){ 4, 0 }, DIR_LEFT, true, (pos_t){ 0, 0 }), "the same in the other direction");
    check(finds(&world, (pos_t){ 0, 0 }, DIR_RIGHT, false, (pos_t){ 1, 0 }), "a tile that is not warpable sees the real neighbour");

    put(&world, 2, 0, "M");
    check(finds(&world, (pos_t){ 0, 0 }, DIR_RIGHT, true, (pos_t){ 2, 0 }), "a tile standing in the corridor ends it");
    check(line_touches_warp(&world, (pos_t){ 2, 0 }) && !line_pos_in_wspace(&world, (pos_t){ 2, 0 }),
          "a tile next to a warp block touches warp, but is not warp space");
    check(!line_touches_warp(&world, (pos_t){ 0, 0 }), "a tile with no warp block beside it does not touch warp");
    check(line_touches_warp(&world, (pos_t){ 2, 1 }), "a warp block next to another warp block touches warp");
    world_free(&world);

    new_world(&world);
    put(&world, 0, 0,
        "...\n"
        ".W.\n");
    check(!line_pos_in_wspace(&world, (pos_t){ 0, 0 }) && !line_pos_in_wspace(&world, (pos_t){ 2, 0 }),
          "a warp block touching only diagonally makes no warp space");
    check(!line_touches_warp(&world, (pos_t){ 0, 0 }), "touching diagonally is not touching");
    check(line_pos_in_wspace(&world, (pos_t){ 1, 0 }), "the cell directly next to it is warp space");
    world_free(&world);
}


static void test_corridor_across_the_seam(void)
{
    world_t world;
    new_world(&world);
    coord_t last = world.mask;
    put(&world, last - 1, 0, "P");
    put(&world, 2, 0, "N");
    put(&world, last, 1, "W");
    put(&world, 0, 1, "WW");
    check(finds(&world, (pos_t){ last - 1, 0 }, DIR_RIGHT, true, (pos_t){ 2, 0 }), "a corridor across the seam is jumped");
    check(finds(&world, (pos_t){ 2, 0 }, DIR_LEFT, true, (pos_t){ last - 1, 0 }), "and back");
    world_free(&world);
}


static void test_corridor_around_the_world(void)
{
    world_t world;
    new_world(&world);
    for (coord_t x = 0; x <= world.mask; x++) world_set(&world, (pos_t){ x, 10 }, T_WARP);

    // row 11 runs along the warp blocks: every empty cell in it is warp space
    pos_t next;
    check(!line_ahead(&world, (pos_t){ 5, 11 }, DIR_RIGHT, true, &next),
          "a search starting in a corridor around the world ends and finds nothing");

    put(&world, 3, 11, "P");
    check(!line_ahead(&world, (pos_t){ 3, 11 }, DIR_RIGHT, true, &next), "a tile alone in such a corridor finds nothing to the right");
    check(!line_ahead(&world, (pos_t){ 3, 11 }, DIR_LEFT, true, &next), "nor to the left");
    check(finds(&world, (pos_t){ 3, 11 }, DIR_RIGHT, false, (pos_t){ 4, 11 }), "a tile that is not warpable still sees its neighbour");
    check(finds(&world, (pos_t){ 3, 11 }, DIR_UP, true, (pos_t){ 3, 10 }), "across the corridor the warp block is found");
    check(finds(&world, (pos_t){ 3, 11 }, DIR_DOWN, true, (pos_t){ 3, 12 }), "and the other way the plain neighbour");
    check(finds(&world, (pos_t){ 5, 11 }, DIR_RIGHT, true, (pos_t){ 3, 11 }),
          "from elsewhere in the corridor, the tile in it is found after wrapping around");

    put(&world, 8, 11, "N");
    check(finds(&world, (pos_t){ 3, 11 }, DIR_RIGHT, true, (pos_t){ 8, 11 }), "with two tiles in the corridor, each finds the other");
    check(finds(&world, (pos_t){ 3, 11 }, DIR_LEFT, true, (pos_t){ 8, 11 }), "in both directions");
    world_free(&world);
}


int main(void)
{
    test_neighbours();
    test_corridor();
    test_corridor_across_the_seam();
    test_corridor_around_the_world();

    if (failures > 0) {
        fprintf(stderr, "lines: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("lines: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
