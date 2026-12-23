#include "automata/internal/cache/parts.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"

#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// entries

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
size_t entry_bytes(const cache_entry_t *entry)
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


/*
    Frees an entry: its phases leave the map of state hashes (where they are there for it).
    Its number stays in the array (marked free) until a new entry takes it.
*/
void free_entry(cache_t *c, size_t e)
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
    A free number for a new entry: the first one marked free (a dropped one), or a new one at
    the end. Searching is fine here: regions start recording at most once per window each.
*/
static size_t free_entry_number(const cache_t *c)
{
    size_t e = 0;
    while (e < c->entries_count && c->entries[e].period != 0) e++;
    return e;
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


// ---------------------------------------------------------------------------------------------
// completing a recorded entry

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
// matching a region with the existing entries

// whether a region is within 2 of the border band (then the border shapes it, so it may not share)
bool near_border(const world_t *world, const pos_t *cells, size_t count)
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
bool find_match(automata_t *a, const pos_t *cells, size_t count, size_t *e, size_t *phase, pos_t *anchor)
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
bool join_entry(automata_t *a, size_t e, size_t phase, pos_t anchor)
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
bool start_recording(automata_t *a, size_t period, const pos_t *cells, size_t count, bool shareable)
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


/*
    One recorded tick of a candidate: its changes are appended to the entry as the changes of
    the current phase (sorted by position), with its events.
*/
bool record_tick(automata_t *a, size_t number, const owned_t *group, size_t count)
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
