#include "automata/automata.h"
#include "automata/internal/mix.h"
#include "automata/tiles.h"
#include "automata/internal/world.h"

#include <stdlib.h>

/*
    The whole state of an automata: the world, and the player's grab, which belongs to the
    player rather than to the world. Everything the rules need between two steps is here.
*/
struct automata {
    world_t world;
    bool grabbing;      // the player holds a tile
    pos_t grab;         // where that tile is
};


static bool check_start(const world_t *world, size_t w, size_t h, const tile_t *start, size_t *player)
{
    uint64_t side = (uint64_t)world->mask + 1; // 2^32 does not fit a 32-bit size_t
    if (w == 0 || h == 0 || (uint64_t)w > side || (uint64_t)h > side) return false;
    if (w > SIZE_MAX / h) return false;

    // overwriting the world border is considered valid

    size_t players = 0;
    for (size_t i = 0; i < w * h; i++) {
        // reject invalid tile or duplicate player tile
        if (start[i] >= T_COUNT || players > 1) return false;
        if (start[i] == T_PLAYER) {
            players++;
            *player = i;
        }
    }
    // at least one player
    return players == 1;
}


/*
    The start configuration is placed so that its player lands on the origin: the corner of
    the start is the origin minus the player's place within the start (unsigned arithmetic
    wraps around, so a corner "before" 0 is simply near the far edge).
*/
automata_t *automata_create(setup_t setup, size_t w, size_t h, const tile_t *start)
{
    automata_t *a = malloc(sizeof *a);
    if (a == nullptr) return nullptr;
    *a = (automata_t){ 0 };

    size_t player = 0;
    if (!world_init(&a->world, setup) || !check_start(&a->world, w, h, start, &player)) {
        automata_free(a);
        return nullptr;
    }

    pos_t corner = { setup.origin.x - (coord_t)(player % w), setup.origin.y - (coord_t)(player / w) };
    for (size_t y = 0; y < h; y++) {
        for (size_t x = 0; x < w; x++) {
            tile_t tile = start[y * w + x];
            if (tile == setup.background) continue;
            pos_t pos = { corner.x + (coord_t)x, corner.y + (coord_t)y };
            if (!world_set(&a->world, pos, tile)) {   // in the band, or out of memory
                automata_free(a);
                return nullptr;
            }
        }
    }
    return a;
}


void automata_free(automata_t *a)
{
    if (a == nullptr) return;
    world_free(&a->world);
    free(a);
}


tile_t automata_get(const automata_t *a, pos_t p)
{
    return world_get(&a->world, p);
}


void automata_read_rect(const automata_t *a, pos_t corner, size_t w, size_t h, tile_t *out)
{
    for (size_t y = 0; y < h; y++) {
        for (size_t x = 0; x < w; x++) {
            pos_t pos = { corner.x + (coord_t)x, corner.y + (coord_t)y };
            out[y * w + x] = world_get(&a->world, pos);
        }
    }
}


pos_t automata_player(const automata_t *a)
{
    return a->world.player;
}


bool automata_grab(const automata_t *a, pos_t *at)
{
    if (a->grabbing && at != nullptr) *at = a->grab;
    return a->grabbing;
}


uint64_t automata_count(const automata_t *a, tile_t t)
{
    return world_total(&a->world, t);
}


/*
    The world's hash covers the cells; the grab is part of the state too (it decides what
    the player's next action does), so while the player grabs, a number for the grabbed
    position is mixed in as well. The constant keeps it unrelated to any cell's number.
*/
uint64_t automata_hash(const automata_t *a)
{
    uint64_t hash = a->world.hash;
    if (a->grabbing) {
        uint64_t key = ((uint64_t)a->grab.y << 32) | a->grab.x;
        hash ^= mix(key ^ 0x5eed0f6ab1234567);
    }
    return hash;
}


setup_t automata_setup(const automata_t *a)
{
    return a->world.setup;
}
