#include "automata/automata.h"
#include "automata/internal/bodies.h"
#include "automata/internal/cache/cache.h"
#include "automata/internal/contests.h"
#include "automata/internal/corrosion.h"
#include "automata/internal/hmap.h"
#include "automata/internal/interact.h"
#include "automata/internal/moving.h"
#include "automata/internal/spawning.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/wishes.h"
#include "automata/internal/world.h"

/*
    automata_memory(): the bytes every part of the automata holds, part by part. Each array is
    counted by its capacity (what was allocated), not by how much of it is in use.

    TODO: every new allocation in the automata must be added here, or the count falls short;
    debug builds cannot check this (only a counting allocator could)
*/

static size_t world_memory(const world_t *w)
{
    size_t bytes = hmap_memory(&w->chunks) + w->chunks.count * sizeof(chunk_t);
    for (tile_t t = 0; t < T_COUNT; t++) bytes += hmap_memory(&w->tracked[t]);
    return bytes + w->written_cap * sizeof *w->written;
}


static size_t bodies_memory(const bodies_t *b)
{
    size_t bytes = hmap_memory(&b->index) + b->bodies_cap * sizeof *b->bodies;
    for (size_t id = 0; id < b->slots; id++) bytes += b->bodies[id].cap * sizeof(pos_t);
    return bytes + b->free_cap * sizeof *b->free_ids + b->seeds_cap * sizeof *b->seeds;
}


static size_t steps_memory(const steps_t *s)
{
    return s->cap * sizeof *s->items + s->moves_cap * sizeof *s->moves
           + hmap_memory(&s->member) + hmap_memory(&s->landing);
}


static size_t step_cache_memory(const step_cache_t *c)
{
    size_t bytes = steps_memory(&c->built) + c->start_cap * sizeof *c->start;
    for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
        bytes += hmap_memory(&c->by_mover[d]) + bodies_memory(&c->cut[d].bodies) + c->cut[d].split_cap * sizeof(bool);
    }
    return bytes;
}


static size_t wishes_memory(const wishes_t *w)
{
    return hmap_memory(&w->index) + w->pulled_cap * sizeof *w->pulled
           + w->fallbacks_cap * sizeof *w->fallbacks + w->cap * sizeof *w->items;
}


static size_t contests_memory(const contests_t *c)
{
    return c->outcomes_cap * sizeof *c->outcomes + hmap_memory(&c->owner) + c->carries_cap * sizeof *c->carries
           + hmap_memory(&c->tile_claims) + hmap_memory(&c->landing_claims) + c->claims_cap * sizeof *c->claims;
}


static size_t moving_memory(const moving_t *m)
{
    return m->group_cap * sizeof *m->group + m->late_cap * sizeof *m->late + m->lifted_cap * sizeof *m->lifted
           + hmap_memory(&m->seen) + hmap_memory(&m->near) + m->far_cap * sizeof *m->far
           + hmap_memory(&m->far_index) + m->ate_cap * sizeof *m->ate_corrosion;
}


size_t automata_memory(const automata_t *a)
{
    return sizeof *a + world_memory(&a->world) + bodies_memory(&a->bodies)
           + a->interactions.cap * sizeof *a->interactions.items + step_cache_memory(&a->steps)
           + wishes_memory(&a->wishes) + contests_memory(&a->contests) + moving_memory(&a->moving)
           + a->spawning.cap * sizeof *a->spawning.candidates + hmap_memory(&a->spawning.seen)
           + hmap_memory(&a->spawning.moved)
           + a->corrosion.cap * sizeof *a->corrosion.cells + hmap_memory(&a->corrosion.seen)
           + a->event_log.cap * sizeof *a->event_log.items + cache_memory(&a->cache);
}
