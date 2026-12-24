/*
    Tests for automata/tiles: the table in tiles.c must match the table agreed in the
    rules, written out here a second time in a different form, so that changing a tag
    takes a deliberate edit in both places. Letters must be unique and read back.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"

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
    The standard ruleset. Tags are written as letters:
    f fusible, b bondable, m movable, w warpable, c corrodible, a active
*/
typedef struct {
    tile_t tile;
    char letter;
    weight_t weight;
    const char *tags;
} expected_t;

static const expected_t EXPECTED[] = {
    { T_EMPTY,  '.', WEIGHT_NONE,  "" },
    { T_POS,    'P', WEIGHT_HEAVY, "fbmwca" },
    { T_NEG,    'N', WEIGHT_LIGHT, "fbmwca" },
    { T_MATTER, 'M', WEIGHT_LIGHT, "fbmwc" },
    { T_BOND,   'B', WEIGHT_LIGHT, "fbmwc" },
    { T_GEN,    'G', WEIGHT_LIGHT, "fbmw" },
    { T_CORR,   'C', WEIGHT_LIGHT, "fmwa" },
    { T_WARP,   'W', WEIGHT_LIGHT, "fm" },
    { T_FUSION, 'F', WEIGHT_HEAVY, "bm" },
    { T_SCORE,  'S', WEIGHT_HEAVY, "f" },
    { T_BORDER, '#', WEIGHT_NONE, "" },
    { T_PLAYER, '@', WEIGHT_NONE,  "mwa" },
};

static const struct { char letter; tag_t tag; } TAG_LETTERS[] = {
    { 'f', TAG_FUSIBLE }, { 'b', TAG_BONDABLE }, { 'm', TAG_MOVABLE },
    { 'w', TAG_WARPABLE }, { 'c', TAG_CORRODIBLE }, { 'a', TAG_ACTIVE },
};


static void test_table(void)
{
    char what[100];
    check(sizeof EXPECTED / sizeof EXPECTED[0] == T_COUNT, "every tile is in the expected table");

    for (size_t i = 0; i < sizeof EXPECTED / sizeof EXPECTED[0]; i++) {
        const expected_t *e = &EXPECTED[i];
        snprintf(what, sizeof what, "%c: letter", e->letter);
        check(tile_letter(e->tile) == e->letter, what);
        snprintf(what, sizeof what, "%c: weight", e->letter);
        check(tile_weight(e->tile) == e->weight, what);
        for (size_t k = 0; k < sizeof TAG_LETTERS / sizeof TAG_LETTERS[0]; k++) {
            bool expected = strchr(e->tags, TAG_LETTERS[k].letter) != nullptr;
            snprintf(what, sizeof what, "%c: tag '%c'", e->letter, TAG_LETTERS[k].letter);
            check(tile_is(e->tile, TAG_LETTERS[k].tag) == expected, what);
        }
    }
}


static void test_letters(void)
{
    bool round_trip = true;
    for (tile_t t = 0; t < T_COUNT; t++) {
        if (tile_letter(t) == '\0' || tile_from_letter(tile_letter(t)) != t) round_trip = false;
    }
    check(round_trip, "every tile has a letter that reads back as that tile");
    check(tile_from_letter('x') == T_COUNT && tile_from_letter('\0') == T_COUNT,
          "an unknown letter is no tile");
}


/*
    The recipes, written out a second time as text: "near far product", in the order the
    rules list them. Every listed pair must give its product both ways round, and every pair
    not listed must give nothing.
*/
static void test_recipes(void)
{
    static const char *listed[] = { "MMN", "MNP", "MPN", "PNG", "GGW", "WNB", "WPF", "BBS", "SSC", "GCW" };
    constexpr size_t COUNT = sizeof listed / sizeof listed[0];

    bool ok = true;
    for (size_t i = 0; i < COUNT; i++) {
        tile_t a = tile_from_letter(listed[i][0]), b = tile_from_letter(listed[i][1]);
        tile_t expected = tile_from_letter(listed[i][2]), ab = T_COUNT, ba = T_COUNT;
        ok = ok && tile_recipe(a, b, &ab) && tile_recipe(b, a, &ba) && ab == expected && ba == expected;
    }
    check(ok, "every listed recipe gives its product, both ways round");

    size_t found = 0;
    bool untouched = true;
    for (tile_t a = 0; a < T_COUNT; a++) {
        for (tile_t b = a; b < T_COUNT; b++) {
            tile_t product = T_COUNT;
            if (tile_recipe(a, b, &product)) found++;
            else untouched = untouched && product == T_COUNT;
        }
    }
    check(found == COUNT, "no pair but the listed ones has a recipe");
    check(untouched, "without a recipe the product is not written");
}


// listing: every recipe once, each the same as tile_recipe() says; names for the player
static void test_listing(void)
{
    bool ok = tile_recipe_count() == 10;
    for (size_t i = 0; i < tile_recipe_count() && ok; i++) {
        tile_t a, b, p, q = T_COUNT;
        tile_recipe_at(i, &a, &b, &p);
        ok = tile_recipe(a, b, &q) && q == p;
        for (size_t j = 0; j < i && ok; j++) {
            tile_t c, d, r;
            tile_recipe_at(j, &c, &d, &r);
            ok = !((a == c && b == d) || (a == d && b == c));
        }
    }
    check(ok, "the listing has every recipe once, as tile_recipe() gives it");
    bool named = true;
    for (tile_t t = 0; t < T_COUNT; t++) named = named && tile_name(t) != nullptr && tile_name(t)[0] != '\0';
    check(named && strcmp(tile_name(T_POS), "positive force") == 0, "every tile has a name");
    check(strcmp(tag_name(TAG_WARPABLE), "warpable") == 0 && strcmp(tag_name((tag_t)0), "?") == 0
          && strcmp(weight_name(WEIGHT_HEAVY), "heavy") == 0, "tags and weights have names");
}


int main(void)
{
    test_table();
    test_letters();
    test_recipes();
    test_listing();

    if (failures > 0) {
        fprintf(stderr, "tiles: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("tiles: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
