#ifndef NAMES_H
#define NAMES_H

#include "automata/tiles.h"

/**
    @file
    The names the player reads for blocks, their tags and their weights, as the docs use them
    (docs/rules.md, "The blocks" and "Block properties"). The automata only knows the tiles and
    their letters: every word a player reads belongs here.
*/

/**
 * The name of a tile, for the player.
 *
 * @param tile any tile
 * @return its name ("positive force block", "fusion block"), or "?" for anything else
 */
const char *tile_name(tile_t tile);


/**
 * The name of a tag, for the player.
 *
 * @param tag one tag
 * @return its name ("fusible"), or "?" for anything else
 */
const char *tag_name(tag_t tag);


/**
 * The name of a weight, for the player.
 *
 * @param weight a weight
 * @return its name ("heavy", "light", or "weightless"), or "?" for anything else
 */
const char *weight_name(weight_t weight);

#endif // NAMES_H
