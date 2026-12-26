#include "engines/common/numbers.h"

#include <stdio.h>

static int digits(uint64_t v)
{
    int d = 1;
    for (; v >= 10; v /= 10) d++;
    return d;
}


/*
    The decimals are cut, never rounded, so a short number never shows more than there is
    (999 999 is 999.9k). The smallest unit whose whole part fits is taken, so a number stays
    in a unit as long as it can (a million is 1000k, as in the prototype).
*/
void number_short(uint64_t v, char *out, size_t size)
{
    uint64_t limit = 1;
    for (int i = 0; i < NUMBER_SHORT_DIGITS; i++) limit *= 10;
    if (v < limit) {
        snprintf(out, size, "%llu", (unsigned long long)v);
        return;
    }
    static const char UNITS[] = "kMGTPE";
    uint64_t unit = 1;
    for (int k = 0; k < 6; k++) {
        unit *= 1000;
        uint64_t whole = v / unit;
        int decimals = NUMBER_SHORT_DIGITS - digits(whole);
        if (decimals < 0) continue;
        uint64_t scale = 1;
        for (int i = 0; i < decimals; i++) scale *= 10;
        uint64_t fraction = (v % unit) / (unit / scale);    // exact: 10^decimals divides 1000^(k + 1)
        unsigned long long w = whole, f = fraction;
        switch (decimals) {     // 0 to 3 (the whole part has 1 to 4 digits)
            case 0: snprintf(out, size, "%llu%c", w, UNITS[k]); break;
            case 1: snprintf(out, size, "%llu.%01llu%c", w, f, UNITS[k]); break;
            case 2: snprintf(out, size, "%llu.%02llu%c", w, f, UNITS[k]); break;
            default: snprintf(out, size, "%llu.%03llu%c", w, f, UNITS[k]); break;
        }
        return;
    }
    snprintf(out, size, "%llu", (unsigned long long)v);     // never: 2^64 is 18.44E
}
