#include "automata/internal/snapshot.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"
#include "automata/internal/world.h"

#include <stdlib.h>

// version 1 writes tile values as the enum numbers them (FORMAT.md); a change needs a new version
static_assert(T_EMPTY == 0 && T_POS == 1 && T_NEG == 2 && T_MATTER == 3 && T_FUSION == 4 && T_WARP == 5);
static_assert(T_BOND == 6 && T_GEN == 7 && T_SCORE == 8 && T_CORR == 9 && T_BORDER == 10 && T_PLAYER == 11);
static_assert(T_COUNT <= 16);   // two tiles per byte

// the newest format version, the one encoding writes
constexpr uint8_t VERSION = 1;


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


// writes a stretch's tiles, two per byte, the first in the low four bits
static void put_tiles(output_t *out, const cell_t *cells, size_t length)
{
    for (size_t i = 0; i < length; i += 2) {
        uint8_t high = i + 1 < length ? (uint8_t)cells[i + 1].tile : 0;
        put_byte(out, (uint8_t)(cells[i].tile | high << 4));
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
    put_byte(&o, setup->background);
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
