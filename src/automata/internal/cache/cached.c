#include "automata/internal/cache/parts.h"
#include "automata/internal/util.h"

#include <stdlib.h>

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
bool map_region(cache_t *c, const world_t *world, size_t number)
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


void unmap_region(cache_t *c, const world_t *world, size_t number)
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
bool find_band(const world_t *world, const pos_t *cells, size_t count, pos_t **band, size_t *band_count)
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
// releasing and dropping cached regions

/*
    A free number for a new cached region: the first one marked free (a dropped one), or a new
    one at the end. Searching is fine here: regions are cached at most once per window each.
*/
size_t free_cached_number(const cache_t *c)
{
    size_t number = 0;
    while (number < c->cached_count && c->cached[number].live) number++;
    return number;
}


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


/*
    Drops a cached region from the cache: it joins the footprint with all its cells, a hidden
    (replayed) region's tiles are revealed, so the next tick calculates them, and it is
    released.
*/
bool drop_cached(cache_t *c, world_t *world, size_t number)
{
    const cached_t *cached = &c->cached[number];
    for (size_t i = 0; i < region_size(c, cached, false); i++) {
        pos_t cell = region_cell(c, world, cached, false, i);
        if (!add_foot(c, cell) || (cached->hidden && !world_reveal(world, cell))) return false;
    }
    release_cached(c, world, number);
    return true;
}


// every cached region within 2 cells of `pos` (in both directions) is dropped
bool drop_near(cache_t *c, world_t *world, pos_t pos)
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
// memory

// replayed regions are the confirmed ones (they are replayed from the next tick on)
void cache_stats(const cache_t *c, automata_stats_t *stats)
{
    for (size_t e = 0; e < c->entries_count; e++) stats->entries += c->entries[e].period > 0;
    for (size_t i = 0; i < c->cached_count; i++) {
        const cached_t *cached = &c->cached[i];
        if (!cached->live) continue;
        if (cached->recording) {
            stats->recording++;
            continue;
        }
        stats->replayed++;
        stats->replayed_tiles += c->entries[cached->entry].base_count;
    }
    stats->dropped = c->dropped;
    stats->cache_memory = cache_memory(c);
}


size_t cache_memory(const cache_t *c)
{
    size_t bytes = hmap_memory(&c->foot_seen) + c->foot_cap * sizeof *c->foot + hmap_memory(&c->regions.region)
                   + (c->regions.sizes_cap + c->regions.parent_cap + c->regions.number_cap) * sizeof(size_t)
                   + c->region_cap * (sizeof *c->disturbed + (CACHE_WINDOW + 1) * sizeof *c->hashes)
                   + c->nets_cap * sizeof *c->nets + hmap_memory(&c->net_index)
                   + 2 * c->owned_cap * sizeof *c->owned + c->starts_cap * sizeof *c->starts
                   + c->scratch_cap * sizeof *c->scratch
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
    free(c->scratch);
    free(c->entries);
    free(c->cached);
    hmap_free(&c->cached_cell);
    hmap_free(&c->cached_band);
    hmap_free(&c->by_state);
    *c = (cache_t){ 0 };
}
