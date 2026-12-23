#ifndef CACHE_PARTS_H
#define CACHE_PARTS_H

#include "automata/automata.h"
#include "automata/internal/cache/cache.h"
#include "automata/internal/world.h"

/**
    @file
    What the files of the cache share with each other, and with nothing else:

    - observe.c watches the steps: the footprint, the observed regions and their hashes, the
      end of a window, and cache_observe() itself;
    - entries.c records, completes and matches entries (sharing);
    - cached.c maps the cells and bands of cached regions, releases and drops them, and
      counts and frees the cache's memory;
    - follow.c records the ticks of the recording regions (and checks that the phases never
      wrote into a replayed one);
    - replay.c hides confirmed regions from the phases, checks the spawn budget, and replays
      them.

    See cache.h for how the cache works.
*/

// a cell relative to an anchor (positions wrap, so the difference is always a valid offset)
static inline pos_t relative(const world_t *world, pos_t pos, pos_t anchor)
{
    return world_wrap(world, (pos_t){ pos.x - anchor.x, pos.y - anchor.y });
}


// a cell moved by dx, dy, wrapped
static inline pos_t shifted(const world_t *world, pos_t pos, int dx, int dy)
{
    return world_wrap(world, (pos_t){ pos.x + (coord_t)dx, pos.y + (coord_t)dy });
}


// orders positions by row, then by column
static inline int compare_pos(pos_t a, pos_t b)
{
    if (a.y != b.y) return a.y < b.y ? -1 : 1;
    if (a.x != b.x) return a.x < b.x ? -1 : 1;
    return 0;
}


static inline int compare_rel(const void *pa, const void *pb)
{
    const rel_cell_t *a = pa, *b = pb;
    return compare_pos(a->at, b->at);
}


// counts one event into a set of counts, as event_add() does
static inline void count_event(events_t *events, event_kind_t kind, tile_t tile)
{
    if (kind == EVENT_DESTROYED) events->destroyed[tile]++;
    if (kind == EVENT_CREATED) events->created[tile]++;
    if (kind == EVENT_SPAWN) events->spawns++;
}


// a cell placed at an anchor (the opposite of relative())
static inline pos_t placed(const world_t *world, pos_t anchor, pos_t at)
{
    return world_wrap(world, (pos_t){ anchor.x + at.x, anchor.y + at.y });
}


// ---- observe.c --------------------------------------------------------------------------------

/**
 * Adds a cell to the footprint of the current window, unless it is there already.
 * @return true on success, false if memory ran out
 */
bool add_foot(cache_t *c, pos_t pos);


// ---- entries.c --------------------------------------------------------------------------------

/**
 * What an entry holds allocated (counted against max_bytes while it has users).
 */
size_t entry_bytes(const cache_entry_t *entry);

/**
 * Frees an entry, and takes its phases out of the map of state hashes. Its number becomes free.
 */
void free_entry(cache_t *c, size_t e);

/**
 * Whether a region (given by its footprint cells) is within 2 of the border band, so it may
 * not share an entry.
 */
bool near_border(const world_t *world, const pos_t *cells, size_t count);

/**
 * Looks for a phase of an existing entry that is identical to a region given by its
 * footprint cells.
 * @param e receives the entry's number, or SIZE_MAX if no phase matches
 * @param phase receives the phase, if one matches
 * @param anchor receives the anchor the region has in that entry, if one matches
 * @return true on success, false if memory ran out
 */
bool find_match(automata_t *a, const pos_t *cells, size_t count, size_t *e, size_t *phase, pos_t *anchor);

/**
 * Caches a new confirmed region that uses an existing entry, from the given phase on.
 * @return true on success, false if memory ran out
 */
bool join_entry(automata_t *a, size_t e, size_t phase, pos_t anchor);

/**
 * Starts recording a candidate given by its footprint cells (a region without a tile is not
 * cached at all).
 * @param period the period its hash showed
 * @param shareable whether its entry may be shared (see near_border())
 * @return true on success, false if memory ran out
 */
bool start_recording(automata_t *a, size_t period, const pos_t *cells, size_t count, bool shareable);

/**
 * Records one tick of a recording region (its group of changes and events, see follow.c), and
 * confirms or drops the region after its last one.
 * @return true on success, false if memory ran out
 */
bool record_tick(automata_t *a, size_t number, const owned_t *group, size_t count);


// ---- cached.c ---------------------------------------------------------------------------------

/**
 * Maps a cached region's cells to its number and counts its band cells in the map of watched
 * band cells (map_region()), or undoes both (unmap_region()).
 * @return true on success, false if memory ran out
 */
bool map_region(cache_t *c, const world_t *world, size_t number);
void unmap_region(cache_t *c, const world_t *world, size_t number);

/**
 * The band of a set of cells (in the world, or relative to an anchor): every cell within 2
 * of one of them, but not one of them, each once. The caller frees `*band`.
 * @return true on success, false if memory ran out
 */
bool find_band(const world_t *world, const pos_t *cells, size_t count, pos_t **band, size_t *band_count);

/**
 * A free number for a new cached region.
 */
size_t free_cached_number(const cache_t *c);

/**
 * Drops a cached region: it joins the footprint with all its cells, its tiles are revealed if
 * it was hidden (replayed), and it is released.
 * @return true on success, false if memory ran out
 */
bool drop_cached(cache_t *c, world_t *world, size_t number);

/**
 * Drops every cached region within 2 cells of `pos` (in both directions).
 * @return true on success, false if memory ran out
 */
bool drop_near(cache_t *c, world_t *world, pos_t pos);


// ---- follow.c ---------------------------------------------------------------------------------

/**
 * Records the tick that just ended in every recording region, and checks that the phases
 * wrote into no replayed region (see follow.c).
 * @return true on success, false if memory ran out
 */
bool follow_cached(automata_t *a);

#endif // CACHE_PARTS_H
