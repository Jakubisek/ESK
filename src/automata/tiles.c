#include "automata/tiles.h"

constexpr uint8_t FUS = TAG_FUSIBLE;
constexpr uint8_t BON = TAG_BONDABLE;
constexpr uint8_t MOV = TAG_MOVABLE;
constexpr uint8_t WRP = TAG_WARPABLE;
constexpr uint8_t COR = TAG_CORRODIBLE;
constexpr uint8_t ACT = TAG_ACTIVE;

const tile_info_t TILE_INFO[T_COUNT] = {
    [T_EMPTY]  = { '.', WEIGHT_NONE, 0,                                    "empty" },
    [T_BORDER] = { '#', WEIGHT_NONE, 0,                                    "border" },
    [T_POS]    = { 'P', WEIGHT_HEAVY, FUS | BON | MOV | WRP | COR | ACT,   "positive force" },
    [T_NEG]    = { 'N', WEIGHT_LIGHT, FUS | BON | MOV | WRP | COR | ACT,   "negative force" },
    [T_MATTER] = { 'M', WEIGHT_LIGHT, FUS | BON | MOV | WRP | COR,         "matter" },
    [T_FUSION] = { 'F', WEIGHT_HEAVY,       BON | MOV,                     "fusion" },
    [T_WARP]   = { 'W', WEIGHT_LIGHT, FUS |       MOV,                     "warp" },
    [T_BOND]   = { 'B', WEIGHT_LIGHT, FUS | BON | MOV | WRP | COR,         "bonding" },
    [T_GEN]    = { 'G', WEIGHT_LIGHT, FUS | BON | MOV | WRP,               "generator" },
    [T_SCORE]  = { 'S', WEIGHT_HEAVY, FUS,                                 "score" },
    [T_CORR]   = { 'C', WEIGHT_LIGHT, FUS |       MOV | WRP |       ACT,   "corrosion" },
    [T_PLAYER] = { '@', WEIGHT_NONE,              MOV | WRP |       ACT,   "player" },
};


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


tile_t tile_from_letter(char letter)
{
    for (tile_t t = 0; t < T_COUNT; t++) {
        if (TILE_INFO[t].letter == letter) return t;
    }
    return T_COUNT;
}


/*
    The recipes (see "Fusion" in docs/rules.md), each written once, as an unordered pair and
    its product. There are few enough that searching the list is simpler than a table.
*/
typedef struct {
    tile_t a, b;
    tile_t product;
} recipe_t;

static const recipe_t RECIPES[] = {
    { T_MATTER, T_MATTER, T_NEG    },
    { T_MATTER, T_NEG,    T_POS    },
    { T_MATTER, T_POS,    T_NEG    },
    { T_POS,    T_NEG,    T_GEN    },
    { T_GEN,    T_GEN,    T_WARP   },
    { T_WARP,   T_NEG,    T_BOND   },
    { T_WARP,   T_POS,    T_FUSION },
    { T_BOND,   T_BOND,   T_SCORE  },
    { T_SCORE,  T_SCORE,  T_CORR   },
    { T_GEN,    T_CORR,   T_WARP   },
};


bool tile_recipe(tile_t near, tile_t far, tile_t *product)
{
    for (size_t i = 0; i < sizeof RECIPES / sizeof RECIPES[0]; i++) {
        const recipe_t *r = &RECIPES[i];
        if ((r->a == near && r->b == far) || (r->a == far && r->b == near)) {
            *product = r->product;
            return true;
        }
    }
    return false;
}


size_t tile_recipe_count(void)
{
    return sizeof RECIPES / sizeof RECIPES[0];
}


void tile_recipe_at(size_t index, tile_t *a, tile_t *b, tile_t *product)
{
    *a = RECIPES[index].a;
    *b = RECIPES[index].b;
    *product = RECIPES[index].product;
}
