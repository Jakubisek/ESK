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


// what a confirmed region holds allocated, its entry included (counted against max_bytes)
static size_t held_bytes(const cached_t *cached, const cache_entry_t *entry)
{
    return (cached->count + cached->band_count) * sizeof *cached->cells + entry->base_count * sizeof *entry->base
           + entry->changes_cap * sizeof *entry->changes + (entry->period + 1) * sizeof *entry->first
           + entry->period * sizeof *entry->events;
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
// disturbing observed regions, dropping cached ones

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


/*
    Releases a recording or confirmed region: its cells are no longer cached, and its entry is
    freed. Its number and its entry's number stay in their arrays (marked free) until new
    ones take them.
*/
static void release_cached(cache_t *c, size_t number)
{
    cached_t *cached = &c->cached[number];
    if (!cached->live) return;
    cache_entry_t *entry = &c->entries[cached->entry];
    if (!cached->recording) c->bytes -= held_bytes(cached, entry);
    for (size_t i = 0; i < cached->count; i++) hmap_remove(&c->cached_cell, pos_key(cached->cells[i]));
    for (size_t i = 0; i < cached->band_count; i++) {
        uint64_t key = pos_key(cached->band[i]), holders = 0;
        hmap_get(&c->cached_band, key, &holders);
        if (holders > 1) hmap_put(&c->cached_band, key, holders - 1);   // never grows the map, so never fails
        else hmap_remove(&c->cached_band, key);
    }
    free(cached->cells);
    free(cached->band);
    *cached = (cached_t){ 0 };
    free(entry->base);
    free(entry->changes);
    free(entry->first);
    free(entry->events);
    *entry = (cache_entry_t){ 0 };
}


// drops a cached region from the cache: it joins the footprint with all its cells, and is released
static bool drop_cached(cache_t *c, size_t number)
{
    const cached_t *cached = &c->cached[number];
    for (size_t i = 0; i < cached->count; i++) {
        if (!add_foot(c, cached->cells[i])) return false;
    }
    release_cached(c, number);
    return true;
}


// every cached region within 2 cells of `pos` (in both directions) is dropped
static bool drop_near(cache_t *c, const world_t *world, pos_t pos)
{
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            uint64_t number;
            if (!hmap_get(&c->cached_cell, pos_key(shifted(world, pos, dx, dy)), &number)) continue;
            if (!drop_cached(c, (size_t)number)) return false;
            c->dropped++;
        }
    }
    return true;
}


// ---------------------------------------------------------------------------------------------
// recording a candidate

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


/*
    Finds the band of a new cached region (every cell within 2 of its footprint that is not
    in it, each once) and adds it to the map of watched band cells. The region's own cells
    must be in the map of cached cells already.
*/
static bool add_band(cache_t *c, const world_t *world, size_t number)
{
    cached_t *cached = &c->cached[number];
    hmap_t seen = { 0 };
    size_t cap = 0;
    bool ok = true;
    for (size_t i = 0; i < cached->count && ok; i++) {
        for (int dy = -2; dy <= 2 && ok; dy++) {
            for (int dx = -2; dx <= 2 && ok; dx++) {
                pos_t near = shifted(world, cached->cells[i], dx, dy);
                uint64_t key = pos_key(near), owner, holders = 0;
                if ((hmap_get(&c->cached_cell, key, &owner) && owner == number) || hmap_get(&seen, key, nullptr)) continue;
                pos_t *grown = reserve(cached->band, &cap, cached->band_count + 1, sizeof *grown);
                ok = grown != nullptr && hmap_put(&seen, key, 0);
                if (!ok) break;
                cached->band = grown;
                cached->band[cached->band_count++] = near;
                hmap_get(&c->cached_band, key, &holders);
                ok = hmap_put(&c->cached_band, key, holders + 1);
            }
        }
    }
    hmap_free(&seen);
    return ok;
}


/*
    Starts recording a candidate with the given footprint cells: its state now becomes the
    base of a new entry, relative to its anchor, and its cells are mapped to its cached number,
    so the following ticks are recorded into the entry. A region without a single tile is not
    worth caching.
*/
static bool start_recording(automata_t *a, size_t period, const pos_t *cells, size_t count)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    tile_t background = world->setup.background;

    // the anchor is the first tile in row order
    size_t tiles = 0;
    pos_t anchor = { 0 };
    for (size_t i = 0; i < count; i++) {
        if (world_get(world, cells[i]) == background) continue;
        if (tiles == 0 || compare_pos(cells[i], anchor) < 0) anchor = cells[i];
        tiles++;
    }
    if (tiles == 0) return true;

    size_t e = free_entry_number(c), number = free_cached_number(c);
    cache_entry_t *entries = reserve(c->entries, &c->entries_cap, e + 1, sizeof *entries);
    if (entries != nullptr) c->entries = entries;
    cached_t *cached = reserve(c->cached, &c->cached_cap, number + 1, sizeof *cached);
    if (cached != nullptr) c->cached = cached;
    cache_entry_t entry = { .period = period };
    entry.base = malloc(tiles * sizeof *entry.base);
    entry.first = calloc(period + 1, sizeof *entry.first);
    entry.events = calloc(period, sizeof *entry.events);
    pos_t *own = malloc(count * sizeof *own);
    if (entries == nullptr || cached == nullptr || entry.base == nullptr || entry.first == nullptr
        || entry.events == nullptr || own == nullptr) {
        free(entry.base);
        free(entry.first);
        free(entry.events);
        free(own);
        return false;
    }

    for (size_t i = 0; i < count; i++) {
        tile_t tile = world_get(world, cells[i]);
        if (tile != background) entry.base[entry.base_count++] = (rel_cell_t){ relative(world, cells[i], anchor), tile };
    }
    if (entry.base_count > 1) qsort(entry.base, entry.base_count, sizeof *entry.base, compare_rel);
    memcpy(own, cells, count * sizeof *own);

    if (e == c->entries_count) c->entries_count++;
    c->entries[e] = entry;
    if (number == c->cached_count) c->cached_count++;
    c->cached[number] = (cached_t){ .entry = e, .anchor = anchor, .cells = own, .count = count, .recording = true, .live = true };
    for (size_t i = 0; i < count; i++) {
        if (!hmap_put(&c->cached_cell, pos_key(cells[i]), number)) return false;
    }
    return add_band(c, world, number);
}


/*
    After a candidate's last recorded tick: every cell it changed must hold again what the
    base holds (the background if the base has nothing there), and the entry must fit within
    max_bytes. Then the region is confirmed; otherwise it is dropped.
*/
static bool confirm(automata_t *a, size_t number)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    cached_t *cached = &c->cached[number];
    const cache_entry_t *entry = &c->entries[cached->entry];
    bool back = true;
    for (size_t i = 0; i < entry->changes_count && back; i++) {
        const rel_cell_t *change = &entry->changes[i];
        const rel_cell_t *in_base = bsearch(change, entry->base, entry->base_count, sizeof *entry->base, compare_rel);
        tile_t expected = in_base != nullptr ? in_base->tile : world->setup.background;
        pos_t cell = world_wrap(world, (pos_t){ cached->anchor.x + change->at.x, cached->anchor.y + change->at.y });
        back = world_get(world, cell) == expected;
    }
    size_t bytes = held_bytes(cached, entry);
    if (!back || c->bytes + bytes > a->cache_setup.max_bytes) {
        c->unconfirmed++;
        return drop_cached(c, number);
    }
    cached->recording = false;
    cached->phase = 0;
    c->bytes += bytes;
    return true;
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
        if (!drop_cached(c, number)) return false;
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
    Every undisturbed region whose hash came back starts recording (only then is its band
    checked, the costliest part). A region is never cached already: the footprint leaves out
    cached regions. The cells of every region are sorted, so their order (and so everything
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
        if (period > 0 && !band_written(c, &a->world, r, cells, n)) ok = start_recording(a, period, cells, n);
    }
    free(members);
    free(cells);
    return ok;
}


/*
    The end of a window: the candidates among the regions observed during it start
    recording, and the window's footprint becomes the regions observed during the next
    window, from their hashes now. The candidates that just started recording are in that
    footprint, which was collected before, so their cells are taken out first. (Nothing else
    in it is near them: their bands were not written during the window.)
*/
static bool window_end(automata_t *a)
{
    cache_t *c = &a->cache;
    const world_t *world = &a->world;
    if (!start_candidates(a)) return false;
    size_t kept = 0;
    for (size_t i = 0; i < c->foot_count; i++) {
        if (!hmap_get(&c->cached_cell, pos_key(c->foot[i]), nullptr)) c->foot[kept++] = c->foot[i];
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
            if (!drop_cached(c, (size_t)number)) return false;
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
                   + hmap_memory(&c->cached_band);
    for (size_t i = 0; i < c->cached_count; i++) {
        if (c->cached[i].live) bytes += held_bytes(&c->cached[i], &c->entries[c->cached[i].entry]);
    }
    return bytes;
}


void cache_free(cache_t *c)
{
    for (size_t i = 0; i < c->cached_count; i++) release_cached(c, i);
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
    *c = (cache_t){ 0 };
}
