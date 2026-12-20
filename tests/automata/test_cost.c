/*
    Tests for automata/internal/cost: the weights of tiles, the order of costs (heavy tiles
    first), and addition that stays at the largest value instead of wrapping around.
*/
#include <stdio.h>
#include <stdlib.h>

#include "automata/internal/cost.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


static cost_t cost(uint64_t heavy, uint64_t light)
{
    return (cost_t){ heavy, light };
}


int main(void)
{
    check(cost_compare(cost_of(T_POS), cost(1, 0)) == 0 && cost_compare(cost_of(T_FUSION), cost(1, 0)) == 0
          && cost_compare(cost_of(T_SCORE), cost(1, 0)) == 0, "heavy tiles count one heavy");
    check(cost_compare(cost_of(T_NEG), cost(0, 1)) == 0 && cost_compare(cost_of(T_MATTER), cost(0, 1)) == 0
          && cost_compare(cost_of(T_BOND), cost(0, 1)) == 0, "light tiles count one light");
    check(cost_compare(cost_of(T_PLAYER), cost(0, 0)) == 0 && cost_compare(cost_of(T_EMPTY), cost(0, 0)) == 0
          && cost_compare(cost_of(T_BORDER), cost(0, 0)) == 0, "tiles of no weight count nothing");

    check(cost_compare(cost(1, 0), cost(0, UINT64_MAX)) > 0, "one heavy tile outweighs any number of light tiles");
    check(cost_compare(cost(2, 3), cost(1, 5000)) > 0, "heavy tiles are compared first");
    check(cost_compare(cost(1, 4), cost(1, 3)) > 0 && cost_compare(cost(1, 3), cost(1, 4)) < 0,
          "light tiles decide when the heavy counts are equal");
    check(cost_compare(cost(7, 9), cost(7, 9)) == 0, "equal costs compare equal");

    cost_t sum = cost_add(cost(2, 3), cost(5, 7));
    check(sum.heavy == 7 && sum.light == 10, "costs add count by count");
    sum = cost_add(cost(UINT64_MAX - 1, 4), cost(5, UINT64_MAX));
    check(sum.heavy == UINT64_MAX && sum.light == UINT64_MAX, "each count stays at its largest value instead of wrapping");

    if (failures > 0) {
        fprintf(stderr, "cost: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("cost: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
