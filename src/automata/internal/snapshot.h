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


/**
 * Decodes a snapshot of any known format version into a new automata. A snapshot comes from
 * outside (a file), so nothing in it is trusted: anything that does not follow the format
 * exactly, or describes a world that could not exist, is refused.
 *
 * @param in the snapshot
 * @param len its length in bytes
 * @return the automata, or nullptr if the snapshot is invalid or memory ran out
 */
automata_t *snapshot_decode(const uint8_t *in, size_t len);

#endif // SNAPSHOT_H
