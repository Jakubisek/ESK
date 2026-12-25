#ifndef NUMBERS_H
#define NUMBERS_H

#include <stddef.h>
#include <stdint.h>

/**
    @file
    Numbers for the screen, short: where a number has little room and is read at a glance (the
    score on the game line, prices), it is shortened to a few digits and a unit, so it stays
    readable however large it grows. Everywhere else numbers are written out in full.
*/

/// the most digits a short number shows
constexpr int NUMBER_SHORT_DIGITS = 4;


/**
 * A number in at most NUMBER_SHORT_DIGITS digits: as it is when it fits, otherwise in the
 * smallest unit of k, M, G, T, P, E (thousands) whose whole part fits, filled up to the
 * digits with decimals, truncated: 9999, 12.34k, 117.4k, 2008k, 10.00M.
 *
 * @param v the number
 * @param out receives it
 * @param size room in `out` (16 is always enough)
 */
void number_short(uint64_t v, char *out, size_t size);

#endif // NUMBERS_H
