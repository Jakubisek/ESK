#include "automata/internal/interact.h"
#include "automata/internal/lines.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"
#include "automata/tiles.h"

#include <stdlib.h>


// appends one interaction, doubling the list's memory when it is full
static bool add(interactions_t *list, interaction_t item)
{
    interaction_t *items = reserve(list->items, &list->cap, list->count + 1, sizeof *items);
    if (items == nullptr) return false;
    list->items = items;
    list->items[list->count++] = item;
    return true;
}

// returns false only if memory ran out but finding nothing still returns true
static bool look(automata_t *a, pos_t pos, tile_t tile, dir_t dir)
{
    const world_t *world = &a->world;
    bool warpable = tile_is(tile, TAG_WARPABLE);

    pos_t next;
    // considers warp space: tiles can touch through a large warp space gap
    if (!line_ahead(world, pos, dir, warpable, &next)) return true;
    tile_t next_tile = world_get(world, next);

    // same kind repel
    if (next_tile == tile) {
        interaction_t found = { FORCE_REPULSION, pos, next, dir_opposite(dir), dir };
        return add(&a->interactions, found);
    }

    pos_t far;
    // considers warp space: the gap between T_POS and T_NEG must be exactly one in real space
    if (next_tile != T_EMPTY || !line_ahead(world, next, dir, warpable, &far)) return true;
    tile_t far_tile = world_get(world, far); // so make another step

    // opposites attract
    if ((far_tile == T_POS || far_tile == T_NEG) && far_tile != tile) {
        interaction_t found = { FORCE_ATTRACTION, pos, far, dir, dir_opposite(dir) };
        return add(&a->interactions, found);
    }
    return true;
}


bool find_interactions(automata_t *a)
{
    a->interactions.count = 0;
    // no force block, no interaction: skip the walk
    if (world_total(&a->world, T_POS) == 0 && world_total(&a->world, T_NEG) == 0) return true;

    world_cursor_t cursor = { 0 };
    pos_t pos;
    tile_t tile;
    while (world_next(&a->world, &cursor, &pos, &tile)) {
        if (tile != T_POS && tile != T_NEG) continue;
        // only look right or down, because that is the canonical orientation
        if (!look(a, pos, tile, DIR_RIGHT) || !look(a, pos, tile, DIR_DOWN)) return false;
    }
    return true;
}


void interactions_free(interactions_t *list)
{
    free(list->items);
    *list = (interactions_t){ 0 };
}
