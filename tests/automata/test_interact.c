/*
    Tests for automata/internal/interact: which pairs of force blocks interact, in which
    direction each would step, across warp space and around the world.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "automata/internal/interact.h"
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


static const setup_t SETUP = { .origin = { 1000, 1000 }, .side_bits = 16, .background = T_EMPTY };

/*
    Creates a world from text (rows separated by newlines, all of the same width). A start
    needs a player, so one is added below the text, far enough not to take part. *corner
    receives where the text's top left cell landed.
*/
static automata_t *make(const char *text, pos_t *corner)
{
    size_t w = strcspn(text, "\n");
    size_t rows = 0;
    for (const char *c = text; *c != '\0'; c++) rows += *c == '\n';
    if (text[0] != '\0' && text[strlen(text) - 1] != '\n') rows++;

    size_t h = rows + 3;                       // the text, two empty rows, the player's row
    tile_t *start = calloc(w * h, sizeof *start);
    size_t i = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c != '\n') start[i++] = tile_from_letter(*c);
    }
    start[(h - 1) * w] = T_PLAYER;

    automata_t *a = automata_create(SETUP, CACHE_OFF, w, h, start);
    free(start);
    *corner = (pos_t){ SETUP.origin.x, SETUP.origin.y - (coord_t)(h - 1) };
    return a;
}


static pos_t at(pos_t corner, coord_t x, coord_t y)
{
    return (pos_t){ corner.x + x, corner.y + y };
}


static bool has(const automata_t *a, force_t force, pos_t pa, dir_t step_a, pos_t pb, dir_t step_b)
{
    for (size_t i = 0; i < a->interactions.count; i++) {
        const interaction_t *it = &a->interactions.items[i];
        if (it->force == force && it->a.x == pa.x && it->a.y == pa.y && it->b.x == pb.x && it->b.y == pb.y
            && it->step_a == step_a && it->step_b == step_b) return true;
    }
    return false;
}


// runs the phase on the text and returns how many interactions it found
static size_t count(const char *text, automata_t **out, pos_t *corner)
{
    automata_t *a = make(text, corner);
    if (a == nullptr || !find_interactions(a)) {
        automata_free(a);
        *out = nullptr;
        return SIZE_MAX;
    }
    *out = a;
    return a->interactions.count;
}


static void test_pairs(void)
{
    automata_t *a;
    pos_t c;

    check(count("PP", &a, &c) == 1 && has(a, FORCE_REPULSION, at(c, 0, 0), DIR_LEFT, at(c, 1, 0), DIR_RIGHT),
          "two P touching repel, each stepping away");
    automata_free(a);

    check(count("NN", &a, &c) == 1 && has(a, FORCE_REPULSION, at(c, 0, 0), DIR_LEFT, at(c, 1, 0), DIR_RIGHT),
          "two N touching repel");
    automata_free(a);

    check(count("P.N", &a, &c) == 1 && has(a, FORCE_ATTRACTION, at(c, 0, 0), DIR_RIGHT, at(c, 2, 0), DIR_LEFT),
          "P and N with one gap attract, each stepping into the gap");
    automata_free(a);

    check(count("N.P", &a, &c) == 1 && has(a, FORCE_ATTRACTION, at(c, 0, 0), DIR_RIGHT, at(c, 2, 0), DIR_LEFT),
          "the same with N on the left");
    automata_free(a);

    check(count("P\nP", &a, &c) == 1 && has(a, FORCE_REPULSION, at(c, 0, 0), DIR_UP, at(c, 0, 1), DIR_DOWN),
          "pairs in a column are found too");
    automata_free(a);

    check(count("P\n.\nN", &a, &c) == 1 && has(a, FORCE_ATTRACTION, at(c, 0, 0), DIR_DOWN, at(c, 0, 2), DIR_UP),
          "attraction in a column");
    automata_free(a);

    check(count("PPPP", &a, &c) == 3, "a line of four P has three repelling pairs, each found once");
    automata_free(a);
}


static void test_no_interaction(void)
{
    automata_t *a;
    pos_t c;
    const char *nothing[] = { "PN", "P.P", "N.N", "P..N", "PMP", "P.M.N", "PM.N" };
    for (size_t i = 0; i < sizeof nothing / sizeof nothing[0]; i++) {
        char what[80];
        snprintf(what, sizeof what, "\"%s\" has no interaction", nothing[i]);
        check(count(nothing[i], &a, &c) == 0, what);
        automata_free(a);
    }
}


static void test_warp(void)
{
    automata_t *a;
    pos_t c;

    check(count("P...P\n.WWW.", &a, &c) == 1 && has(a, FORCE_REPULSION, at(c, 0, 0), DIR_LEFT, at(c, 4, 0), DIR_RIGHT),
          "P repel across a corridor as if touching");
    automata_free(a);

    // cells 1 and 2 are warp space, cell 3 is a real gap
    check(count("P...N\n.WW..", &a, &c) == 1 && has(a, FORCE_ATTRACTION, at(c, 0, 0), DIR_RIGHT, at(c, 4, 0), DIR_LEFT),
          "P and N attract across a corridor and one real gap");
    automata_free(a);

    // cells 1 to 3 are warp space: no gap is left, so P and N touch, and touching opposites do nothing
    check(count("P...N\n.WWW.", &a, &c) == 0, "a corridor is not a gap: P and N across it touch, which does nothing");
    automata_free(a);

    check(count("P...P\n.WWW.\nP....", &a, &c) == 2, "a column pair next to the corridor is still found");
    automata_free(a);
}


static void test_corridor_around_the_world(void)
{
    // a world 2^5 cells wide: small enough to put a warp block in every cell of one row
    setup_t small = { .origin = { 16, 16 }, .side_bits = CHUNK_BITS > 5 ? CHUNK_BITS : 5, .background = T_EMPTY };
    tile_t start[1] = { T_PLAYER };
    automata_t *a = automata_create(small, CACHE_OFF, 1, 1, start);
    check(a != nullptr, "a small world is created");
    if (a == nullptr) return;

    coord_t side = a->world.mask + 1;
    for (coord_t x = 0; x < side; x++) world_set(&a->world, (pos_t){ x, 3 }, T_WARP);
    world_set(&a->world, (pos_t){ 5, 4 }, T_POS);
    check(find_interactions(a) && a->interactions.count == 0, "a P alone in a corridor around the world finds no partner");

    world_set(&a->world, (pos_t){ 9, 4 }, T_POS);
    pos_t p = { 5, 4 }, q = { 9, 4 };
    check(find_interactions(a) && a->interactions.count == 2
          && has(a, FORCE_REPULSION, p, DIR_LEFT, q, DIR_RIGHT) && has(a, FORCE_REPULSION, q, DIR_LEFT, p, DIR_RIGHT),
          "two P alone in such a corridor repel across both of their gaps");
    automata_free(a);
}


static void test_list_is_replaced(void)
{
    automata_t *a;
    pos_t c;
    count("PPPP", &a, &c);
    world_set(&a->world, at(c, 3, 0), T_EMPTY);
    check(find_interactions(a) && a->interactions.count == 2, "a second run replaces the first run's list");
    automata_free(a);
}


int main(void)
{
    test_pairs();
    test_no_interaction();
    test_warp();
    test_corridor_around_the_world();
    test_list_is_replaced();

    if (failures > 0) {
        fprintf(stderr, "interact: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("interact: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
