#include "automata/tiles.h"

constexpr uint8_t FUS = TAG_FUSIBLE;
constexpr uint8_t BON = TAG_BONDABLE;
constexpr uint8_t MOV = TAG_MOVABLE;
constexpr uint8_t WRP = TAG_WARPABLE;
constexpr uint8_t COR = TAG_CORRODIBLE;
constexpr uint8_t ACT = TAG_ACTIVE;

const tile_info_t TILE_INFO[T_COUNT] = {
    [T_EMPTY]  = { '.', WEIGHT_NONE, 0 },
    [T_BORDER] = { '#', WEIGHT_NONE, 0 },
    [T_POS]    = { 'P', WEIGHT_HEAVY, FUS | BON | MOV | WRP | COR | ACT },
    [T_NEG]    = { 'N', WEIGHT_LIGHT, FUS | BON | MOV | WRP | COR | ACT },
    [T_MATTER] = { 'M', WEIGHT_LIGHT, FUS | BON | MOV | WRP | COR       },
    [T_FUSION] = { 'F', WEIGHT_HEAVY,       BON | MOV                   },
    [T_WARP]   = { 'W', WEIGHT_LIGHT, FUS |       MOV                   },
    [T_BOND]   = { 'B', WEIGHT_LIGHT, FUS | BON | MOV | WRP | COR       },
    [T_GEN]    = { 'G', WEIGHT_LIGHT, FUS | BON | MOV | WRP             },
    [T_SCORE]  = { 'S', WEIGHT_HEAVY, FUS                               },
    [T_CORR]   = { 'C', WEIGHT_LIGHT, FUS |       MOV | WRP |       ACT },
    [T_PLAYER] = { '@', WEIGHT_NONE,              MOV | WRP |       ACT },
};


tile_t tile_from_letter(char letter)
{
    for (tile_t t = 0; t < T_COUNT; t++) {
        if (TILE_INFO[t].letter == letter) return t;
    }
    return T_COUNT;
}
