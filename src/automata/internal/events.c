#include "automata/internal/events.h"
#include "automata/internal/util.h"

#include <stdlib.h>

bool event_add(event_log_t *log, events_t *events, pos_t pos, event_kind_t kind, tile_t tile)
{
    event_t *grown = reserve(log->items, &log->cap, log->count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    log->items = grown;
    log->items[log->count++] = (event_t){ .pos = pos, .tile = tile, .kind = kind };
    switch (kind) {
        case EVENT_DESTROYED: events->destroyed[tile]++; break;
        case EVENT_CREATED: events->created[tile]++; break;
        case EVENT_SPAWN: events->spawns++; break;
    }
    return true;
}


void event_log_free(event_log_t *log)
{
    free(log->items);
    *log = (event_log_t){ 0 };
}
