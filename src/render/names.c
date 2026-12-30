#include "render/names.h"

/*
    The tiles' names, in the words of docs/rules.md: the blocks whose name alone would be the
    name of a rule (fusion, warp space, bonds, score) are called "... block".
*/
static const char *const TILE_NAMES[T_COUNT] = {
    [T_EMPTY]  = "empty",
    [T_BORDER] = "border",
    [T_POS]    = "positive force",
    [T_NEG]    = "negative force",
    [T_MATTER] = "matter",
    [T_FUSION] = "fusion block",
    [T_WARP]   = "warp block",
    [T_BOND]   = "bonding block",
    [T_GEN]    = "generator",
    [T_SCORE]  = "score block",
    [T_CORR]   = "corrosion",
    [T_PLAYER] = "player",
};


const char *tile_name(tile_t tile)
{
    return tile < T_COUNT && TILE_NAMES[tile] != nullptr ? TILE_NAMES[tile] : "?";
}


const char *tag_name(tag_t tag)
{
    switch (tag) {
        case TAG_FUSIBLE:    return "fusible";
        case TAG_BONDABLE:   return "bondable";
        case TAG_MOVABLE:    return "movable";
        case TAG_WARPABLE:   return "warpable";
        case TAG_CORRODIBLE: return "corrodible";
        case TAG_ACTIVE:     return "active";
    }
    return "?";
}


const char *weight_name(weight_t weight)
{
    switch (weight) {
        case WEIGHT_HEAVY: return "heavy";
        case WEIGHT_LIGHT: return "light";
        case WEIGHT_NONE:  return "weightless";
    }
    return "?";
}
