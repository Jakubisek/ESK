/*
    Tests for automata/internal/arrows: summing arrows per direction, netting each axis, and
    choosing the stronger axis, with immovable weights and exact sums beyond 64 bits.
*/
#include <stdio.h>
#include <stdlib.h>

#include "automata/internal/arrows.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


static arrow_weight_t weight(uint64_t heavy, uint64_t light)
{
    return (arrow_weight_t){ .cost = { heavy, light } };
}


static const arrow_weight_t IMMOVABLE = { .immovable = true };


// resolves and checks the result: expected is the wished direction, or -1 for no wish
static void check_wish(const arrows_t *arrows, int expected, const char *what)
{
    dir_t wish = (dir_t)99;
    bool any = arrows_resolve(arrows, &wish);
    if (expected < 0) check(!any && wish == (dir_t)99, what);
    else              check(any && wish == (dir_t)expected, what);
}


int main(void)
{
    arrows_t a = { 0 };
    check_wish(&a, -1, "no arrows, no wish (and the wish is not written)");

    for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
        a = (arrows_t){ 0 };
        arrows_add(&a, d, weight(0, 1));
        check_wish(&a, (int)d, "a single arrow is the wish");
    }

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_LEFT, weight(1, 2));
    arrows_add(&a, DIR_RIGHT, weight(1, 2));
    check_wish(&a, -1, "equal opposite arrows cancel");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_LEFT, weight(1, 2));
    arrows_add(&a, DIR_RIGHT, weight(1, 3));
    check_wish(&a, DIR_RIGHT, "the heavier of two opposite arrows wins");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_UP, weight(1, 0));
    arrows_add(&a, DIR_DOWN, weight(0, 1000));
    check_wish(&a, DIR_UP, "one heavy tile outweighs a thousand light ones");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_LEFT, weight(1, 0));
    arrows_add(&a, DIR_LEFT, weight(1, 0));
    arrows_add(&a, DIR_RIGHT, weight(1, 5));
    check_wish(&a, DIR_LEFT, "arrows in one direction add up");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_RIGHT, weight(0, 3));
    arrows_add(&a, DIR_UP, weight(0, 3));
    check_wish(&a, -1, "two equal axes are a diagonal, no wish");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_RIGHT, weight(0, 3));
    arrows_add(&a, DIR_UP, weight(0, 4));
    check_wish(&a, DIR_UP, "the stronger axis wins");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_RIGHT, weight(1, 0));
    arrows_add(&a, DIR_LEFT, weight(0, 1000));     // horizontal net: one heavy minus a thousand light
    arrows_add(&a, DIR_DOWN, weight(0, 999999));
    check_wish(&a, DIR_RIGHT, "a net of one heavy minus light tiles is stronger than any light net");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_RIGHT, weight(0, 5));
    arrows_add(&a, DIR_LEFT, weight(0, 9));
    arrows_add(&a, DIR_DOWN, weight(0, 1));
    arrows_add(&a, DIR_UP, weight(0, 4));
    check_wish(&a, DIR_LEFT, "axes compare by net strength, whichever side they point to");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_LEFT, IMMOVABLE);
    arrows_add(&a, DIR_RIGHT, weight(UINT64_MAX, UINT64_MAX));
    arrows_add(&a, DIR_UP, weight(UINT64_MAX, 0));
    check_wish(&a, DIR_LEFT, "an immovable arrow beats any finite weight");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_LEFT, IMMOVABLE);
    arrows_add(&a, DIR_RIGHT, IMMOVABLE);
    arrows_add(&a, DIR_RIGHT, weight(5, 0));
    arrows_add(&a, DIR_DOWN, weight(0, 1));
    check_wish(&a, DIR_DOWN, "immovable arrows on both sides cancel, finite weight included");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_LEFT, IMMOVABLE);
    arrows_add(&a, DIR_UP, IMMOVABLE);
    check_wish(&a, -1, "two immovable axes are a diagonal, no wish");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_RIGHT, weight(0, UINT64_MAX));
    arrows_add(&a, DIR_RIGHT, weight(0, 2));       // 2^64 + 1, which 64 bits would wrap to 1
    arrows_add(&a, DIR_LEFT, weight(0, 3));
    check_wish(&a, DIR_RIGHT, "sums beyond 64 bits stay exact");

    a = (arrows_t){ 0 };
    arrows_add(&a, DIR_RIGHT, weight(UINT64_MAX, 0));
    arrows_add(&a, DIR_RIGHT, weight(UINT64_MAX, 0));
    arrows_add(&a, DIR_DOWN, weight(UINT64_MAX, UINT64_MAX));
    check_wish(&a, DIR_RIGHT, "a heavy sum beyond 64 bits outweighs a smaller one");

    if (failures > 0) {
        fprintf(stderr, "arrows: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("arrows: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
