#include "automata/internal/cache/parts.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"

#include <assert.h>
#include <stdlib.h>

// ---------------------------------------------------------------------------------------------
// hiding confirmed regions

// whether replay has anything to do: caching is on and some region is confirmed
static bool replaying(const automata_t *a)
{
    return a->cache.started && a->cache.cached_count > 0;
}


/*
    A confirmed region's cells in the world, into the cache's scratch list of cells (for
    bodies_forget(), which takes a list).
*/
static bool placed_cells(cache_t *c, const world_t *world, const cached_t *cached, size_t *count)
{
    const cache_entry_t *entry = &c->entries[cached->entry];
    pos_t *grown = reserve(c->scratch, &c->scratch_cap, entry->cells_count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    c->scratch = grown;
    for (size_t i = 0; i < entry->cells_count; i++) c->scratch[i] = placed(world, cached->anchor, entry->cells[i]);
    *count = entry->cells_count;
    return true;
}


/*
    Every confirmed region that is not hidden yet is hidden now: its tiles leave the tracked
    sets, and its bodies are forgotten. A region is confirmed by cache_observe() at the end of
    a tick, and hidden here at the start of the next one, after find_bodies(): until then the
    log of written cells held the writes of its last calculated tick, and the bodies' update
    from the log would have filled its bodies again.
*/
bool cache_hide(automata_t *a)
{
    if (!replaying(a)) return true;
    cache_t *c = &a->cache;
    for (size_t number = 0; number < c->cached_count; number++) {
        cached_t *cached = &c->cached[number];
        if (!cached->live || cached->recording || cached->hidden) continue;
        size_t count;
        if (!placed_cells(c, &a->world, cached, &count)) return false;
        for (size_t i = 0; i < count; i++) world_hide(&a->world, c->scratch[i]);
        if (!bodies_forget(&a->bodies, c->scratch, count)) return false;
        cached->hidden = true;
    }
    return true;
}


// ---------------------------------------------------------------------------------------------
// the spawn budget

/*
    The replayed spawns of this tick are known exactly (each region's phase has its count);
    the phases' spawns only after moving (a candidate refilled by a landing tile does not
    spawn), so their candidates stand in for them, which can only be more. When the two may
    not fit together, the replayed regions that spawn in this tick are dropped, and the
    phases decide for every spawn by the usual rule. This may drop a region that would have
    fitted, which only costs speed: a calculated region does exactly what a replayed one does.
*/
bool cache_budget(automata_t *a, uint64_t max_spawns, bool *again)
{
    *again = false;
    if (!replaying(a)) return true;
    cache_t *c = &a->cache;
    uint64_t replayed = 0;
    for (size_t number = 0; number < c->cached_count; number++) {
        const cached_t *cached = &c->cached[number];
        if (cached->live && !cached->recording) replayed += c->entries[cached->entry].events[cached->phase].spawns;
    }
    if (replayed == 0 || (replayed <= max_spawns && a->spawning.count <= max_spawns - replayed)) return true;

    for (size_t number = 0; number < c->cached_count; number++) {
        const cached_t *cached = &c->cached[number];
        if (!cached->live || cached->recording || c->entries[cached->entry].events[cached->phase].spawns == 0) continue;
        if (!drop_cached(c, &a->world, number)) return false;
        c->dropped++;
    }
    *again = true;
    return true;
}


// ---------------------------------------------------------------------------------------------
// replaying

// adds one set of counts to another
static void add_events(events_t *to, const events_t *from)
{
    for (tile_t t = 0; t < T_COUNT; t++) {
        to->created[t] += from->created[t];
        to->destroyed[t] += from->destroyed[t];
    }
    to->spawns += from->spawns;
}


/*
    Every replayed region does its phase's tick: the changes are written hidden, into cells
    that are all hidden already (its cycle cells), so its tiles stay out of the tracked sets.
    Replayed regions never touch each other or the phases' tiles, so the order does not matter.
*/
bool cache_replay(automata_t *a, events_t *events)
{
    if (!replaying(a)) return true;
    cache_t *c = &a->cache;
    for (size_t number = 0; number < c->cached_count; number++) {
        cached_t *cached = &c->cached[number];
        if (!cached->live || cached->recording) continue;
        assert(cached->hidden);
        const cache_entry_t *entry = &c->entries[cached->entry];
        size_t k = cached->phase;
        for (size_t i = entry->first[k]; i < entry->first[k + 1]; i++) {
            if (!world_set_hidden(&a->world, placed(&a->world, cached->anchor, entry->changes[i].at), entry->changes[i].tile)) {
                return false;
            }
        }
        add_events(events, &entry->events[k]);
        cached->phase = (k + 1) % entry->period;
    }
    return true;
}
