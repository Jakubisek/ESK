#include "automata/internal/corrosion.h"
#include "automata/internal/events.h"
#include "automata/internal/lines.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"
#include "automata/internal/world.h"
#include "automata/tiles.h"

#include <stdlib.h>

// lists a cell that becomes corrosion, unless it is already listed (two corrosion tiles may reach it)
static bool add_cell(corrosion_t *c, pos_t pos)
{
    uint64_t key = pos_key(pos);
    if (hmap_get(&c->seen, key, nullptr)) return true;
    if (!hmap_put(&c->seen, key, 1)) return false;
    pos_t *grown = reserve(c->cells, &c->cap, c->count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    c->cells = grown;
    c->cells[c->count++] = pos;
    return true;
}


/*
    First every cell that becomes corrosion is listed, walking out from every corrosion tile in
    all four directions (as a warpable tile would look); nothing changes while the world is
    walked. Then all of them are converted at once.
*/
bool corrode(automata_t *a, events_t *events)
{
    corrosion_t *c = &a->corrosion;
    world_t *world = &a->world;
    hmap_clear(&c->seen);
    c->count = 0;

    size_t cursor = 0;
    pos_t pos;
    while (world_next_of(world, T_CORR, &cursor, &pos)) {
        for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
            pos_t next;
            if (!line_ahead(world, pos, d, true, &next)) continue;
            tile_t victim = world_get(world, next);
            if (victim != T_EMPTY && tile_is(victim, TAG_CORRODIBLE) && !add_cell(c, next)) return false;
        }
    }

    for (size_t i = 0; i < c->count; i++) {
        pos_t cell = c->cells[i];
        if (!event_add(&a->event_log, events, cell, EVENT_DESTROYED, world_get(world, cell))) return false;
        if (!event_add(&a->event_log, events, cell, EVENT_CREATED, T_CORR)) return false;
        if (!world_set(world, cell, T_CORR)) return false;
    }
    return true;
}


void corrosion_free(corrosion_t *corrosion)
{
    free(corrosion->cells);
    hmap_free(&corrosion->seen);
    *corrosion = (corrosion_t){ 0 };
}
