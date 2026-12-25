#include "automata/internal/cache/parts.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"

#include <assert.h>
#include <stdlib.h>

// ---------------------------------------------------------------------------------------------
// the footprint

/*
    The longest period the cache looks for: the settings' limit, but at most a window (the
    hashes of one window are all there is to compare).
*/
static size_t period_cap(const automata_t *a)
{
    size_t cap = a->cache_setup.max_period;
    return cap < CACHE_WINDOW ? cap : CACHE_WINDOW;
}


bool add_foot(cache_t *c, pos_t pos)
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
// observed regions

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


// ---------------------------------------------------------------------------------------------
// the end of a window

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
        size_t r = 0;               // always found: the start only quiets the compiler (link-time optimized)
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
    2. A tick's recording regions record it, while all the others are still there: a
       replayed region the phases wrote into (never in a correct automata) must count as
       overwritten, not as dropped by that write.
    3. Every changed cell outside the cached regions joins the footprint (which also tells
       which observed regions had their band written, see band_written()). A change in a
       cached region's band drops the cached regions near it. An action is never part of a
       cycle, so each of its changes disturbs and drops whatever is near, inside or not.
    4. A tick moves the observed regions' hashes on, and the last tick of a window ends it.
    5. A region that holds the tile the player grabs is dropped (after every step, so also a
       region that started recording just now). A grab changes no cell, so an action that
       grabs does not show in the cells; but the grab ends when its tile moves, which only a
       calculated tick can tell. An action that changes nothing else leaves the regions as
       they were: to them the player is just a tile that stays where it is.
*/
bool cache_observe(automata_t *a, bool ticked)
{
    cache_t *c = &a->cache;
    world_t *world = &a->world;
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

    if (ticked) {
        update_hashes(c, world->setup.background);
        if (++c->tick == CACHE_WINDOW && !window_end(a)) return false;
    }

    uint64_t number;
    if (!a->grabbing || !hmap_get(&c->cached_cell, pos_key(a->grab), &number)) return true;
    c->dropped++;
    return drop_cached(c, world, (size_t)number);
}


void cache_log_cleared(cache_t *cache)
{
    cache->log_seen = 0;
}
