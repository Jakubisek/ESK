#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

/**
    @file
    The engines' clock: monotonic, so setting the system's clock (by hand, or by a time server
    stepping it) never makes time jump. Time is the engines' business; the automata keeps none.
*/


/**
 * The time now, in milliseconds, from an arbitrary start.
 *
 * @return the time
 */
int64_t clock_ms(void);


/**
 * The time now, in nanoseconds, from the same start.
 *
 * @return the time
 */
int64_t clock_ns(void);

#endif // CLOCK_H
