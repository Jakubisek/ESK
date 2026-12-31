#ifndef TEXT_H
#define TEXT_H

#include "engines/common/game.h"

/**
    @file
    Worlds as text, in the standard notation: one row per line, one letter per tile (tiles.h),
    '.' for an empty cell; a slash also ends a row, so a small world fits on one line
    ("P.N/M@" is two rows). Spaces and tabs are ignored, so rows may be spaced for alignment;
    shorter rows are padded with empty cells; a carriage return before a line's end is ignored
    too. Border tiles ('#') cannot be written: a text world has no border.

    A text world keeps nothing but its tiles. Loaded, it becomes a creative game in a world of
    the normal size (TEXT_WORLD_BITS), without a border, on an empty background, with the player
    at the world's middle; saved, only its tiles are written back (the smallest rectangle that
    holds them all), so its proof, its settings and its speed are not kept.
*/

/// the size of a world loaded from text, as a power of two
constexpr uint8_t TEXT_WORLD_BITS = 16;


/**
 * Reads a world written as text.
 *
 * A text without a player gets one in a new row above its top left tile, so the player
 * starts beside the world rather than somewhere far away.
 *
 * @param text the text (need not end with a 0)
 * @param len its length
 * @param w receives the width of the start
 * @param h receives its height
 * @param tiles receives its tiles, row by row, which the caller frees
 * @return nullptr on success, otherwise why the text was refused (a message for the player,
 *         valid until the next call)
 */
const char *text_parse(const char *text, size_t len, size_t *w, size_t *h, tile_t **tiles);


/**
 * A new game from a world written as text (see the file overview).
 *
 * @param game the game to fill (left empty on failure)
 * @param text the text
 * @param len its length
 * @return nullptr on success, otherwise why it was refused
 */
const char *game_from_text(game_t *game, const char *text, size_t len);


/**
 * A game's world written as text: the smallest rectangle holding all its tiles (around the
 * player, see automata_bounds()), one line per row.
 *
 * @param game the game
 * @param out receives the text, which the caller frees
 * @param len receives its length
 * @return true on success, false if memory ran out
 */
bool game_to_text(const game_t *game, char **out, size_t *len);


/**
 * Loads a text world from a file.
 *
 * @param game the game to fill (left empty on failure)
 * @param path the file
 * @return nullptr on success, otherwise why it failed
 */
const char *game_load_text(game_t *game, const char *path);


/**
 * Saves a game's world as text to a file (safely, as game_save() does).
 *
 * @param game the game
 * @param path the file
 * @return nullptr on success, otherwise why it failed
 */
const char *game_save_text(const game_t *game, const char *path);

#endif // TEXT_H
