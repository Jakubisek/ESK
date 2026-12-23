#ifndef EVENTS_H
#define EVENTS_H

#include "automata/automata.h"

/**
    @file
    Events with their places. A step reports its events as counts (events_t); the automata also
    keeps where each one happened, for this step only, so that the events of one part of the
    world can be told apart from the rest (a cached region must repeat its own events).

    Every phase that destroys, creates or spawns goes through event_add(), which keeps the
    counts and the log in step.
*/

/**
    What happened in one event.
*/
typedef enum : uint8_t {
    EVENT_DESTROYED,    ///< a tile was destroyed (destroyed[tile])
    EVENT_CREATED,      ///< a tile was created (created[tile])
    EVENT_SPAWN,        ///< a generator spawned (spawns; the matter it made is its own CREATED event)
} event_kind_t;

/**
    One event, with its place.
*/
typedef struct {
    pos_t pos;              ///< where it happened
    tile_t tile;            ///< the tile destroyed or created (unused for a spawn)
    event_kind_t kind;      ///< what happened
} event_t;

/**
    The events of the current step, with their places.
*/
typedef struct {
    event_t *items;
    size_t count;
    size_t cap;
} event_log_t;


/**
 * Counts one event and logs where it happened.
 *
 * @param log the step's log of events
 * @param events the step's counts
 * @param pos where it happened
 * @param kind what happened
 * @param tile the tile destroyed or created (ignored for a spawn)
 * @return true on success, false if memory ran out
 */
bool event_add(event_log_t *log, events_t *events, pos_t pos, event_kind_t kind, tile_t tile);


/**
 * Releases the memory of the log, which is left empty.
 *
 * @param log the log
 */
void event_log_free(event_log_t *log);

#endif // EVENTS_H
