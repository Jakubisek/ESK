#ifndef TILES_H
#define TILES_H

#include "automata/automata.h"

/**
    @file
    The properties (tags) of every tile.
    Public: the engines show this table to the
    player, but only the automata uses it to decide what really happens.

    Every tag is an adjective that says what can happen to a tile, so a tile with more
    tags takes part in more of the interactions.
    `active` is the one tag about what a tile does instead: it may change the
    world on its own, without any involvement of the player.

    fusible         a fusion block can destroy it or merge it
    bondable        a bonding block bonds to it
    movable         the world can move it (the player can push any tile)
    warpable        it jumps warp corridors: along a line, warp space does not exist for it
    corrodible      corrosion spreads into it
    active          it may act on its own
*/

/**
    Weight decides costs: heavy tiles are compared first, light tiles only on a tie,
    and tiles of no weight are not counted at all.
*/
typedef enum weight : uint8_t {
    /**
        No weight means different things for different tiles. In the standard ruleset the
        player has none so that it never tips a cost: carried along in a pushed row, it adds
        nothing, and a machine decides the same way with or without it. It can still block
        by taking up a cell. For empty cells and the border, which are never part of anything
        that moves, it means "does not apply": the value is arbitrary and never read.
    */
    WEIGHT_NONE,
    WEIGHT_LIGHT,
    WEIGHT_HEAVY,
} weight_t;

typedef enum tag : uint8_t {
    TAG_FUSIBLE    = 1 << 0,
    TAG_BONDABLE   = 1 << 1,
    TAG_MOVABLE    = 1 << 2,
    TAG_WARPABLE   = 1 << 3,
    TAG_CORRODIBLE = 1 << 4,
    TAG_ACTIVE     = 1 << 5,
} tag_t;

typedef struct {
    char letter;        ///< in the text notation
    weight_t weight;
    uint8_t tags;       ///< OR combination of tag_t values
    const char *name;   ///< for the player ("positive force")
} tile_info_t;

/**
    The automata is free to define the tags for each tile in tiles.c. But not every combination
    of tags can be justified in context of other interactions. Also the properties of a tile
    extend beyond just its tags. 

    This declaration also enables the functions below to be inlined.
*/
extern const tile_info_t TILE_INFO[T_COUNT];


/**
 * Answers whether a tile has a certain tag.
 *
 * @param tile any tile
 * @param tag one tag
 * @return true if the tile has it
 */
static inline bool tile_is(tile_t tile, tag_t tag)
{
    return (TILE_INFO[tile].tags & tag) != 0;
}


/**
 * Getter for the weight of a tile.
 *
 * @param tile any tile
 * @return its weight
 */
static inline weight_t tile_weight(tile_t tile)
{
    return TILE_INFO[tile].weight;
}


/**
 * The letter of a tile in the standard text notation.
 *
 * @param tile any tile
 * @return its letter ('.')
 * @note border is not rendered directly
 */
static inline char tile_letter(tile_t tile)
{
    return TILE_INFO[tile].letter;
}


/**
 * The name of a tile, for the player.
 *
 * @param tile any tile
 * @return its name ("positive force")
 */
static inline const char *tile_name(tile_t tile)
{
    return TILE_INFO[tile].name;
}


/**
 * The name of a tag, for the player: the adjective of the list above.
 *
 * @param tag one tag
 * @return its name ("fusible"), or "?" for anything else
 */
const char *tag_name(tag_t tag);


/**
 * The name of a weight, for the player.
 *
 * @param weight a weight
 * @return its name ("heavy", "light", or "weightless")
 */
const char *weight_name(weight_t weight);


/**
 * The tile written as a letter in the text notation.
 *
 * @param letter any character
 * @return the tile, or T_COUNT if no tile is written that way
 */
tile_t tile_from_letter(char letter);


/**
 * A recipe of fusion: what the far victim turns into when a fusion block destroys the near
 * victim in front of it (see the moving phase). The pair is unordered, so the two arguments
 * may be swapped.
 *
 * @param near the tile the fusion block destroys
 * @param far the tile right behind it
 * @param[out] product what the far tile turns into, written only if there is a recipe
 * @return true if the pair has a recipe, false if the far tile stays as it is
 */
bool tile_recipe(tile_t near, tile_t far, tile_t *product);


/**
 * How many recipes of fusion there are (each pair counted once), for listing them.
 *
 * @return the number of recipes
 */
size_t tile_recipe_count(void);


/**
 * One recipe, for listing them: the pair (in no particular order) and the product.
 *
 * @param index which recipe, below tile_recipe_count()
 * @param a receives one tile of the pair
 * @param b receives the other
 * @param product receives what the far tile turns into
 */
void tile_recipe_at(size_t index, tile_t *a, tile_t *b, tile_t *product);

#endif // TILES_H
