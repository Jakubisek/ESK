/*
    Tests for render/names: the names the player reads for tiles, tags and weights.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "render/names.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


int main(void)
{
    bool named = true;
    for (tile_t t = 0; t < T_COUNT; t++) named = named && strcmp(tile_name(t), "?") != 0 && tile_name(t)[0] != '\0';
    check(named, "every tile has a name");
    check(strcmp(tile_name(T_POS), "positive force block") == 0 && strcmp(tile_name(T_FUSION), "fusion block") == 0
          && strcmp(tile_name(T_COUNT), "?") == 0, "tiles have the names of the docs");
    check(strcmp(tag_name(TAG_WARPABLE), "warpable") == 0 && strcmp(tag_name((tag_t)0), "?") == 0
          && strcmp(weight_name(WEIGHT_HEAVY), "heavy") == 0, "tags and weights have names");

    if (failures > 0) {
        fprintf(stderr, "names: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("names: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
