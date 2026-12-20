#ifndef MIX_H
#define MIX_H

#include <stdint.h>

/**
 * Mixes the bits of a number, so that numbers which differ only slightly (neighbouring
 * positions, for example) give unrelated results. Every bit of the result depends on
 * every bit of the input, and different inputs always give different results.
 *
 * @param key the number to mix
 * @return the mixed number
 * @note this is the finalizer of
 * [Splitmix64](https://rosettacode.org/wiki/Pseudo-random_numbers/Splitmix64#C)
 * without its the state increment
 */
static inline uint64_t mix(uint64_t key)
{
    key = (key ^ (key >> 30)) * 0xbf58476d1ce4e5b9;
    key = (key ^ (key >> 27)) * 0x94d049bb133111eb;
    return key ^ (key >> 31);
}

#endif // MIX_H
