#include "automata/internal/world.h"
#include "automata/internal/mix.h"
#include "automata/internal/util.h"

#include <stddef.h>
#include <stdlib.h>


static uint64_t chunk_key(pos_t pos)
{
    return pos_key((pos_t){ pos.x >> CHUNK_BITS, pos.y >> CHUNK_BITS });
}


static size_t cell_index(pos_t pos)
{
    return ((size_t)(pos.y & (CHUNK_SIDE - 1)) << CHUNK_BITS) | (pos.x & (CHUNK_SIDE - 1));
}


/*
    The chunk holding `pos`, or nullptr if that chunk is untouched. Reads come in runs along
    rows, bodies and corridors, so most of them land in the chunk of the read before; the last
    lookup is remembered (untouched chunks too) and a repeat costs no hash map lookup.

    Remembering changes nothing a reader can see, so readers keep a const world: the cache is
    written through a cast. That is allowed because no world_t is ever defined const, only
    pointed to as const. Creating or freeing a chunk forgets the cache (see forget_chunk()).
*/
static chunk_t *find_chunk(const world_t *world, pos_t pos)
{
    uint64_t key = chunk_key(pos);
    if (world->cached && world->cached_key == key) return world->cached_chunk;

    uint64_t value;
    chunk_t *chunk = hmap_get(&world->chunks, key, &value) ? (chunk_t *)(uintptr_t)value : nullptr;
    world_t *cache = (world_t *)world;
    cache->cached = true;
    cache->cached_key = key;
    cache->cached_chunk = chunk;
    return chunk;
}


// the chunks changed, so the remembered lookup may be wrong
static void forget_chunk(world_t *world)
{
    world->cached = false;
}


// pos will be in the new chunk
static chunk_t *create_chunk(world_t *world, pos_t pos)
{
    chunk_t *chunk = malloc(sizeof *chunk);
    if (chunk == nullptr) return nullptr;

    pos_t corner = { pos.x & ~(CHUNK_SIDE - 1), pos.y & ~(CHUNK_SIDE - 1) };
    for (unsigned dy = 0; dy < CHUNK_SIDE; dy++) {
        for (unsigned dx = 0; dx < CHUNK_SIDE; dx++) {
            pos_t cell = { corner.x + dx, corner.y + dy };
            // new chunks do not have to be uniform: a chunk might contain border
            chunk->cells[cell_index(cell)] = world_background(world, cell);
        }
    }
    chunk->changed = 0;

    // hmap stores numbers so double typecast to avoid warning on systems where ptr is not 64b
    if (!hmap_put(&world->chunks, chunk_key(pos), (uint64_t)(uintptr_t)chunk)) {
        free(chunk);
        return nullptr;
    }
    forget_chunk(world);
    return chunk;
}


/*
    The hash of the world is the XOR of one pseudo-random number for every cell that
    differs from its background, and this is that number for `tile` at `pos`.
*/
uint64_t world_cell_hash(pos_t pos, tile_t tile)
{
    return mix(mix(pos_key(pos)) + tile);
}


/*
    A full borderless world has 2^64 tiles, but will contain exactly one player tile,
    meaning a world can have at most 2^64 - 1 tiles (of one type) which fits uint64.
*/
bool world_init(world_t *world, setup_t setup)
{
    *world = (world_t){ .setup = setup };

    // refuse to create when any precondition is not met
    if (setup.side_bits < CHUNK_BITS || setup.side_bits > 32) return false;
    if (setup.border >= (coord_t)1 << (setup.side_bits - 1)) return false;
    if (setup.background != T_EMPTY && setup.background != T_MATTER) return false;

    world->mask = setup.side_bits == 32 ? UINT32_MAX : ((coord_t)1 << setup.side_bits) - 1;

    // direct calculation of border count
    uint64_t side = (uint64_t)world->mask + 1;
    uint64_t inner = side - 2 * (uint64_t)setup.border;
    world->totals[setup.background] = inner * inner;
    world->totals[T_BORDER] = side * side - inner * inner;
    return true;
}


void world_free(world_t *world)
{
    const hmap_t *chunks = &world->chunks;
    const size_t start = hmap_next(chunks, 0); 
    for (size_t i = start; i < chunks->cap; i = hmap_next(chunks, i + 1)) {
        free((chunk_t *)(uintptr_t)chunks->values[i]);
    }
    hmap_free(&world->chunks);
    for (tile_t t = 0; t < T_COUNT; t++) hmap_free(&world->tracked[t]);
    free(world->written);
    *world = (world_t){ 0 };
}


pos_t world_wrap(const world_t *world, pos_t pos)
{
    return (pos_t){ pos.x & world->mask, pos.y & world->mask };
}


pos_t world_step(const world_t *world, pos_t pos, dir_t dir)
{
    switch (dir) {
        case DIR_UP:    pos.y--; break;
        case DIR_DOWN:  pos.y++; break;
        case DIR_LEFT:  pos.x--; break;
        case DIR_RIGHT: pos.x++; break;
    }
    return world_wrap(world, pos);
}


static int32_t axis_offset(coord_t mask, coord_t from, coord_t to)
{
    // calculate in 64b to fit full 2^32 side
    int64_t ahead = (coord_t)(to - from) & mask;
    // past half the side it cheaper to wrap around
    if (ahead > mask / 2) ahead -= (int64_t)mask + 1;
    return (int32_t)ahead;
}


offset_t world_offset(const world_t *world, pos_t from, pos_t to)
{
    return (offset_t){
        axis_offset(world->mask, from.x, to.x),
        axis_offset(world->mask, from.y, to.y)
    };
}


// the band is the first `border` and the last `border` rows and columns
bool world_in_band(const world_t *world, pos_t pos)
{
    pos = world_wrap(world, pos);
    coord_t border = world->setup.border;
    coord_t last = world->mask - border;     // the last coordinate outside the band
    return pos.x < border || pos.x > last || pos.y < border || pos.y > last;
}


tile_t world_background(const world_t *world, pos_t pos)
{
    return world_in_band(world, pos) ? T_BORDER : world->setup.background;
}


tile_t world_get(const world_t *world, pos_t pos)
{
    pos = world_wrap(world, pos);
    const chunk_t *chunk = find_chunk(world, pos);
    if (chunk == nullptr) return world_background(world, pos);
    return chunk->cells[cell_index(pos)];
}


/*
    Writes a cell, seen or hidden (see world_set_hidden()): a hidden write leaves the tracked
    sets and the log of written cells alone, and does everything else the same.
*/
static bool write_cell(world_t *world, pos_t pos, tile_t tile, bool hidden)
{
    pos = world_wrap(world, pos);
    if (world_in_band(world, pos)) return false;

    tile_t background = world_background(world, pos);
    chunk_t *chunk = find_chunk(world, pos);
    tile_t old = chunk != nullptr ? chunk->cells[cell_index(pos)] : background;

    // no actual change in the chunk
    if (old == tile) return true;

    // the only steps that can fail come first, so a failed write leaves the world as it was
    // (making room in the log changes nothing the world holds)
    bool tracked = !hidden && world_tracks(tile);
    if (!hidden) {
        write_t *log = reserve(world->written, &world->written_cap, world->written_count + 1, sizeof *log);
        if (log == nullptr) return false;
        world->written = log;
    }
    if (tracked && !hmap_put(&world->tracked[tile], pos_key(pos), 0)) return false;
    if (chunk == nullptr) {
        chunk = create_chunk(world, pos);
        if (chunk == nullptr) {
            if (tracked) hmap_remove(&world->tracked[tile], pos_key(pos));
            return false;
        }
    }
    if (!hidden && world_tracks(old)) hmap_remove(&world->tracked[old], pos_key(pos));
    tile_t *cell = &chunk->cells[cell_index(pos)];

    if (old == background) chunk->changed++;
    if (tile == background) chunk->changed--;

    // a cell contributes only while it differs from its background
    // then repeated XOR reverts hash to its previous state
    if (old != background) world->hash ^= world_cell_hash(pos, old);
    if (tile != background) world->hash ^= world_cell_hash(pos, tile);

    world->totals[old]--;
    world->totals[tile]++;
    if (tile == T_PLAYER) world->player = pos;
    *cell = tile;
    if (!hidden) world->written[world->written_count++] = (write_t){ .pos = pos, .old = old, .tile = tile };

    // a chunk returned to its initial state: drop it from hmap
    if (chunk->changed == 0) {
        hmap_remove(&world->chunks, chunk_key(pos));
        free(chunk);
        forget_chunk(world);
    }
    return true;
}


bool world_set(world_t *world, pos_t pos, tile_t tile)
{
    return write_cell(world, pos, tile, false);
}


bool world_set_hidden(world_t *world, pos_t pos, tile_t tile)
{
    return write_cell(world, pos, tile, true);
}


void world_hide(world_t *world, pos_t pos)
{
    pos = world_wrap(world, pos);
    tile_t tile = world_get(world, pos);
    if (world_tracks(tile)) hmap_remove(&world->tracked[tile], pos_key(pos));
}


/*
    The log entry changes nothing (old and new tile are the same), but whoever keeps something
    from tick to tick looks at the cell again, as after any write.
*/
bool world_reveal(world_t *world, pos_t pos)
{
    pos = world_wrap(world, pos);
    tile_t tile = world_get(world, pos);
    write_t *log = reserve(world->written, &world->written_cap, world->written_count + 1, sizeof *log);
    if (log == nullptr) return false;
    world->written = log;
    if (world_tracks(tile) && !hmap_put(&world->tracked[tile], pos_key(pos), 0)) return false;
    world->written[world->written_count++] = (write_t){ .pos = pos, .old = tile, .tile = tile };
    return true;
}


/*
    The walk goes chunk by chunk in the order of the chunk map's slots, and cell by cell
    within a chunk. A chunk's key holds its chunk coordinates, the cell's world position
    times CHUNK_SIDE, so the chunk's corner is the key's two halves shifted back up. Cells
    equal to their background are skipped: a stored chunk still holds untouched cells, and
    those must look exactly like the cells of chunks that are not stored.
*/
bool world_next(const world_t *world, world_cursor_t *cursor, pos_t *pos, tile_t *tile)
{
    const hmap_t *chunks = &world->chunks;
    while (true) {
        cursor->slot = hmap_next(chunks, cursor->slot);
        if (cursor->slot >= chunks->cap) return false;

        uint64_t key = chunks->keys[cursor->slot];
        const chunk_t *chunk = (const chunk_t *)(uintptr_t)chunks->values[cursor->slot];
        pos_t chunk_pos = key_pos(key);
        pos_t corner = { chunk_pos.x << CHUNK_BITS, chunk_pos.y << CHUNK_BITS };

        while (cursor->cell < CHUNK_CELLS) {
            unsigned i = cursor->cell++;
            pos_t cell = { corner.x + (i & (CHUNK_SIDE - 1)), corner.y + (i >> CHUNK_BITS) };
            if (chunk->cells[i] != world_background(world, cell)) {
                *pos = cell;
                *tile = chunk->cells[i];
                return true;
            }
        }
        cursor->cell = 0;
        cursor->slot++;
    }
}


const write_t *world_written(const world_t *world, size_t *count)
{
    *count = world->written_count;
    return world->written;
}


void world_clear_written(world_t *world)
{
    world->written_count = 0;
}


// a tracked tile's set holds the positions as keys; the walk follows the set's slots
bool world_next_of(const world_t *world, tile_t tile, size_t *cursor, pos_t *pos)
{
    const hmap_t *set = &world->tracked[tile];
    size_t slot = hmap_next(set, *cursor);
    if (slot >= set->cap) return false;
    *pos = key_pos(set->keys[slot]);
    *cursor = slot + 1;
    return true;
}


uint64_t world_total(const world_t *world, tile_t tile)
{
    return world->totals[tile];
}


size_t world_chunk_count(const world_t *world)
{
    return world->chunks.count;
}
