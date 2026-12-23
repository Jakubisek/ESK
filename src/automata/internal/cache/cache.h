#ifndef CACHE_H
#define CACHE_H

#include "automata/automata.h"
#include "automata/internal/events.h"
#include "automata/internal/hmap.h"
#include "automata/internal/cache/regions.h"
#include "automata/internal/world.h"

/**
    @file
    The cache of periodic regions (see regions.h for what a region is, and cache_setup_t for
    the engine's limits). The automata watches the world in windows of CACHE_WINDOW ticks:

    - During a window it collects the footprint: every tile at the window's start and every
      cell written during the window, except the cells of cached regions (they are cached
      already, and their bands are empty, so nothing near them is in the footprint either).
      A cached region that is dropped joins the footprint with all its cells. At the window's
      end the footprint is grouped into regions.
    - During the next window, these regions are observed: each one's hash is followed tick
      by tick. A region is disturbed when a cell of its band (the cells within 2 of it that
      are not its own) is written, when an action writes near it, or when the spawn budget
      refuses a spawn inside it. A disturbed region is never cached. (Its band was empty at
      the window's start, since every tile was then in the footprint, so its band was written
      exactly if the next footprint has a cell there.)
    - At that window's end, an undisturbed region whose hash came back after p ticks (p at
      most max_period) is a candidate: its state now is probably its state p ticks ago. It
      starts recording: its state now becomes the base of a new cache entry, and its next p
      ticks are recorded (per tick its changes and its events). After them, every cell it
      changed must hold what the base holds. Then the region is confirmed periodic: its state
      came back exactly, and a region's tick depends only on the region while its band is
      empty, so it repeats those p ticks for as long as its band stays empty.

    A confirmed region's cells are no longer its footprint but its cycle cells: every cell it
    holds or changes during its cycle. (Its footprint may hold cells it only passed through
    before it settled into its cycle; they are empty and stay empty.) Its band is then every
    cell within 2 of its cycle cells.

    Sharing: everything in an entry is relative to an anchor, and a region's future depends
    only on its state (taken relative to any of its cells), so identical regions can share one
    entry, even at different points of the cycle. Every phase of an entry has a hash of its
    state, taken relative to that phase's first tile in row order (which is not always the
    anchor, since a tile may leave the first row during the cycle), and the offset of that
    first tile from the anchor. A region whose state hashes to the same value, relative to its
    own first tile, is compared with that phase in full; if they are equal, the region uses the
    entry from that phase on, with its anchor where it puts the phase's first tile on its own.
    A candidate is matched this way before it records (and then needs no recording), and again
    when it is confirmed (identical regions often start recording at the same time). Regions
    within 2 of the border band never share: the border shapes them, but is not in their state.
    (Regions across the world's seam may not find their twins, since their first tile in row
    order is elsewhere; that only costs a missed share.)

    Replay: a confirmed region is no longer calculated. From the next tick on, its tiles are
    hidden from the phases (they leave the world's tracked sets, from which every phase
    starts, and their bodies are forgotten), and each tick writes its phase's changes instead
    (hidden too) and adds its phase's events. This is exact because nothing crosses an empty
    band in one tick: every tile the phases calculate is at least 3 cells from a replayed
    region's cycle cells, which no force, row, bond, warp corridor or motion reaches, so the
    phases calculate the same for their tiles whether the replayed tiles are there or not,
    and the other way round. The only thing a replayed region shares with the rest is the
    spawn budget (see cache_budget()).

    Like an observed region, a recording or confirmed region is dropped when its band is
    written, when an action writes near it, when the budget refuses a spawn in it, or when the
    player holds one of its tiles; but at once, so its band is watched every tick (a map of
    every cached region's band cells, so a write elsewhere costs one lookup). A dropped
    replayed region's tiles are revealed again, so the next tick calculates them. That tick
    was right to be replayed: an intruder in the band only reaches the region a tick later.
    The honest phases never write into a replayed region's cells (they would have written its
    band first); debug builds assert it, and release builds drop such a region.

    Worlds with a matter background are never cached: untouched matter is not an empty band.

    The code is split by task across src/automata/internal/cache (parts.h lists the files);
    this header is what the rest of the automata uses.

*/

/// the ticks of one window (see the file overview)
constexpr unsigned CACHE_WINDOW = 64;

/**
    One cell relative to an anchor.
*/
typedef struct {
    pos_t at;           ///< the cell's offset from the anchor (wrapping, like any position)
    tile_t tile;        ///< what it holds, or what it becomes in a change (the background: emptied)
} rel_cell_t;

/**
    One recorded cycle of a periodic region, relative to its anchor. Phase k is the state k
    ticks after the state in `base`; the tick from phase k to the next one changes the cells
    changes[first[k]] to changes[first[k + 1] - 1], sorted by position, and has the events
    events[k]. While it is recorded, only `base`, `changes`, `first` and `events` are filled
    (up to the phases recorded so far); the rest is added when it is confirmed.
*/
typedef struct {
    size_t period;          ///< ticks in the cycle (0: the entry's number is free)
    rel_cell_t *base;       ///< the state at phase 0, sorted by position
    size_t base_count;
    rel_cell_t *changes;    ///< the changes of every tick of the cycle, tick after tick
    size_t changes_count;
    size_t changes_cap;
    size_t *first;          ///< per phase, where its changes start (period + 1 of them)
    events_t *events;       ///< per phase, the events of its tick
    pos_t *cells;           ///< the cycle cells
    size_t cells_count;
    pos_t *band;            ///< the band: every cell within 2 of a cycle cell, but not one
    size_t band_count;
    pos_t *first_tile;      ///< per phase, the offset of its first tile in row order
    uint64_t *state_hash;   ///< per phase, the hash of its state relative to its first tile
    bool shareable;         ///< other regions may use it (it is not near the border band)
    size_t users;           ///< how many confirmed regions use it (a recording region owns its entry alone)
} cache_entry_t;

/**
    One recording or confirmed region: which entry describes it, and where in its cycle it is.
    A confirmed region's cells and band are its entry's, placed at its anchor; a recording
    region has its own (its footprint, and the band of its footprint).
*/
typedef struct {
    size_t entry;           ///< its entry's number
    size_t phase;           ///< the phase it is in now (while recording: the ticks recorded)
    pos_t anchor;           ///< where its anchor is in the world
    pos_t *cells;           ///< while recording: its footprint
    size_t count;
    pos_t *band;            ///< while recording: the cells within 2 of its footprint, but not in it
    size_t band_count;
    bool recording;         ///< its entry is still being recorded
    bool hidden;            ///< confirmed, and its tiles are hidden from the phases (see cache_hide())
    bool live;              ///< false once dropped (the number is free)
} cached_t;

/**
    The net change of one cell during one step (several writes of a cell make one change,
    from what it held before the step to what it holds after).
*/
typedef struct {
    pos_t pos;
    tile_t old;
    tile_t tile;
    size_t region;          ///< the observed region it lies in, or SIZE_MAX
    size_t owner;           ///< the cached region it lies in when the step ends, or SIZE_MAX
} net_t;

/**
    A change or an event of a cached region in one tick, for grouping them by region.
*/
typedef struct {
    size_t owner;           ///< the cached region's number
    rel_cell_t cell;        ///< the cell relative to the anchor, and its new tile (an event: its tile)
    bool event;             ///< an event, not a change
    event_kind_t kind;      ///< what happened, for an event
} owned_t;

/**
    The cache, and everything it needs to find periodic regions.
*/
typedef struct {
    bool started;               ///< the first window has started
    unsigned tick;              ///< ticks into the current window
    size_t log_seen;            ///< how much of the log of written cells was observed already
    // ---- the window being collected ----
    hmap_t foot_seen;           ///< the footprint so far, each cell once
    pos_t *foot;
    size_t foot_count;
    size_t foot_cap;
    // ---- the regions of the previous window, observed during this one ----
    regions_t regions;
    bool *disturbed;            ///< per region
    uint64_t *hashes;           ///< per region, CACHE_WINDOW + 1 hashes: at the window's start and after each tick
    size_t region_cap;
    // ---- scratch for observing one step ----
    net_t *nets;                ///< the step's net changes
    size_t nets_count;
    size_t nets_cap;
    hmap_t net_index;           ///< a cell -> its net change
    owned_t *owned;             ///< the changes and events of the cached regions, as found
    owned_t *grouped;           ///< the same, grouped by cached region (in the order of their numbers)
    size_t owned_cap;           ///< the capacity of both
    size_t *starts;             ///< per cached region (and one more), where its group starts
    size_t starts_cap;
    pos_t *scratch;             ///< a confirmed region's cells in the world, for hiding it
    size_t scratch_cap;
    // ---- the cache itself ----
    cache_entry_t *entries;
    size_t entries_count;
    size_t entries_cap;
    cached_t *cached;
    size_t cached_count;
    size_t cached_cap;
    hmap_t cached_cell;         ///< every cell of a live cached region -> the cached region's number
    hmap_t cached_band;         ///< every band cell of a live cached region -> how many such bands hold it
    hmap_t by_state;            ///< a phase's state hash -> its entry * CACHE_WINDOW + the phase (shareable entries only)
    size_t bytes;               ///< what the confirmed regions' entries hold, against max_bytes
    // ---- statistics, for the bench and the tests ----
    uint64_t dropped;           ///< recording or confirmed regions dropped because something reached them
    uint64_t unconfirmed;       ///< recorded regions whose state did not come back, or that did not fit max_bytes
    uint64_t overwritten;       ///< replayed regions the phases wrote into (never in a correct automata)
    uint64_t shared;            ///< regions that took an existing entry instead of keeping their own
} cache_t;


/**
 * Observes what the step that just ended did: collects the footprint, follows the observed,
 * recording and confirmed regions, and at a window's end starts recording the candidates and
 * groups the next regions. Does nothing when the settings turn caching off or the background
 * is matter.
 *
 * @param a the automata, right after a successful step
 * @param ticked whether the step was a tick (false: an action, which is never part of a cycle)
 * @return true on success, false if memory ran out
 */
bool cache_observe(automata_t *a, bool ticked);


/**
 * Hides the regions confirmed since the last tick from the phases of this one: their tiles
 * leave the world's tracked sets (world_hide()) and their bodies are forgotten
 * (bodies_forget()), so the phases never see them, and replay moves them instead. Called
 * right after find_bodies(), which has just consumed the log of written cells: the log still
 * held the writes of the regions' last calculated tick, and an update from it would have
 * filled their bodies again.
 *
 * @param a the automata
 * @return true on success, false if memory ran out
 */
bool cache_hide(automata_t *a);


/**
 * Checks the spawn budget before anything moves: the spawns the replayed regions will make in
 * this tick, and the spawns the phases may make (their candidates, an upper bound), must fit
 * within it together. If they may not, every replayed region that spawns in this tick is
 * dropped (its tiles are revealed), so the phases calculate it and the budget is applied to
 * all of them by the usual rule; the phases from find_bodies() to find_spawns() must then run
 * again.
 *
 * @param a the automata, with this tick's spawn candidates found (find_spawns())
 * @param max_spawns the tick's budget
 * @param again receives whether the phases must run again
 * @return true on success, false if memory ran out
 */
bool cache_budget(automata_t *a, uint64_t max_spawns, bool *again);


/**
 * Replays this tick of every replayed region: writes its phase's changes (hidden, see
 * world_set_hidden()), adds its phase's events to the tick's events, and moves it on to its
 * next phase. Replayed events are counted, but not logged with their places.
 *
 * @param a the automata, after the phases changed the world (corrode())
 * @param events the tick's events
 * @return true on success, false if memory ran out
 */
bool cache_replay(automata_t *a, events_t *events);


/**
 * Notes that the log of written cells was just cleared (by find_bodies(), at the start of a
 * tick, once everything in it was observed).
 *
 * @param cache the cache
 */
void cache_log_cleared(cache_t *cache);


/**
 * Fills in the cache's part of automata_stats().
 *
 * @param cache the cache
 * @param stats the statistics
 */
void cache_stats(const cache_t *cache, automata_stats_t *stats);


/**
 * How many bytes the cache holds allocated (for automata_memory()).
 *
 * @param cache the cache
 * @return the bytes
 */
size_t cache_memory(const cache_t *cache);


/**
 * Releases the memory of the cache, which is left empty.
 *
 * @param cache the cache
 */
void cache_free(cache_t *cache);

#endif // CACHE_H
