/*
    Tests for automata/internal/regions: footprints given as text, grouped into regions, and
    the regions they must give.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/internal/cache/regions.h"
#include "automata/internal/world.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


static world_t world;
static regions_t regions;


/*
    Groups the cells marked '#' in text (placed at `corner`) and checks the number of regions;
    then every pair of cells listed in `same` (as letters, see below) must share a region and
    every pair in `apart` must not. Cells can be named by letters a-z instead of '#'.
*/
static pos_t named[26];

static void group(const char *what, pos_t corner, const char *text, size_t expected)
{
    pos_t cells[256];
    size_t n = 0;
    coord_t x = 0, y = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') {
            x = 0;
            y++;
            continue;
        }
        pos_t pos = world_wrap(&world, (pos_t){ corner.x + x, corner.y + y });
        if (*c == '#' || (*c >= 'a' && *c <= 'z')) cells[n++] = pos;
        if (*c >= 'a' && *c <= 'z') named[*c - 'a'] = pos;
        x++;
    }
    check(regions_group(&regions, &world, cells, n) && regions.count == expected, what);
}


static bool same(char a, char b)
{
    size_t ra, rb;
    return regions_find(&regions, named[a - 'a'], &ra) && regions_find(&regions, named[b - 'a'], &rb) && ra == rb;
}


int main(void)
{
    world_init(&world, (setup_t){ .side_bits = 8, .background = T_EMPTY });
    pos_t c = { 100, 100 };

    group("one empty cell between: one region", c, "a.b", 1);
    group("two empty cells between: two regions", c, "a..b", 2);
    check(!same('a', 'b'), "and the two cells are in different regions");
    group("diagonally one empty cell apart: one region", c, "a..\n...\n..b", 1);
    group("diagonally two empty cells apart: two regions", c, "a...\n....\n....\n...b", 2);
    group("a chain joins cells far apart", c, "a.#.#.#.b", 1);
    check(same('a', 'b'), "the ends of the chain share a region");

    // a concave L, with a cell in its corner two empty cells from both arms
    group("a cell in a concave corner, far enough, is its own region", c,
          "#.....\n#.....\n#.....\n#..a..\n#.....\n#.....\n######", 2);
    group("a cell in a concave corner, too close, joins it", c,
          "#.....\n#.....\n#.....\n#.a...\n#.....\n#.....\n######", 1);

    // a ring with a cell in its hole
    group("a ring with a cell in the middle of its hole: two regions", c,
          "#######\n#.....#\n#.....#\n#..a..#\n#.....#\n#.....#\n#######", 2);
    check(regions.sizes[0] + regions.sizes[1] == 25, "every footprint cell is counted in a region");

    // distances wrap around the torus (a side of 256 cells)
    group("across the seam, one empty cell between: one region", (pos_t){ 255, 50 }, "a.b", 1);
    group("across the seam, two empty cells between: two regions", (pos_t){ 254, 50 }, "a..b", 2);

    group("no footprint, no regions", c, "....", 0);

    regions_free(&regions);
    world_free(&world);
    if (failures > 0) {
        fprintf(stderr, "regions: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("regions: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
