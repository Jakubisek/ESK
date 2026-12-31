#include "render/names.h"

/*
    The tiles' names, as the docs use them: every block's name says "block" (sections named after
    what a block does, such as Fusion, keep the bare word).
*/
static const char *const TILE_NAMES[T_COUNT] = {
    [T_EMPTY]  = "empty",
    [T_BORDER] = "border block",
    [T_POS]    = "positive force block",
    [T_NEG]    = "negative force block",
    [T_MATTER] = "matter block",
    [T_FUSION] = "fusion block",
    [T_WARP]   = "warp block",
    [T_BOND]   = "bonding block",
    [T_GEN]    = "generator block",
    [T_SCORE]  = "score block",
    [T_CORR]   = "corrosion block",
    [T_PLAYER] = "player block",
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
