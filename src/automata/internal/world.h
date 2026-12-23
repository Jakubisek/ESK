#ifndef WORLD_H
#define WORLD_H

#include "automata/automata.h"
#include "automata/internal/hmap.h"

// build switch: make test CHUNK_BITS=2
#ifndef CHUNK_BITS
#define CHUNK_BITS 5
#endif

constexpr unsigned CHUNK_SIDE = 1u << CHUNK_BITS;
constexpr unsigned CHUNK_CELLS = CHUNK_SIDE * CHUNK_SIDE;
static_assert(CHUNK_BITS >= 1 && CHUNK_BITS <= 8);

/**
    One square of CHUNK_SIDE x CHUNK_SIDE cells of the world (see world_t).
*/
typedef struct {
    uint32_t changed;               ///< cells that differ from world_background()
    tile_t cells[CHUNK_CELLS];      ///< row by row
} chunk_t;

/**
    One change of one cell, as the log of written cells holds it (see world_written()).
*/
typedef struct {
    pos_t pos;          ///< the cell
    tile_t old;         ///< what it held before
    tile_t tile;        ///< what it holds after
} write_t;

/**
    The storage of the automata: which tile is in which cell. Private to the automata.

    The world is a torus of 2^side_bits cells on each side. Every position is taken
    modulo the side (the mask), so stepping off one edge lands on the opposite one.

    Only cells that differ from what an untouched cell holds are stored, in chunks of
    CHUNK_SIDE x CHUNK_SIDE cells kept in a hash map. What an untouched cell holds is
    computed, never stored, the border inside the border band, the setup's background
    tile everywhere else. A chunk exists only while at least one of its cells differs
    from that, and is freed the moment none does.

    Chunks are invisible outside this file: everything else reads and writes cells
    by world position through world_get() and world_set(). world_set() is the only
    function that ever writes a cell, and it keeps everything derived from the cells
    up to date: the tile totals, the player's position and the hash.

    CHUNK_BITS is open to change for the needs of scenarios and different machines 
*/
typedef struct {
    setup_t setup;
    coord_t mask;                   ///< 2^side_bits - 1: positions are taken & mask
    hmap_t chunks;                  ///< chunk key -> chunk_t * (stored as a number)
    uint64_t totals[T_COUNT];       ///< how many cells hold each tile (see world_init())
    pos_t player;                   ///< where T_PLAYER was last written
    uint64_t hash;                  ///< see world_set()
    hmap_t tracked[T_COUNT];        ///< for each tracked tile (world_tracks()): the positions holding it
    write_t *written;               ///< every change since world_clear_written(), see world_written()
    size_t written_count;
    size_t written_cap;
    // ---- a cache of the last chunk looked up (see find_chunk() in world.c) ----
    bool cached;                    ///< whether the two fields below hold a lookup
    uint64_t cached_key;            ///< the chunk key of the last lookup
    chunk_t *cached_chunk;          ///< its chunk, or nullptr if that chunk is untouched
} world_t;


/**
 * Prepares an untouched world: every cell holds what world_background() says.
 *
 * @param world the world to initialize
 * @param setup side_bits from CHUNK_BITS to 32, a border narrower than half the side,
 *              and T_EMPTY or T_MATTER as the background
 * @return true on success, false if the setup is not supported or memory ran out
 * @note the totals of an untouched 2^32 world without a border overflow: its
 *       background count is 2^64, stored as 0. They become exact as soon as the world
 *       holds a player, which every valid world does (see world_init() in world.c).
 */
bool world_init(world_t *world, setup_t setup);


/**
 * Releases all memory of the world.
 *
 * @param world an initialized world
 */
void world_free(world_t *world);


/**
 * Takes a position modulo the side of the world.
 *
 * @param world the world
 * @param pos any position
 * @return the same cell, with both coordinates below 2^side_bits
 */
pos_t world_wrap(const world_t *world, pos_t pos);


/**
 * The neighbouring cell in a direction, wrapping around the edges.
 *
 * @param world the world
 * @param pos any position
 * @param dir the direction to step in
 * @return the neighbour, with both coordinates below 2^side_bits
 */
pos_t world_step(const world_t *world, pos_t pos, dir_t dir);


/**
 * The opposite direction.
 *
 * @param dir any direction
 * @return the direction pointing the other way
 * @note relies on the order of dir_t: up and down, then left and right, so each direction
 *       and its opposite differ only in the lowest bit
 */
static inline dir_t dir_opposite(dir_t dir)
{
    return (dir_t)(dir ^ 1);
}
static_assert(DIR_UP == 0 && DIR_DOWN == 1 && DIR_LEFT == 2 && DIR_RIGHT == 3);


/**
    A signed displacement between two cells, as the player sees it.
*/
typedef struct { int32_t x, y; } offset_t;


/**
 * The shortest way from one cell to another, as a signed displacement: on a torus every
 * cell can be reached both ways round, and this picks the shorter one on each axis.
 *
 * @param world the world
 * @param from where the displacement starts (the origin, for the coordinates the player sees)
 * @param to where it ends
 * @return the displacement, each part in [-2^(side_bits-1), 2^(side_bits-1))
 */
offset_t world_offset(const world_t *world, pos_t from, pos_t to);


/**
 * Says whether a cell lies in the border band: the cells within `border` of the seam,
 * where coordinates wrap around. These cells always hold the border and are never written.
 *
 * @param world the world
 * @param pos any position
 * @return true inside the band
 */
bool world_in_band(const world_t *world, pos_t pos);


/**
 * What a cell holds while it is untouched: the border inside the band, the setup's
 * background tile everywhere else.
 *
 * @param world the world
 * @param pos any position
 * @return the tile of an untouched cell at `pos`
 */
tile_t world_background(const world_t *world, pos_t pos);


/**
 * Reads a cell of a world.
 *
 * @param world the world
 * @param pos any position
 * @return the tile in that cell
 */
tile_t world_get(const world_t *world, pos_t pos);


/**
 * Writes a cell: one of the only two ways a cell ever changes (with world_set_hidden()).
 *
 * @param world the world
 * @param pos any position
 * @param tile the tile to put there
 * @return true on success (writing the tile a cell already holds included), false if
 *         the cell lies in the border band or memory ran out (the world is then unchanged)
 */
bool world_set(world_t *world, pos_t pos, tile_t tile);


/**
 * Writes a cell that the tick's phases do not see: like world_set() (the chunks, the totals,
 * the hash and the player's place all follow), but the tile is not added to its tracked set
 * (world_tracks()), the tile it replaces is not removed from its set either, and the write
 * is not logged. The cache writes the cells of replayed regions this way, which the phases
 * must skip (their tiles are hidden, see world_hide()).
 *
 * @param world the world
 * @param pos any position
 * @param tile the tile to put there
 * @return as world_set()
 */
bool world_set_hidden(world_t *world, pos_t pos, tile_t tile);


/**
 * Hides a cell's tile from its tracked set (if it has one), so the phases that start from
 * every tile of a kind no longer see it. Its cell keeps the tile.
 *
 * @param world the world
 * @param pos any position
 */
void world_hide(world_t *world, pos_t pos);


/**
 * Undoes world_hide(): the cell's tile is in its tracked set again (if it has one), and the
 * cell is logged as written (with the same tile before and after), so whatever is kept from
 * tick to tick (the bodies) looks at it again.
 *
 * @param world the world
 * @param pos any position
 * @return true on success, false if memory ran out
 */
bool world_reveal(world_t *world, pos_t pos);


/**
 * How many cells hold a tile.
 *
 * @param world the world
 * @param tile the tile to count
 * @return the number of cells (exact in any world that holds a player)
 */
uint64_t world_total(const world_t *world, tile_t tile);


/**
 * Whether the world keeps the positions of a tile in a set (world_next_of()). These are the
 * tiles whose phases start from every one of them: force blocks (interactions), bonding blocks
 * (bodies) and corrosion. Never a background tile, so the sets only ever hold written cells.
 */
static inline bool world_tracks(tile_t tile)
{
    return tile == T_POS || tile == T_NEG || tile == T_BOND || tile == T_CORR;
}


/**
 * Walks over every cell holding one tracked tile, each exactly once, without walking the rest
 * of the world:
 *
 *     size_t cursor = 0;
 *     pos_t pos;
 *     while (world_next_of(world, T_BOND, &cursor, &pos)) { ... }
 *
 * @param world the world
 * @param tile a tile world_tracks() is true for
 * @param cursor where the walk has got to, updated (start at 0)
 * @param pos receives the next cell
 * @return true if there was a next cell, false once every such cell has been visited
 * @warning the world must not change during the walk (a write can move the set's entries)
 * @note the order follows the set's hash map, so it is arbitrary: nothing may depend on it
 */
bool world_next_of(const world_t *world, tile_t tile, size_t *cursor, pos_t *pos);


/**
 * The log of written cells: every change of a cell's tile since the log was last cleared, in
 * the order of the writes, with the tile before and after. A cell written several times is
 * listed several times; a write that changes nothing is not listed (but a revealed cell is, with
 * the same tile before and after, see world_reveal()). Phases that keep something from tick to
 * tick read it to find where, and how, the world changed.
 *
 * @param world the world
 * @param count receives the number of entries
 * @return the entries, valid until the next write or world_clear_written()
 */
const write_t *world_written(const world_t *world, size_t *count);


/**
 * What one cell adds to the world's hash (see world_set()): the hash is the XOR of this over
 * every cell that differs from its background, so the XOR over any set of cells is that set's
 * own hash, and a change of a cell from `old` to `tile` changes it by the XOR of both (when
 * neither is the background).
 *
 * @param pos the cell
 * @param tile what it holds
 * @return its contribution
 */
uint64_t world_cell_hash(pos_t pos, tile_t tile);


/**
 * Empties the log of written cells (keeping its memory).
 *
 * @param world the world
 */
void world_clear_written(world_t *world);


/**
    Where a walk over the stored cells has got to, see world_next().
*/
typedef struct {
    size_t slot;        ///< the chunk map's slot being walked
    unsigned cell;      ///< the next cell within that chunk
} world_cursor_t;


/**
 * Walks over every cell that differs from its background, each exactly once:
 *
 *     world_cursor_t cursor = { 0 };
 *     pos_t pos;
 *     tile_t tile;
 *     while (world_next(world, &cursor, &pos, &tile)) { ... }
 *
 * Cells that hold their background are never visited, whether or not a chunk is stored
 * for them: an empty cell in an empty world, a matter cell in a matter world, the band.
 *
 * @param world the world
 * @param cursor where the walk has got to, updated
 * @param pos receives the next cell
 * @param tile receives its tile
 * @return true if there was a next cell, false once every cell has been visited
 * @warning the world must not change during the walk: writing a cell can create or free a
 *          chunk, which moves the entries of the chunk map
 * @note the order follows the chunk map, so it is fixed for one history of writes but
 *       otherwise arbitrary: nothing may depend on it
 */
bool world_next(const world_t *world, world_cursor_t *cursor, pos_t *pos, tile_t *tile);


/**
 * How many chunks are stored.
 *
 * @param world the world
 * @return the number of chunks, 0 for an untouched world
 */
size_t world_chunk_count(const world_t *world);

#endif // WORLD_H
