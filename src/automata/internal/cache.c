#include "automata/internal/cache.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// helpers

/*
    The longest period the cache looks for: the settings' limit, but at most a window (the
    hashes of one window are all there is to compare).
*/
static size_t period_cap(const automata_t *a)
{
    size_t cap = a->cache_setup.max_period;
    return cap < CACHE_WINDOW ? cap : CACHE_WINDOW;
}


// a cell relative to an anchor (positions wrap, so the difference is always a valid offset)
static pos_t relative(const world_t *world, pos_t pos, pos_t anchor)
{
    return world_wrap(world, (pos_t){ pos.x - anchor.x, pos.y - anchor.y });
}


// a cell moved by dx, dy, wrapped
static pos_t shifted(const world_t *world, pos_t pos, int dx, int dy)
{
    return world_wrap(world, (pos_t){ pos.x + (coord_t)dx, pos.y + (coord_t)dy });
}


// orders positions by row, then by column
static int compare_pos(pos_t a, pos_t b)
{
    if (a.y != b.y) return a.y < b.y ? -1 : 1;
    if (a.x != b.x) return a.x < b.x ? -1 : 1;
    return 0;
}


static int compare_rel(const void *pa, const void *pb)
{
    const rel_cell_t *a = pa, *b = pb;
    return compare_pos(a->at, b->at);
}


// counts one event into a set of counts, as event_add() does
static void count_event(events_t *events, event_kind_t kind, tile_t tile)
{
    if (kind == EVENT_DESTROYED) events->destroyed[tile]++;
    if (kind == EVENT_CREATED) events->created[tile]++;
    if (kind == EVENT_SPAWN) events->spawns++;
}


// a cell placed at an anchor (the opposite of relative())
static pos_t placed(const world_t *world, pos_t anchor, pos_t at)
{
    return world_wrap(world, (pos_t){ anchor.x + at.x, anchor.y + at.y });
}


/*
    Orders relative positions by row, then by column, reading them as signed offsets (an
    offset just above the anchor is -1, not the world's side - 1), so that cells near each
    other compare as they lie in the world, unless they straddle the world's seam.
*/
static int compare_signed(const world_t *world, pos_t a, pos_t b)
{
    coord_t half = (world->mask >> 1) + 1;
    int64_t ay = a.y < half ? a.y : (int64_t)a.y - world->mask - 1, by = b.y < half ? b.y : (int64_t)b.y - world->mask - 1;
    int64_t ax = a.x < half ? a.x : (int64_t)a.x - world->mask - 1, bx = b.x < half ? b.x : (int64_t)b.x - world->mask - 1;
    if (ay != by) return ay < by ? -1 : 1;
    if (ax != bx) return ax < bx ? -1 : 1;
    return 0;
}


// what an entry holds allocated (counted against max_bytes once it is confirmed)
static size_t entry_bytes(const cache_entry_t *entry)
{
    return entry->base_count * sizeof *entry->base + entry->changes_cap * sizeof *entry->changes
           + (entry->period + 1) * sizeof *entry->first
           + entry->period * (sizeof *entry->events + sizeof *entry->first_tile + sizeof *entry->state_hash)
           + (entry->cells_count + entry->band_count) * sizeof *entry->cells;
}


// whether an entry was confirmed, so everything in it is there
static bool entry_finished(const cache_entry_t *entry)
{
    return entry->state_hash != nullptr;
}


// ---------------------------------------------------------------------------------------------
// the footprint

static bool add_foot(cache_t *c, pos_t pos)
{
    if (hmap_get(&c->foot_seen, pos_key(pos), nullptr)) return true;
    pos_t *grown = reserve(c->foot, &c->foot_cap, c->foot_count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    c->foot = grown;
    c->foot[c->foot_count++] = pos;
    return hmap_put(&c->foot_seen, pos_key(pos), 0);
}


// a window's footprint starts with every tile in the world, except those of cached regions
static bool restart_foot(automata_t *a)
{
    cache_t *c = &a->cache;
    hmap_clear(&c->foot_seen);
    c->foot_count = 0;
    world_cursor_t cursor = { 0 };
    pos_t pos;
    tile_t tile;
    while (world_next(&a->world, &cursor, &pos, &tile)) {
        if (!hmap_get(&c->cached_cell, pos_key(pos), nullptr) && !add_foot(c, pos)) return false;
    }
    return true;
}


// ---------------------------------------------------------------------------------------------
// the cells and bands of cached regions

/*
    How many cells (or band cells) a cached region has, and the i-th of them in the world: a
    recording region's own, or a confirmed region's entry's, placed at its anchor.
*/
static size_t region_size(const cache_t *c, const cached_t *cached, bool band)
{
    if (cached->recording) return band ? cached->band_count : cached->count;
    const cache_entry_t *entry = &c->entries[cached->entry];
    return band ? entry->band_count : entry->cells_count;
}

static pos_t region_cell(const cache_t *c, const world_t *world, const cached_t *cached, bool band, size_t i)
{
    if (cached->recording) return band ? cached->band[i] : cached->cells[i];
    const cache_entry_t *entry = &c->entries[cached->entry];
    return placed(world, cached->anchor, band ? entry->band[i] : entry->cells[i]);
}


/*
    Maps a cached region's cells to its number, and counts its band cells in the map of
    watched band cells; or undoes both.
*/
static bool map_region(cache_t *c, const world_t *world, size_t number)
{
    const cached_t *cached = &c->cached[number];
    for (size_t i = 0; i < region_size(c, cached, false); i++) {
        if (!hmap_put(&c->cached_cell, pos_key(region_cell(c, world, cached, false, i)), number)) return false;
    }
    for (size_t i = 0; i < region_size(c, cached, true); i++) {
        uint64_t key = pos_key(region_cell(c, world, cached, true, i)), holders = 0;
        hmap_get(&c->cached_band, key, &holders);
        if (!hmap_put(&c->cached_band, key, holders + 1)) return false;
    }
    return true;
}

static void unmap_region(cache_t *c, const world_t *world, size_t number)
{
    const cached_t *cached = &c->cached[number];
    for (size_t i = 0; i < region_size(c, cached, false); i++) {
        hmap_remove(&c->cached_cell, pos_key(region_cell(c, world, cached, false, i)));
    }
    for (size_t i = 0; i < region_size(c, cached, true); i++) {
        uint64_t key = pos_key(region_cell(c, world, cached, true, i)), holders = 0;
        hmap_get(&c->cached_band, key, &holders);
        if (holders > 1) hmap_put(&c->cached_band, key, holders - 1);   // never grows the map, so never fails
        else hmap_remove(&c->cached_band, key);
    }
}


/*
    The band of a set of cells: every cell within 2 of one of them, but not one of them, each
    once. Works the same for cells in the world and for cells relative to an anchor.
*/
static bool find_band(const world_t *world, const pos_t *cells, size_t count, pos_t **band, size_t *band_count)
{
    hmap_t seen = { 0 };
    size_t cap = 0;
    bool ok = true;
    *band = nullptr;
    *band_count = 0;
    for (size_t i = 0; i < count && ok; i++) ok = hmap_put(&seen, pos_key(cells[i]), 0);
    for (size_t i = 0; i < count && ok; i++) {
        for (int dy = -2; dy <= 2 && ok; dy++) {
            for (int dx = -2; dx <= 2 && ok; dx++) {
                pos_t near = shifted(world, cells[i], dx, dy);
                if (hmap_get(&seen, pos_key(near), nullptr)) continue;
                pos_t *grown = reserve(*band, &cap, *band_count + 1, sizeof *grown);
                ok = grown != nullptr && hmap_put(&seen, pos_key(near), 0);
                if (grown != nullptr) *band = grown;
                if (ok) (*band)[(*band_count)++] = near;
            }
        }
    }
    hmap_free(&seen);
    if (!ok) {
        free(*band);
        *band = nullptr;
    }
    return ok;
}


// ---------------------------------------------------------------------------------------------
// entries

/*
    Frees an entry: its phases leave the map of state hashes (where they are there for it).
    Its number stays in the array (marked free) until a new entry takes it.
*/
static void free_entry(cache_t *c, size_t e)
{
    cache_entry_t *entry = &c->entries[e];
    if (entry_finished(entry)) {
        for (size_t k = 0; k < entry->period; k++) {
            uint64_t value;
            if (hmap_get(&c->by_state, entry->state_hash[k], &value) && value == e * CACHE_WINDOW + k) {
                hmap_remove(&c->by_state, entry->state_hash[k]);
            }
        }
    }
    free(entry->base);
    free(entry->changes);
    free(entry->first);
    free(entry->events);
    free(entry->cells);
    free(entry->band);
    free(entry->first_tile);
    free(entry->state_hash);
    *entry = (cache_entry_t){ 0 };
}


/*
    The state of an entry at one phase, relative to its anchor and sorted by position: its
    base with the changes of every tick before that phase applied (a change to the background
    empties its cell). The caller frees `*out`.
*/
static bool entry_state(const cache_entry_t *entry, size_t phase, tile_t background, rel_cell_t **out, size_t *count)
{
    hmap_t state = { 0 };
    bool ok = true;
    for (size_t i = 0; i < entry->base_count && ok; i++) ok = hmap_put(&state, pos_key(entry->base[i].at), entry->base[i].tile);
    for (size_t i = 0; i < entry->first[phase] && ok; i++) {
        const rel_cell_t *change = &entry->changes[i];
        if (change->tile == background) hmap_remove(&state, pos_key(change->at));
        else ok = hmap_put(&state, pos_key(change->at), change->tile);
    }
    *out = ok ? malloc((state.count + 1) * sizeof **out) : nullptr;
    *count = 0;
    if (*out != nullptr) {
        for (size_t slot = hmap_next(&state, 0); slot < state.cap; slot = hmap_next(&state, slot + 1)) {
            (*out)[(*count)++] = (rel_cell_t){ key_pos(state.keys[slot]), (tile_t)state.values[slot] };
        }
        if (*count > 1) qsort(*out, *count, sizeof **out, compare_rel);
    }
    hmap_free(&state);
    return *out != nullptr;
}


/*
    The first tile (in signed row order, see compare_signed()) of a state given as a map of
    relative cells, and the hash of the state relative to that tile.
*/
static void first_and_hash(const world_t *world, const hmap_t *state, pos_t *first, uint64_t *hash)
{
    *first = (pos_t){ 0 };
    *hash = 0;
    bool any = false;
    for (size_t slot = hmap_next(state, 0); slot < state->cap; slot = hmap_next(state, slot + 1)) {
        pos_t at = key_pos(state->keys[slot]);
        if (!any || compare_signed(world, at, *first) < 0) *first = at;
        any = true;
    }
    for (size_t slot = hmap_next(state, 0); slot < state->cap; slot = hmap_next(state, slot + 1)) {
        *hash ^= world_cell_hash(relative(world, key_pos(state->keys[slot]), *first), (tile_t)state->values[slot]);
    }
}


/*
    Completes a recorded entry when its region is confirmed: walks the cycle phase by phase,
    which gives every phase's first tile and state hash, and every cell the cycle holds or
    changes (its cycle cells); then finds the band of the cycle cells.
*/
static bool finish_entry(const world_t *world, cache_entry_t *entry)
{
    hmap_t state = { 0 }, cycle = { 0 };
    entry->first_tile = malloc(entry->period * sizeof *entry->first_tile);
    entry->state_hash = malloc(entry->period * sizeof *entry->state_hash);
    bool ok = entry->first_tile != nullptr && entry->state_hash != nullptr;
    for (size_t i = 0; i < entry->base_count && ok; i++) {
        ok = hmap_put(&state, pos_key(entry->base[i].at), entry->base[i].tile) && hmap_put(&cycle, pos_key(entry->base[i].at), 0);
    }
    for (size_t k = 0; k < entry->period && ok; k++) {
        first_and_hash(world, &state, &entry->first_tile[k], &entry->state_hash[k]);
        for (size_t i = entry->first[k]; i < entry->first[k + 1] && ok; i++) {
            const rel_cell_t *change = &entry->changes[i];
            if (change->tile == world->setup.background) hmap_remove(&state, pos_key(change->at));
            else ok = hmap_put(&state, pos_key(change->at), change->tile);
            ok = ok && hmap_put(&cycle, pos_key(change->at), 0);
        }
    }
    entry->cells = ok ? malloc((cycle.count + 1) * sizeof *entry->cells) : nullptr;
    ok = entry->cells != nullptr;
    for (size_t slot = hmap_next(&cycle, 0); ok && slot < cycle.cap; slot = hmap_next(&cycle, slot + 1)) {
        entry->cells[entry->cells_count++] = key_pos(cycle.keys[slot]);
    }
    hmap_free(&state);
    hmap_free(&cycle);
    return ok && find_band(world, entry->cells, entry->cells_count, &entry->band, &entry->band_count);
}


// puts every phase of a confirmed, shareable entry in the map of state hashes (unless a hash is taken)
static bool register_entry(cache_t *c, size_t e)
{
    const cache_entry_t *entry = &c->entries[e];
    if (!entry->shareable) return true;
    for (size_t k = 0; k < entry->period; k++) {
        if (hmap_get(&c->by_state, entry->state_hash[k], nullptr)) continue;
        if (!hmap_put(&c->by_state, entry->state_hash[k], e * CACHE_WINDOW + k)) return false;
    }
    return true;
}


// ---------------------------------------------------------------------------------------------
// releasing and dropping cached regions

/*
    Releases a recording or confirmed region: its cells are no longer cached. A recording
    region's entry is its own and is freed; a confirmed region's entry loses a user, and is
    freed with its last one (and then no longer counts against max_bytes). Its number stays
    in the array (marked free) until a new cached region takes it.
*/
static void release_cached(cache_t *c, const world_t *world, size_t number)
{
    cached_t *cached = &c->cached[number];
    if (!cached->live) return;
    unmap_region(c, world, number);
    cache_entry_t *entry = &c->entries[cached->entry];
    if (cached->recording) free_entry(c, cached->entry);
    else if (--entry->users == 0) {
        c->bytes -= entry_bytes(entry);
        free_entry(c, cached->entry);
    }
    free(cached->cells);
    free(cached->band);
    *cached = (cached_t){ 0 };
}


// drops a cached region from the cache: it joins the footprint with all its cells, and is released
static bool drop_cached(cache_t *c, const world_t *world, size_t number)
{
    const cached_t *cached = &c->cached[number];
    for (size_t i = 0; i < region_size(c, cached, false); i++) {
        if (!add_foot(c, region_cell(c, world, cached, false, i))) return false;
    }
    release_cached(c, world, number);
    return true;
}


// every observed region within 2 cells of `pos` (in both directions) is disturbed
static void disturb_near(cache_t *c, const world_t *world, pos_t pos)
{
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            size_t r;
            if (regions_find(&c->regions, shifted(world, pos, dx, dy), &r)) c->disturbed[r] = true;
        }
    }
}


// every cached region within 2 cells of `pos` (in both directions) is dropped
static bool drop_near(cache_t *c, const world_t *world, pos_t pos)
{
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            uint64_t number;
            if (!hmap_get(&c->cached_cell, pos_key(shifted(world, pos, dx, dy)), &number)) continue;
            if (!drop_cached(c, world, (size_t)number)) return false;
            c->dropped++;
        }
    }
    return true;
}


// ---------------------------------------------------------------------------------------------
// matching a region with the existing entries

/*
    Free numbers for a new entry and a new cached region: the first one marked free (a dropped
    one), or a new one at the end. Searching is fine here: regions start recording at most
    once per window each.
*/
static size_t free_entry_number(const cache_t *c)
{
    size_t e = 0;
    while (e < c->entries_count && c->entries[e].period != 0) e++;
    return e;
}

static size_t free_cached_number(const cache_t *c)
{
    size_t number = 0;
    while (number < c->cached_count && c->cached[number].live) number++;
    return number;
}


// whether a region is within 2 of the border band (then the border shapes it, so it may not share)
static bool near_border(const world_t *world, const pos_t *cells, size_t count)
{
    if (world->setup.border == 0) return false;
    for (size_t i = 0; i < count; i++) {
        for (int dy = -2; dy <= 2; dy++) {
            for (int dx = -2; dx <= 2; dx++) {
                if (world_in_band(world, shifted(world, cells[i], dx, dy))) return true;
            }
        }
    }
    return false;
}


/*
    The tiles of a region given by its footprint cells, relative to `anchor`, sorted by
    position. The caller frees `*out`.
*/
static bool region_state(const world_t *world, const pos_t *cells, size_t count, pos_t anchor, rel_cell_t **out, size_t *n)
{
    *out = malloc((count + 1) * sizeof **out);
    *n = 0;
    if (*out == nullptr) return false;
    for (size_t i = 0; i < count; i++) {
        tile_t tile = world_get(world, cells[i]);
        if (tile != world->setup.background) (*out)[(*n)++] = (rel_cell_t){ relative(world, cells[i], anchor), tile };
    }
    if (*n > 1) qsort(*out, *n, sizeof **out, compare_rel);
    return true;
}


// the first tile of a region in row order (as they lie in the world); false if it has none
static bool first_tile_of(const world_t *world, const pos_t *cells, size_t count, pos_t *first)
{
    bool any = false;
    for (size_t i = 0; i < count; i++) {
        if (world_get(world, cells[i]) == world->setup.background) continue;
        if (!any || compare_pos(cells[i], *first) < 0) *first = cells[i];
        any = true;
    }
    return any;
}


/*
    Looks for an existing entry with a phase identical to a region (given by its footprint
    cells): the region's state relative to its first tile is hashed, the hash names a phase
    (if any), and the region is compared in full with that phase, relative to the anchor it
    would have (its first tile minus the phase's first tile). Sets `*e` to SIZE_MAX if no
    phase matches.
*/
static bool find_match(automata_t *a, const pos_t *cells, size_t count, size_t *e, size_t *phase, pos_t *anchor)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    *e = SIZE_MAX;
    pos_t first;
    if (c->by_state.count == 0 || !first_tile_of(world, cells, count, &first)) return true;

    rel_cell_t *mine, *theirs;
    size_t n, m;
    if (!region_state(world, cells, count, first, &mine, &n)) return false;
    uint64_t hash = 0, found;
    for (size_t i = 0; i < n; i++) hash ^= world_cell_hash(mine[i].at, mine[i].tile);
    free(mine);
    if (!hmap_get(&c->by_state, hash, &found)) return true;

    size_t candidate = (size_t)(found / CACHE_WINDOW), k = (size_t)(found % CACHE_WINDOW);
    const cache_entry_t *entry = &c->entries[candidate];
    pos_t at = relative(world, first, entry->first_tile[k]);
    if (!region_state(world, cells, count, at, &mine, &n)) return false;
    if (!entry_state(entry, k, world->setup.background, &theirs, &m)) {
        free(mine);
        return false;
    }
    bool same = n == m;
    for (size_t i = 0; i < n && same; i++) same = pos_equal(mine[i].at, theirs[i].at) && mine[i].tile == theirs[i].tile;
    free(mine);
    free(theirs);
    if (same) {
        *e = candidate;
        *phase = k;
        *anchor = at;
    }
    return true;
}


// a new confirmed region that uses an existing entry, from the given phase on
static bool join_entry(automata_t *a, size_t e, size_t phase, pos_t anchor)
{
    cache_t *c = &a->cache;
    size_t number = free_cached_number(c);
    cached_t *grown = reserve(c->cached, &c->cached_cap, number + 1, sizeof *grown);
    if (grown == nullptr) return false;
    c->cached = grown;
    if (number == c->cached_count) c->cached_count++;
    c->cached[number] = (cached_t){ .entry = e, .phase = phase, .anchor = anchor, .live = true };
    c->entries[e].users++;
    c->shared++;
    return map_region(c, &a->world, number);
}


// ---------------------------------------------------------------------------------------------
// recording a candidate

/*
    Starts recording a candidate with the given footprint cells: its state now becomes the
    base of a new entry, relative to its anchor (its first tile), and its cells and band are
    mapped to its cached number, so the following ticks are recorded into the entry. A region
    without a single tile is not worth caching.
*/
static bool start_recording(automata_t *a, size_t period, const pos_t *cells, size_t count, bool shareable)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    pos_t anchor;
    if (!first_tile_of(world, cells, count, &anchor)) return true;

    size_t e = free_entry_number(c), number = free_cached_number(c);
    cache_entry_t *entries = reserve(c->entries, &c->entries_cap, e + 1, sizeof *entries);
    if (entries != nullptr) c->entries = entries;
    cached_t *cached = reserve(c->cached, &c->cached_cap, number + 1, sizeof *cached);
    if (cached != nullptr) c->cached = cached;
    cache_entry_t entry = { .period = period, .shareable = shareable };
    entry.first = calloc(period + 1, sizeof *entry.first);
    entry.events = calloc(period, sizeof *entry.events);
    pos_t *own = malloc(count * sizeof *own);
    if (entries == nullptr || cached == nullptr || entry.first == nullptr || entry.events == nullptr || own == nullptr
        || !region_state(world, cells, count, anchor, &entry.base, &entry.base_count)) {
        free(entry.first);
        free(entry.events);
        free(own);
        return false;
    }
    memcpy(own, cells, count * sizeof *own);

    if (e == c->entries_count) c->entries_count++;
    c->entries[e] = entry;
    if (number == c->cached_count) c->cached_count++;
    c->cached[number] = (cached_t){ .entry = e, .anchor = anchor, .cells = own, .count = count, .recording = true, .live = true };
    return find_band(world, own, count, &c->cached[number].band, &c->cached[number].band_count) && map_region(c, world, number);
}


/*
    After a candidate's last recorded tick: every cell it changed must hold again what the
    base holds (the background if the base has nothing there). Then the region is confirmed:
    it takes an existing entry if one has a phase identical to it (an identical region may
    have been confirmed just before), or else its own entry is completed, and kept if it fits
    within max_bytes. Either way its cells become its entry's cycle cells. If its state did
    not come back, or its entry does not fit, it is dropped.
*/
static bool confirm(automata_t *a, size_t number)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    cached_t *cached = &c->cached[number];
    size_t own = cached->entry;
    cache_entry_t *entry = &c->entries[own];
    bool back = true;
    for (size_t i = 0; i < entry->changes_count && back; i++) {
        const rel_cell_t *change = &entry->changes[i];
        const rel_cell_t *in_base = bsearch(change, entry->base, entry->base_count, sizeof *entry->base, compare_rel);
        tile_t expected = in_base != nullptr ? in_base->tile : world->setup.background;
        back = world_get(world, placed(world, cached->anchor, change->at)) == expected;
    }
    if (!back) {
        c->unconfirmed++;
        return drop_cached(c, world, number);
    }

    size_t e = SIZE_MAX, phase = 0;
    pos_t anchor = cached->anchor;
    if (entry->shareable && !find_match(a, cached->cells, cached->count, &e, &phase, &anchor)) return false;
    if (e == SIZE_MAX) {
        if (!finish_entry(world, entry)) return false;
        if (c->bytes + entry_bytes(entry) > a->cache_setup.max_bytes) {
            c->unconfirmed++;
            return drop_cached(c, world, number);
        }
        e = own;
    }

    // from its footprint to its entry's cycle cells
    unmap_region(c, world, number);
    free(cached->cells);
    free(cached->band);
    *cached = (cached_t){ .entry = e, .phase = phase, .anchor = anchor, .live = true };
    if (e != own) {
        free_entry(c, own);
        c->shared++;
    }
    else {
        c->bytes += entry_bytes(entry);
        if (!register_entry(c, e)) return false;
    }
    c->entries[e].users++;
    return map_region(c, world, number);
}


// ---------------------------------------------------------------------------------------------
// following the cached regions

// whether a confirmed region's tick did exactly what its entry predicts for its phase
static bool as_predicted(const cache_entry_t *entry, size_t phase, const owned_t *group, size_t count)
{
    const rel_cell_t *expected = &entry->changes[entry->first[phase]];
    size_t expected_count = entry->first[phase + 1] - entry->first[phase], changes = 0;
    events_t events = { 0 };
    for (size_t i = 0; i < count; i++) {
        if (group[i].event) {
            count_event(&events, group[i].kind, group[i].cell.tile);
            continue;
        }
        // the cells of one tick's changes are all different, so finding each is enough
        const rel_cell_t *found = bsearch(&group[i].cell, expected, expected_count, sizeof *expected, compare_rel);
        if (found == nullptr || found->tile != group[i].cell.tile) return false;
        changes++;
    }
    return changes == expected_count && memcmp(&events, &entry->events[phase], sizeof events) == 0;
}


/*
    One recorded tick of a candidate: its changes are appended to the entry as the changes of
    the current phase (sorted by position), with its events.
*/
static bool record_tick(automata_t *a, size_t number, const owned_t *group, size_t count)
{
    cache_t *c = &a->cache;
    cached_t *cached = &c->cached[number];
    cache_entry_t *entry = &c->entries[cached->entry];
    events_t events = { 0 };
    size_t first = entry->changes_count;
    for (size_t i = 0; i < count; i++) {
        if (group[i].event) {
            count_event(&events, group[i].kind, group[i].cell.tile);
            continue;
        }
        rel_cell_t *grown = reserve(entry->changes, &entry->changes_cap, entry->changes_count + 1, sizeof *grown);
        if (grown == nullptr) return false;
        entry->changes = grown;
        entry->changes[entry->changes_count++] = group[i].cell;
    }
    if (entry->changes_count - first > 1) qsort(&entry->changes[first], entry->changes_count - first, sizeof *entry->changes, compare_rel);
    entry->events[cached->phase] = events;
    entry->first[++cached->phase] = entry->changes_count;
    return cached->phase < entry->period || confirm(a, number);
}


// adds one change or event of a cached region to the scratch list
static bool add_owned(cache_t *c, size_t *n, owned_t owned)
{
    if (*n == c->owned_cap) {
        size_t cap = c->owned_cap;
        owned_t *grouped = reserve(c->grouped, &cap, *n + 1, sizeof *grouped);
        if (grouped == nullptr) return false;
        c->grouped = grouped;
        owned_t *grown = reserve(c->owned, &c->owned_cap, *n + 1, sizeof *grown);
        if (grown == nullptr) return false;
        c->owned = grown;
    }
    c->owned[(*n)++] = owned;
    return true;
}


/*
    The tick of every recording or confirmed region: its changes (relative to its anchor) and
    its events, grouped by cached region (counted per region first, then each one put in its
    region's group, as a counting sort does). A recording region records its group; a
    confirmed one must have done exactly what its entry predicts, and moves on to its next
    phase.
*/
static bool follow_cached(automata_t *a)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    size_t n = 0;
    for (size_t i = 0; i < c->nets_count; i++) {
        const net_t *net = &c->nets[i];
        if (net->old == net->tile || net->owner == SIZE_MAX) continue;
        pos_t at = relative(world, net->pos, c->cached[net->owner].anchor);
        owned_t change = { .owner = net->owner, .cell = { at, net->tile } };
        if (!add_owned(c, &n, change)) return false;
    }
    for (size_t i = 0; i < a->event_log.count; i++) {
        const event_t *event = &a->event_log.items[i];
        uint64_t owner;
        if (!hmap_get(&c->cached_cell, pos_key(event->pos), &owner)) continue;
        owned_t owned = { .owner = (size_t)owner, .cell = { .tile = event->tile }, .event = true, .kind = event->kind };
        if (!add_owned(c, &n, owned)) return false;
    }

    size_t *starts = reserve(c->starts, &c->starts_cap, c->cached_count + 1, sizeof *starts);
    if (starts == nullptr) return false;
    c->starts = starts;
    memset(starts, 0, (c->cached_count + 1) * sizeof *starts);
    for (size_t i = 0; i < n; i++) starts[c->owned[i].owner + 1]++;
    for (size_t number = 0; number < c->cached_count; number++) starts[number + 1] += starts[number];
    for (size_t i = 0; i < n; i++) c->grouped[starts[c->owned[i].owner]++] = c->owned[i];
    // each start was moved to the end of its group, which is where the next group starts
    for (size_t number = c->cached_count; number > 0; number--) starts[number] = starts[number - 1];
    starts[0] = 0;

    for (size_t number = 0; number < c->cached_count; number++) {
        cached_t *cached = &c->cached[number];
        const owned_t *group = &c->grouped[starts[number]];
        size_t count = starts[number + 1] - starts[number];
        if (!cached->live) continue;
        if (cached->recording) {
            if (!record_tick(a, number, group, count)) return false;
            continue;
        }
        const cache_entry_t *entry = &c->entries[cached->entry];
        bool same = as_predicted(entry, cached->phase, group, count);
        assert(same);
        if (same) {
            cached->phase = (cached->phase + 1) % entry->period;
            continue;
        }
        c->mispredicted++;
        if (!drop_cached(c, world, number)) return false;
    }
    return true;
}


// ---------------------------------------------------------------------------------------------
// the end of a window

typedef struct {
    size_t region;
    pos_t pos;
} member_t;

static int compare_members(const void *pa, const void *pb)
{
    const member_t *a = pa, *b = pb;
    if (a->region != b->region) return a->region < b->region ? -1 : 1;
    return compare_pos(a->pos, b->pos);
}


// the smallest p (at most the period cap) after which a region's hash came back, or 0
static size_t hash_period(const automata_t *a, size_t r)
{
    const uint64_t *hash = &a->cache.hashes[r * (CACHE_WINDOW + 1)];
    for (size_t p = 1; p <= period_cap(a); p++) {
        if (hash[CACHE_WINDOW] == hash[CACHE_WINDOW - p]) return p;
    }
    return 0;
}


/*
    Whether a region's band was written during the window: a cell within 2 of it, not its own,
    is in the footprint collected during the same window.
*/
static bool band_written(const cache_t *c, const world_t *world, size_t r, const pos_t *cells, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        for (int dy = -2; dy <= 2; dy++) {
            for (int dx = -2; dx <= 2; dx++) {
                pos_t near = shifted(world, cells[i], dx, dy);
                size_t owner;
                if (hmap_get(&c->foot_seen, pos_key(near), nullptr) && (!regions_find(&c->regions, near, &owner) || owner != r)) {
                    return true;
                }
            }
        }
    }
    return false;
}


/*
    Every undisturbed region whose hash came back, and whose band was not written (checked
    only then, the costliest part), is cached: at once, if an existing entry has a phase
    identical to it, or else it starts recording. A region is never cached already: the
    footprint leaves out cached regions. The cells of every region are sorted, so their order (and so everything
    recorded from them) does not depend on the history of the region map.
*/
static bool start_candidates(automata_t *a)
{
    cache_t *c = &a->cache;
    const hmap_t *map = &c->regions.region;
    member_t *members = malloc((map->count + 1) * sizeof *members);
    pos_t *cells = malloc((map->count + 1) * sizeof *cells);
    bool ok = members != nullptr && cells != nullptr;
    size_t count = 0;
    for (size_t slot = hmap_next(map, 0); ok && slot < map->cap; slot = hmap_next(map, slot + 1)) {
        members[count++] = (member_t){ (size_t)map->values[slot], key_pos(map->keys[slot]) };
    }
    if (ok && count > 1) qsort(members, count, sizeof *members, compare_members);

    for (size_t i = 0; ok && i < count;) {
        size_t r = members[i].region, n = 0;
        for (; i < count && members[i].region == r; i++) {
            cells[n++] = members[i].pos;
            assert(!hmap_get(&c->cached_cell, pos_key(members[i].pos), nullptr));
        }
        size_t period = c->disturbed[r] ? 0 : hash_period(a, r);
        if (period == 0 || band_written(c, &a->world, r, cells, n)) continue;
        bool shareable = !near_border(&a->world, cells, n);
        size_t e = SIZE_MAX, phase;
        pos_t anchor;
        if (shareable) ok = find_match(a, cells, n, &e, &phase, &anchor);
        if (ok) ok = e != SIZE_MAX ? join_entry(a, e, phase, anchor) : start_recording(a, period, cells, n, shareable);
    }
    free(members);
    free(cells);
    return ok;
}


/*
    The end of a window: the candidates among the regions observed during it start
    recording, and the window's footprint becomes the regions observed during the next
    window, from their hashes now. The candidates that were just cached are in that footprint,
    which was collected before, so their cells are taken out first, and so are their band
    cells: a candidate that took an existing entry has its cycle cells as its cells, and the
    cells it only passed through before (in its footprint, empty now) are in its band. (Nothing
    else in the footprint is near them: their bands were not written during the window.)
*/
static bool window_end(automata_t *a)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    if (!start_candidates(a)) return false;
    size_t kept = 0;
    for (size_t i = 0; i < c->foot_count; i++) {
        uint64_t key = pos_key(c->foot[i]);
        if (!hmap_get(&c->cached_cell, key, nullptr) && !hmap_get(&c->cached_band, key, nullptr)) c->foot[kept++] = c->foot[i];
    }
    c->foot_count = kept;
    if (!regions_group(&c->regions, world, c->foot, c->foot_count)) return false;

    size_t count = c->regions.count;
    if (count > c->region_cap) {
        bool *disturbed = realloc(c->disturbed, count * sizeof *disturbed);
        if (disturbed != nullptr) c->disturbed = disturbed;
        uint64_t *hashes = realloc(c->hashes, count * (CACHE_WINDOW + 1) * sizeof *hashes);
        if (hashes != nullptr) c->hashes = hashes;
        if (disturbed == nullptr || hashes == nullptr) return false;
        c->region_cap = count;
    }
    for (size_t r = 0; r < count; r++) {
        c->disturbed[r] = false;
        c->hashes[r * (CACHE_WINDOW + 1)] = 0;
    }
    for (size_t i = 0; i < c->foot_count; i++) {
        size_t r;
        regions_find(&c->regions, c->foot[i], &r);
        tile_t tile = world_get(world, c->foot[i]);
        if (tile != world->setup.background) c->hashes[r * (CACHE_WINDOW + 1)] ^= world_cell_hash(c->foot[i], tile);
    }

    c->tick = 0;
    return restart_foot(a);
}


// ---------------------------------------------------------------------------------------------
// observing one step

// the net changes of every write since the log was last observed, each with its observed and cached region
static bool collect_nets(automata_t *a)
{
    cache_t *c = &a->cache;
    size_t count;
    const write_t *log = world_written(&a->world, &count);
    hmap_clear(&c->net_index);
    c->nets_count = 0;
    for (size_t i = c->log_seen; i < count; i++) {
        uint64_t key = pos_key(log[i].pos), index;
        if (hmap_get(&c->net_index, key, &index)) {
            c->nets[index].tile = log[i].tile;
            continue;
        }
        net_t *grown = reserve(c->nets, &c->nets_cap, c->nets_count + 1, sizeof *grown);
        if (grown == nullptr) return false;
        c->nets = grown;
        size_t region = SIZE_MAX;
        uint64_t owner = SIZE_MAX;
        regions_find(&c->regions, log[i].pos, &region);
        hmap_get(&c->cached_cell, key, &owner);
        c->nets[c->nets_count] = (net_t){ .pos = log[i].pos, .old = log[i].old, .tile = log[i].tile, .region = region, .owner = (size_t)owner };
        if (!hmap_put(&c->net_index, key, c->nets_count++)) return false;
    }
    c->log_seen = count;
    return true;
}


// every observed region's hash after the tick: its hash before, with the tick's changes in it
static void update_hashes(cache_t *c, tile_t background)
{
    for (size_t r = 0; r < c->regions.count; r++) {
        c->hashes[r * (CACHE_WINDOW + 1) + c->tick + 1] = c->hashes[r * (CACHE_WINDOW + 1) + c->tick];
    }
    for (size_t i = 0; i < c->nets_count; i++) {
        const net_t *net = &c->nets[i];
        if (net->region == SIZE_MAX) continue;
        uint64_t *hash = &c->hashes[net->region * (CACHE_WINDOW + 1) + c->tick + 1];
        if (net->old != background) *hash ^= world_cell_hash(net->pos, net->old);
        if (net->tile != background) *hash ^= world_cell_hash(net->pos, net->tile);
    }
}


/*
    The steps of observing (the file overview says why):

    1. A spawn the budget refused depended on the rest of the world: the regions where it
       would have happened are disturbed or dropped. This comes first, since such a region
       did not follow its cycle in this tick.
    2. A tick's cached regions are followed, while all the others are still there: a
       confirmed region whose tick went wrong must count as mispredicted, not as dropped by
       its own wrong write.
    3. Every changed cell outside the cached regions joins the footprint (which also tells
       which observed regions had their band written, see band_written()). A change in a
       cached region's band drops the cached regions near it. An action is never part of a
       cycle, so each of its changes disturbs and drops whatever is near, inside or not.
    4. A tick moves the observed regions' hashes on, and the last tick of a window ends it.
*/
bool cache_observe(automata_t *a, bool ticked)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    if (a->cache_setup.max_period == 0 || world->setup.background != T_EMPTY) return true;
    if (!c->started) {
        // the first window starts here, with what the world holds now
        c->started = true;
        world_written(world, &c->log_seen);
        return restart_foot(a);
    }

    if (!collect_nets(a)) return false;
    if (ticked && a->spawning.refused) {
        for (size_t i = 0; i < a->spawning.count; i++) {
            pos_t cell = a->spawning.candidates[i];
            size_t r;
            uint64_t number;
            if (regions_find(&c->regions, cell, &r)) c->disturbed[r] = true;
            if (!hmap_get(&c->cached_cell, pos_key(cell), &number)) continue;
            if (!drop_cached(c, world, (size_t)number)) return false;
            c->dropped++;
        }
    }

    if (ticked && !follow_cached(a)) return false;

    for (size_t i = 0; i < c->nets_count; i++) {
        const net_t *net = &c->nets[i];
        if (net->old == net->tile) continue;
        if (!ticked) {
            disturb_near(c, world, net->pos);
            if (!drop_near(c, world, net->pos) || !add_foot(c, net->pos)) return false;
            continue;
        }
        if (net->owner != SIZE_MAX) continue;      // a dropped region's cells joined the footprint when it was dropped
        if (!add_foot(c, net->pos)) return false;
        if (hmap_get(&c->cached_band, pos_key(net->pos), nullptr) && !drop_near(c, world, net->pos)) return false;
    }

    if (!ticked) return true;
    update_hashes(c, world->setup.background);
    if (++c->tick == CACHE_WINDOW) return window_end(a);
    return true;
}


void cache_log_cleared(cache_t *cache)
{
    cache->log_seen = 0;
}


size_t cache_memory(const cache_t *c)
{
    size_t bytes = hmap_memory(&c->foot_seen) + c->foot_cap * sizeof *c->foot + hmap_memory(&c->regions.region)
                   + (c->regions.sizes_cap + c->regions.parent_cap + c->regions.number_cap) * sizeof(size_t)
                   + c->region_cap * (sizeof *c->disturbed + (CACHE_WINDOW + 1) * sizeof *c->hashes)
                   + c->nets_cap * sizeof *c->nets + hmap_memory(&c->net_index)
                   + 2 * c->owned_cap * sizeof *c->owned + c->starts_cap * sizeof *c->starts
                   + c->entries_cap * sizeof *c->entries + c->cached_cap * sizeof *c->cached + hmap_memory(&c->cached_cell)
                   + hmap_memory(&c->cached_band) + hmap_memory(&c->by_state);
    for (size_t e = 0; e < c->entries_count; e++) {
        if (c->entries[e].period > 0) bytes += entry_bytes(&c->entries[e]);
    }
    for (size_t i = 0; i < c->cached_count; i++) bytes += (c->cached[i].count + c->cached[i].band_count) * sizeof(pos_t);
    return bytes;
}


void cache_free(cache_t *c)
{
    for (size_t i = 0; i < c->cached_count; i++) {
        free(c->cached[i].cells);
        free(c->cached[i].band);
    }
    for (size_t e = 0; e < c->entries_count; e++) free_entry(c, e);
    hmap_free(&c->foot_seen);
    free(c->foot);
    regions_free(&c->regions);
    free(c->disturbed);
    free(c->hashes);
    free(c->nets);
    hmap_free(&c->net_index);
    free(c->owned);
    free(c->grouped);
    free(c->starts);
    free(c->entries);
    free(c->cached);
    hmap_free(&c->cached_cell);
    hmap_free(&c->cached_band);
    hmap_free(&c->by_state);
    *c = (cache_t){ 0 };
}
