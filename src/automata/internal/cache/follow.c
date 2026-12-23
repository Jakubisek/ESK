#include "automata/internal/cache/parts.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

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
bool follow_cached(automata_t *a)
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
