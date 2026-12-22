#ifndef SNAPSHOT_H
#define SNAPSHOT_H

#include "automata/automata.h"

/**
    @file
    The world snapshot: encoding a world into the bytes of src/automata/FORMAT.md, and decoding
    it back.
*/


/**
 * Encodes the world in the newest format version.
 *
 * @param a the automata
 * @param[out] out the snapshot, allocated here (the caller frees it with free())
 * @param[out] len its length in bytes
 * @return true on success, false if memory ran out (nothing is then allocated)
 */
bool snapshot_encode(const automata_t *a, uint8_t **out, size_t *len);

#endif // SNAPSHOT_H
