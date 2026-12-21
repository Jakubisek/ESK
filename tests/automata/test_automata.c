/*
    Tests for the first part of automata.h (creating a world and reading it) and for the
    coordinate helpers of automata/world. Worlds are written as text, one letter per tile
    as in the text notation, rows separated by newlines.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "automata/internal/util.h"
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


/*
    Turns text into a rectangle of tiles. Every row must have the same length; an unknown
    letter becomes T_COUNT, which automata_create() must refuse. The caller frees the result.
*/
static tile_t *parse(const char *text, size_t *w, size_t *h)
{
    size_t len = strlen(text);
    *w = strcspn(text, "\n");
    *h = 0;
    tile_t *tiles = malloc(len + 1);
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '\n') continue;
        tiles[n++] = tile_from_letter(text[i]);
    }
    *h = *w > 0 ? n / *w : 0;
    return tiles;
}


static automata_t *create(setup_t setup, const char *text)
{
    size_t w, h;
    tile_t *start = parse(text, &w, &h);
    automata_t *a = automata_create(setup, w, h, start);
    free(start);
    return a;
}


static pos_t at(pos_t origin, int32_t dx, int32_t dy)
{
    return (pos_t){ origin.x + (coord_t)dx, origin.y + (coord_t)dy };
}


static const setup_t EMPTY_16 = { .origin = { 1u << 15, 1u << 15 }, .border = 4, .side_bits = 16, .background = T_EMPTY };


static void test_placement(void)
{
    automata_t *a = create(EMPTY_16,
        "P.N\n"
        ".@.\n"
        "MSG\n");
    check(a != nullptr, "a world with one player is created");
    if (a == nullptr) return;

    pos_t o = EMPTY_16.origin;
    check(automata_player(a).x == o.x && automata_player(a).y == o.y, "the player lands on the origin");
    check(automata_get(a, at(o, -1, -1)) == T_POS && automata_get(a, at(o, 1, -1)) == T_NEG
          && automata_get(a, at(o, -1, 1)) == T_MATTER && automata_get(a, at(o, 0, 1)) == T_SCORE
          && automata_get(a, at(o, 1, 1)) == T_GEN, "the start is placed around the player");
    check(automata_get(a, at(o, 0, -1)) == T_EMPTY && automata_get(a, at(o, 5, 5)) == T_EMPTY,
          "empty start cells and the rest of the world are empty");
    check(automata_count(a, T_PLAYER) == 1 && automata_count(a, T_POS) == 1 && automata_count(a, T_SCORE) == 1,
          "the counts include the start");
    check(automata_hash(a) != 0, "a world holding tiles has a hash");
    check(!automata_grab(a, nullptr), "a new world has no grab");
    setup_t s = automata_setup(a);
    check(s.side_bits == 16 && s.border == 4 && s.origin.x == o.x && s.background == T_EMPTY,
          "the setup reads back");

    // the same start gives the same world, so the same hash
    automata_t *b = create(EMPTY_16, "P.N\n.@.\nMSG\n");
    check(b != nullptr && automata_hash(a) == automata_hash(b), "the same start gives the same hash");
    automata_free(b);
    automata_free(a);
}


static void test_read_rect(void)
{
    setup_t setup = { .origin = { 1, 1 }, .border = 0, .side_bits = 16, .background = T_EMPTY };
    automata_t *a = create(setup, "@P\nNM\n");      // the start straddles nothing yet
    check(a != nullptr, "a world without a border is created");
    if (a == nullptr) return;

    // a rectangle across the seam: from (-3,-3) to (4,4), read both ways
    pos_t corner = { (coord_t)-3, (coord_t)-3 };
    tile_t rect[8 * 8];
    automata_read_rect(a, corner, 8, 8, rect);
    bool same = true;
    for (coord_t y = 0; y < 8; y++) {
        for (coord_t x = 0; x < 8; x++) {
            same = same && rect[y * 8 + x] == automata_get(a, (pos_t){ corner.x + x, corner.y + y });
        }
    }
    check(same, "a rectangle across the seam reads like single cells");
    check(rect[4 * 8 + 4] == T_PLAYER && rect[4 * 8 + 5] == T_POS && rect[5 * 8 + 4] == T_NEG,
          "the rectangle holds the start");
    automata_free(a);
}


static void test_start_across_the_seam(void)
{
    setup_t setup = { .origin = { 0, 0 }, .border = 0, .side_bits = 16, .background = T_EMPTY };
    automata_t *a = create(setup,
        "PN\n"
        "B@\n");
    check(a != nullptr, "a start may wrap around the seam");
    if (a == nullptr) return;
    coord_t last = (1u << 16) - 1;
    check(automata_get(a, (pos_t){ last, last }) == T_POS && automata_get(a, (pos_t){ 0, last }) == T_NEG
          && automata_get(a, (pos_t){ last, 0 }) == T_BOND, "its tiles land beyond the seam");
    automata_free(a);
}


static void test_matter_world(void)
{
    setup_t setup = { .origin = { 1000, 1000 }, .border = 0, .side_bits = 16, .background = T_MATTER };
    automata_t *a = create(setup,
        "MMM\n"
        ".@.\n"
        "MMM\n");
    check(a != nullptr, "a matter world is created");
    if (a == nullptr) return;
    pos_t o = setup.origin;
    check(automata_get(a, at(o, -1, 0)) == T_EMPTY && automata_get(a, at(o, 1, 0)) == T_EMPTY,
          "empty start cells carve the matter");
    check(automata_get(a, at(o, 0, -1)) == T_MATTER && automata_get(a, at(o, 50, 50)) == T_MATTER,
          "matter start cells and the rest of the world are matter");
    check(automata_count(a, T_EMPTY) == 2 && automata_count(a, T_PLAYER) == 1,
          "the counts include the carved cells");
    check(automata_count(a, T_MATTER) == (1ull << 32) - 3, "the rest of the world counts as matter");
    automata_free(a);
}


static void test_start_without_player(void)
{
    // EMPTY_16 has a band 4 wide, so the first cell past it is (4, 4)
    pos_t o = EMPTY_16.origin;
    automata_t *a = create(EMPTY_16, "P.N\n");
    check(a != nullptr, "a start without a player is created");
    if (a == nullptr) return;
    check(pos_equal(automata_player(a), (pos_t){ 4, 4 }) && automata_get(a, (pos_t){ 4, 4 }) == T_PLAYER,
          "the player is put in the first cell past the band");
    check(automata_get(a, o) == T_POS && automata_get(a, at(o, 2, 0)) == T_NEG,
          "the start's top left corner lands on the origin");
    check(automata_count(a, T_PLAYER) == 1, "the world holds exactly one player");
    automata_free(a);

    setup_t no_border = EMPTY_16;
    no_border.border = 0;
    a = create(no_border, "M\n");
    check(a != nullptr && pos_equal(automata_player(a), (pos_t){ 0, 0 }),
          "with no border the player is put at 0,0 of the world");
    automata_free(a);

    // the start's corner on (4, 4) puts its matter exactly where the player would go
    setup_t corner = EMPTY_16;
    corner.origin = (pos_t){ 4, 4 };
    a = create(corner, "M\n");
    check(a == nullptr, "a start covering the player's cell is refused");
    automata_free(a);

    a = create(corner, ".M\n");
    check(a != nullptr && pos_equal(automata_player(a), (pos_t){ 4, 4 }),
          "a transparent start cell over the player's cell is fine");
    automata_free(a);
}


static void test_refused_starts(void)
{
    automata_t *a;
    a = create(EMPTY_16, "@.@\n");
    check(a == nullptr, "a start with two players is refused");
    automata_free(a);

    a = create(EMPTY_16, "@x\n");
    check(a == nullptr, "a start with an unknown tile is refused");
    automata_free(a);

    // the band is the first and last 4 rows and columns, so x = 3 is its last column:
    // with the player at x = 13, the start's left end lands exactly there
    setup_t near_band = EMPTY_16;
    near_band.origin = (pos_t){ 13, 1000 };
    a = create(near_band, "P.........@\n");
    check(a == nullptr, "a start tile in the border band is refused");
    automata_free(a);

    a = create(near_band, "..........@\n");
    check(a != nullptr, "transparent start cells over the band are fine");
    automata_free(a);

    setup_t tiny = { .origin = { 8, 8 }, .border = 0, .side_bits = 4, .background = T_EMPTY };
    if (tiny.side_bits >= CHUNK_BITS) {
        a = create(tiny, "@................\n");      // 17 wide in a world of 16
        check(a == nullptr, "a start wider than the world is refused");
        automata_free(a);
    }

    setup_t bad = EMPTY_16;
    bad.background = T_POS;
    a = create(bad, "@\n");
    check(a == nullptr, "an unsupported setup is refused");
    automata_free(a);
}


static void test_coordinates(void)
{
    world_t world;
    world_init(&world, (setup_t){ .side_bits = 16, .background = T_EMPTY });
    coord_t last = (1u << 16) - 1;

    pos_t p = world_step(&world, (pos_t){ 0, 0 }, DIR_LEFT);
    check(p.x == last && p.y == 0, "stepping left of 0 wraps to the far edge");
    p = world_step(&world, (pos_t){ last, last }, DIR_DOWN);
    check(p.x == last && p.y == 0, "stepping down from the last row wraps to row 0");
    p = world_step(&world, world_step(&world, (pos_t){ 7, 7 }, DIR_UP), DIR_DOWN);
    check(p.x == 7 && p.y == 7, "up then down comes back");

    pos_t origin = { 1u << 15, 1u << 15 };
    offset_t d = world_offset(&world, origin, (pos_t){ origin.x + 5, origin.y - 3 });
    check(d.x == 5 && d.y == -3, "offsets are signed");
    d = world_offset(&world, (pos_t){ 2, 2 }, (pos_t){ last, 0 });
    check(d.x == -3 && d.y == -2, "the shorter way round crosses the seam");
    d = world_offset(&world, (pos_t){ 0, 0 }, (pos_t){ 1u << 15, (1u << 15) - 1 });
    check(d.x == -(1 << 15) && d.y == (1 << 15) - 1, "exactly half the side is negative, just below half positive");
    world_free(&world);

    world_init(&world, (setup_t){ .side_bits = 32, .background = T_EMPTY });
    d = world_offset(&world, (pos_t){ 0, 0 }, (pos_t){ UINT32_MAX, 1u << 31 });
    check(d.x == -1 && d.y == INT32_MIN, "offsets in a 2^32 world fit an int32_t");
    world_free(&world);
}


int main(void)
{
    test_placement();
    test_read_rect();
    test_start_across_the_seam();
    test_matter_world();
    test_start_without_player();
    test_refused_starts();
    test_coordinates();

    if (failures > 0) {
        fprintf(stderr, "automata: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("automata: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
