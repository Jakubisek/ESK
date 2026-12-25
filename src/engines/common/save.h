#ifndef SAVE_H
#define SAVE_H

#include "engines/common/game.h"

/**
    @file
    World files: one file holds one game, its current world and its whole proof.

        "ESKWORLD"          8 bytes, the magic
        version             4 bytes, little endian (SAVE_VERSION)
        sections            each a type byte, its length (a varint) and its contents:
          1 header          varints: game rules, automata rules, the state of play (the
                            score, then the level of each upgrade, UPGRADE_COUNT of them),
                            ticks, actions, purchases, time played (milliseconds); then
                            bytes: mode, speed, whether the goal was reached (0 or 1)
          2 world           the current world (a snapshot, see src/automata/FORMAT.md)
          3 proof           the start's length (a varint), the start (a snapshot), the number
                            of log tokens (a varint), the tokens (varints, see log.h)
        0 end               a type byte alone
        checksum            8 bytes, little endian: FNV-1a (64 bit) of everything before

    A varint is LEB128: 7 bits per byte, low bits first, the high bit set on every byte but the
    last, in as few bytes as the value needs. The sections come in this order, each exactly
    once; a later version may add sections (checkpoints for seeking, say), and then raises
    the version. The game reads exactly SAVE_VERSION and refuses anything else, as it refuses a
    file made under other rules (its proof would replay differently); converting old files is
    left to tools outside the game.

    The header's state of play and counts, and the world, could all be had by replaying the
    proof; they are saved so that loading is instant. The time played is the player's, not the
    world's: it is not part of the proof. Loading checks that the counts match the
    log, and that both snapshots decode.

    A file is written to a temporary file beside it first (a dot, its name and ".tmp"), which
    then replaces it, so a failed save never damages the last good one.

    Proof files: a game's proof alone, exported for checking, in the same frame:

        "ESKPROOF"          8 bytes, the magic
        version             4 bytes, little endian (PROOF_VERSION)
        sections
          1 header          varints: game rules, automata rules; then a byte: the mode
          3 proof           as in a world file
        0 end
        checksum

    Nothing in a proof file says where the game got to: loading one replays it (and refuses
    it if a step fails), so whatever it claims is what it does.
*/

/// the version of the world file format
constexpr uint32_t SAVE_VERSION = 3;     // 2: the time played; 3: purchases, the upgrades, the goal

/// the version of the proof file format
constexpr uint32_t PROOF_VERSION = 1;


/**
 * Writes a file safely: to a temporary file beside it first, which then replaces it.
 *
 * @param path the file
 * @param bytes what to write
 * @param len how much
 * @return true on success
 */
bool file_write(const char *path, const void *bytes, size_t len);


/**
 * Reads a whole file. The bytes are followed by a 0 (not counted in `len`), so text can be
 * read as a string.
 *
 * @param path the file
 * @param out receives the bytes, which the caller frees
 * @param len receives their number
 * @return true on success, false if the file could not be opened or read, or memory ran out
 */
bool file_read(const char *path, uint8_t **out, size_t *len);


/**
 * Saves a game to a file.
 *
 * @param game the game
 * @param path the file
 * @return nullptr on success, otherwise why it failed (a message for the player)
 */
const char *game_save(const game_t *game, const char *path);


/**
 * Loads a game from a file.
 *
 * @param game the game to fill (its previous contents are ignored; it is left empty on failure)
 * @param path the file
 * @return nullptr on success, otherwise why it failed (a message for the player)
 */
const char *game_load(game_t *game, const char *path);


/**
 * Exports a game's proof to a proof file.
 *
 * @param game the game
 * @param path the file
 * @return nullptr on success, otherwise why it failed (a message for the player)
 */
const char *game_save_proof(const game_t *game, const char *path);


/**
 * A game from a proof file: its proof replayed (see game_from_proof()).
 *
 * @param game the game to fill (its previous contents are ignored; it is left empty on failure)
 * @param path the file
 * @return nullptr on success, otherwise why it failed (a message for the player)
 */
const char *game_load_proof(game_t *game, const char *path);


/**
 * The contents of a game's proof file (what game_save_proof() writes).
 *
 * @param game the game
 * @param out receives the bytes, which the caller frees
 * @param len receives their number
 * @return true on success, false if memory ran out
 */
bool game_proof_to_bytes(const game_t *game, uint8_t **out, size_t *len);


/**
 * A game from the contents of a proof file (what game_load_proof() reads).
 *
 * @param game the game to fill (left empty on failure)
 * @param in the bytes
 * @param len their number
 * @return nullptr on success, otherwise why it failed
 */
const char *game_from_proof_bytes(game_t *game, const uint8_t *in, size_t len);


/**
 * The file contents of a game (what game_save() writes), for the tests and for exporting.
 *
 * @param game the game
 * @param out receives the bytes, which the caller frees
 * @param len receives their number
 * @return true on success, false if memory ran out
 */
bool game_to_bytes(const game_t *game, uint8_t **out, size_t *len);


/**
 * A game from file contents (what game_load() reads).
 *
 * @param game the game to fill (left empty on failure)
 * @param in the bytes
 * @param len their number
 * @return nullptr on success, otherwise why they were refused
 */
const char *game_from_bytes(game_t *game, const uint8_t *in, size_t len);

#endif // SAVE_H
