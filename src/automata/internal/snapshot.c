#include "automata/internal/snapshot.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"
#include "automata/internal/world.h"
#include "automata/tiles.h"

#include <stdlib.h>

// the newest format version, the one encoding writes
constexpr uint8_t VERSION = 2;

/*
    The tile values of each format version (FORMAT.md): the tile each value stands for, by
    value. They are the format's own numbers, fixed for good, and not the enum's: the enum may
    be reordered without touching a single file. A version's table never changes once it is
    used; a new tile, or a new order, needs a new version (older builds could not read it).
    Version 1 numbered the tiles in the prototype's order; version 2 by what they cost to make
    out of matter (the enum's order since). Both are read; version 2 is written.
*/
constexpr size_t FORMAT_TILE_COUNT = 12;
static const tile_t VERSION_1_TILES[FORMAT_TILE_COUNT] = {
    T_EMPTY, T_POS, T_NEG, T_MATTER, T_FUSION, T_WARP, T_BOND, T_GEN, T_SCORE, T_CORR, T_BORDER, T_PLAYER,
};
static const tile_t VERSION_2_TILES[FORMAT_TILE_COUNT] = {
    T_EMPTY, T_MATTER, T_NEG, T_POS, T_GEN, T_WARP, T_BOND, T_FUSION, T_SCORE, T_CORR, T_BORDER, T_PLAYER,
};
static_assert(FORMAT_TILE_COUNT == T_COUNT);    // every tile has a value (and each only one: see test_snapshot)
static_assert(FORMAT_TILE_COUNT <= 16);         // two tiles per byte


// the table of a format version, nullptr for an unknown version
static const tile_t *version_tiles(uint8_t version)
{
    switch (version) {
        case 1: return VERSION_1_TILES;
        case 2: return VERSION_2_TILES;
        default: return nullptr;
    }
}


// the value of a tile in the newest version
static uint8_t format_value(tile_t tile)
{
    uint8_t value = 0;
    while (value < FORMAT_TILE_COUNT && VERSION_2_TILES[value] != tile) value++;
    return value;
}


/*
    The bytes written so far. A write that runs out of memory sets `failed`, and every later
    write does nothing, so the encoder only checks once, at the end.
*/
typedef struct {
    uint8_t *bytes;
    size_t len;
    size_t cap;
    bool failed;
} output_t;


static void put_byte(output_t *out, uint8_t byte)
{
    if (out->failed) return;
    uint8_t *grown = reserve(out->bytes, &out->cap, out->len + 1, sizeof *grown);
    if (grown == nullptr) {
        out->failed = true;
        return;
    }
    out->bytes = grown;
    out->bytes[out->len++] = byte;
}


// LEB128: seven bits per byte, least significant first, the top bit set when more follow
static void put_varint(output_t *out, uint64_t value)
{
    while (value >= 0x80) {
        put_byte(out, (uint8_t)(value & 0x7f) | 0x80);
        value >>= 7;
    }
    put_byte(out, (uint8_t)value);
}


typedef struct {
    pos_t pos;
    tile_t tile;
} cell_t;


// orders cells by y, then by x, in the world's own coordinates
static int compare_cells(const void *pa, const void *pb)
{
    const cell_t *a = pa, *b = pb;
    if (a->pos.y != b->pos.y) return a->pos.y < b->pos.y ? -1 : 1;
    if (a->pos.x != b->pos.x) return a->pos.x < b->pos.x ? -1 : 1;
    return 0;
}


/*
    Collects every cell that differs from the background (the only cells world_next() visits),
    sorted, so that the snapshot does not depend on the order of the chunk map.
*/
static cell_t *sorted_cells(const world_t *world, size_t *count)
{
    cell_t *cells = nullptr;
    size_t cap = 0;
    *count = 0;
    world_cursor_t cursor = { 0 };
    pos_t pos;
    tile_t tile;
    while (world_next(world, &cursor, &pos, &tile)) {
        cell_t *grown = reserve(cells, &cap, *count + 1, sizeof *grown);
        if (grown == nullptr) {
            free(cells);
            return nullptr;
        }
        cells = grown;
        cells[(*count)++] = (cell_t){ pos, tile };
    }
    if (*count > 1) qsort(cells, *count, sizeof *cells, compare_cells);
    return cells;
}


// how many cells, from `first`, continue a stretch: the same row, each right after the one before
static size_t stretch_length(const cell_t *cells, size_t count, size_t first)
{
    size_t length = 1;
    while (first + length < count && cells[first + length].pos.y == cells[first].pos.y
           && cells[first + length].pos.x == cells[first].pos.x + length) length++;
    return length;
}


// writes a stretch's tiles as the format's values, two per byte, the first in the low four bits
static void put_tiles(output_t *out, const cell_t *cells, size_t length)
{
    for (size_t i = 0; i < length; i += 2) {
        uint8_t high = i + 1 < length ? format_value(cells[i + 1].tile) : 0;
        put_byte(out, (uint8_t)(format_value(cells[i].tile) | high << 4));
    }
}


/*
    The cells, row by row. A first pass counts the rows (the count comes before them), the
    second writes each row: its distance from the previous one, how many stretches it has, and
    every stretch with its gap, length and tiles.
*/
static void put_rows(output_t *out, const cell_t *cells, size_t count)
{
    size_t rows = 0;
    for (size_t i = 0; i < count; i++) rows += i == 0 || cells[i].pos.y != cells[i - 1].pos.y;
    put_varint(out, rows);

    coord_t previous_y = 0;
    for (size_t row = 0; row < count;) {
        size_t row_end = row, stretches = 0;
        while (row_end < count && cells[row_end].pos.y == cells[row].pos.y) {
            row_end += stretch_length(cells, count, row_end);
            stretches++;
        }
        put_varint(out, cells[row].pos.y - previous_y);
        put_varint(out, stretches);
        previous_y = cells[row].pos.y;

        uint64_t end = 0;      // the x right after the previous stretch
        for (size_t i = row; i < row_end;) {
            size_t length = stretch_length(cells, count, i);
            put_varint(out, cells[i].pos.x - end);
            put_varint(out, length);
            put_tiles(out, &cells[i], length);
            end = (uint64_t)cells[i].pos.x + length;
            i += length;
        }
        row = row_end;
    }
}


bool snapshot_encode(const automata_t *a, uint8_t **out, size_t *len)
{
    const world_t *world = &a->world;
    const setup_t *setup = &world->setup;
    size_t count;
    cell_t *cells = sorted_cells(world, &count);
    if (cells == nullptr && count > 0) return false;

    output_t o = { 0 };
    put_byte(&o, VERSION);
    put_byte(&o, setup->side_bits);
    put_byte(&o, format_value(setup->background));
    put_varint(&o, setup->border);
    put_varint(&o, setup->origin.x);
    put_varint(&o, setup->origin.y);
    put_byte(&o, a->grabbing ? (uint8_t)(a->grab_dir + 1) : 0);
    if (a->grabbing) {
        put_varint(&o, a->grab.x);
        put_varint(&o, a->grab.y);
    }
    put_rows(&o, cells, count);
    free(cells);

    if (o.failed) {
        free(o.bytes);
        return false;
    }
    *out = o.bytes;
    *len = o.len;
    return true;
}


/*
    The bytes still to read. A read past the end, or a number that breaks the format, sets
    `failed`, and every later read gives 0, so the decoder checks once per step, not per read.
*/
typedef struct {
    const tile_t *tiles;        ///< the tile of each value, as the snapshot's version numbers them
    const uint8_t *bytes;
    size_t len;
    size_t at;
    bool failed;
} input_t;


static uint8_t get_byte(input_t *in)
{
    if (in->failed || in->at >= in->len) {
        in->failed = true;
        return 0;
    }
    return in->bytes[in->at++];
}


/*
    LEB128, as written by put_varint(). A number must be written in as few bytes as it needs
    (so every number has exactly one form, which keeps snapshots canonical) and must fit in 64
    bits.
*/
static uint64_t get_varint(input_t *in)
{
    uint64_t value = 0;
    for (unsigned shift = 0; shift < 64; shift += 7) {
        uint8_t byte = get_byte(in);
        if (in->failed) return 0;
        uint64_t group = byte & 0x7f;
        if (shift == 63 && group > 1) break;           // more than 64 bits
        value |= group << shift;
        if (!(byte & 0x80)) {
            if (byte == 0 && shift > 0) break;          // a needless last group
            return value;
        }
    }
    in->failed = true;
    return 0;
}


// a varint that must not exceed `max`
static uint64_t get_bounded(input_t *in, uint64_t max)
{
    uint64_t value = get_varint(in);
    if (value > max) in->failed = true;
    return in->failed ? 0 : value;
}


/*
    One listed cell, by its format value: it must stand for a tile, one that differs from the
    background, and the cell must lie outside the border band (the band is not part of what a
    snapshot lists).
*/
static bool put_cell(const input_t *in, automata_t *a, coord_t x, coord_t y, uint8_t value)
{
    world_t *world = &a->world;
    pos_t pos = { x, y };
    if (value >= FORMAT_TILE_COUNT) return false;
    tile_t tile = in->tiles[value];
    if (tile == world->setup.background || world_in_band(world, pos)) return false;
    return world_set(world, pos, tile);
}


/*
    The rows, each checked as it is read: a row strictly below the previous one, at least one
    stretch, stretches that neither touch nor run past the edge of the world, and a final
    tile byte of an odd stretch whose unused high bits are 0.
*/
static bool get_rows(input_t *in, automata_t *a)
{
    uint64_t side = (uint64_t)a->world.mask + 1;
    uint64_t rows = get_varint(in);
    uint64_t y = 0;
    for (uint64_t row = 0; row < rows && !in->failed; row++) {
        uint64_t dy = get_bounded(in, side);
        if (in->failed || (row > 0 && dy == 0)) return false;
        y += dy;
        uint64_t stretches = get_varint(in);
        if (in->failed || y >= side || stretches == 0) return false;

        uint64_t end = 0;
        for (uint64_t s = 0; s < stretches && !in->failed; s++) {
            uint64_t dx = get_bounded(in, side);
            uint64_t length = get_bounded(in, side);
            if (in->failed || (s > 0 && dx == 0) || length == 0 || end + dx + length > side) return false;
            uint64_t x = end + dx;
            for (uint64_t i = 0; i < length; i += 2) {
                uint8_t byte = get_byte(in);
                if (in->failed) return false;
                if (!put_cell(in, a, (coord_t)(x + i), (coord_t)y, byte & 0x0f)) return false;
                if (i + 1 < length && !put_cell(in, a, (coord_t)(x + i + 1), (coord_t)y, byte >> 4)) return false;
                if (i + 1 == length && (byte >> 4) != 0) return false;
            }
            end = x + length;
        }
    }
    return !in->failed;
}


/*
    Everything after the setup, into an automata whose world is initialised: the grab, the rows,
    and finally the world as a whole: no byte left over, exactly one player, and a grab only on
    a tile a failed push could have grabbed.
*/
static bool decode_world(input_t *in, automata_t *a, uint8_t grab)
{
    if (grab != 0) {
        a->grabbing = true;
        a->grab_dir = (dir_t)(grab - 1);
        a->grab.x = (coord_t)get_bounded(in, a->world.mask);
        a->grab.y = (coord_t)get_bounded(in, a->world.mask);
    }
    if (in->failed || !get_rows(in, a) || in->at != in->len) return false;
    if (world_total(&a->world, T_PLAYER) != 1) return false;
    if (!a->grabbing) return true;
    tile_t held = world_get(&a->world, a->grab);
    return held != T_EMPTY && held != T_PLAYER && tile_is(held, TAG_MOVABLE);
}


/*
    Version 1 or 2 (FORMAT.md, they differ only in the tile values): the setup first, which goes through the same checks as for
    automata_create() (world_init()), then the rest of the world.
*/
automata_t *snapshot_decode(const uint8_t *bytes, size_t len)
{
    input_t in = { .bytes = bytes, .len = len };
    in.tiles = version_tiles(get_byte(&in));
    if (in.tiles == nullptr) return nullptr;

    setup_t setup = { 0 };
    setup.side_bits = get_byte(&in);
    uint8_t background = get_byte(&in);
    setup.background = background < FORMAT_TILE_COUNT ? in.tiles[background] : T_COUNT;    // T_COUNT: refused below
    setup.border = (coord_t)get_bounded(&in, UINT32_MAX);
    setup.origin.x = (coord_t)get_bounded(&in, UINT32_MAX);
    setup.origin.y = (coord_t)get_bounded(&in, UINT32_MAX);
    uint8_t grab = get_byte(&in);
    if (in.failed || grab > 4) return nullptr;

    automata_t *a = malloc(sizeof *a);
    if (a == nullptr) return nullptr;
    *a = (automata_t){ 0 };
    if (!world_init(&a->world, setup) || !decode_world(&in, a, grab)) {
        automata_free(a);
        return nullptr;
    }
    return a;
}
