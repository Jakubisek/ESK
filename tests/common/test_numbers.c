/*
    Tests for engines/common/numbers: short numbers.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engines/common/numbers.h"

static size_t failures = 0;
static size_t checks = 0;


static void check_short(uint64_t v, const char *expected)
{
    char out[16];
    number_short(v, out, sizeof out);
    checks++;
    if (strcmp(out, expected) == 0) return;
    failures++;
    fprintf(stderr, "FAILED: %llu is \"%s\", not \"%s\"\n", (unsigned long long)v, out, expected);
}


int main(void)
{
    check_short(0, "0");
    check_short(9999, "9999");
    check_short(10000, "10.00k");
    check_short(12345, "12.34k");
    check_short(117432, "117.4k");
    check_short(999999, "999.9k");
    check_short(1000000, "1000k");
    check_short(2008765, "2008k");
    check_short(10000000, "10.00M");
    check_short(9999999999, "9999M");
    check_short(12345678901, "12.34G");
    check_short(UINT64_MAX, "18.44E");

    if (failures > 0) {
        fprintf(stderr, "numbers: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("numbers: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
