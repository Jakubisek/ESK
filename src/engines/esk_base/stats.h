#ifndef STATS_H
#define STATS_H

#include "automata/automata.h"
#include "engines/common/game.h"
#include "render/status.h"

/**
    @file
    The status lines of the base game: the game line (mode, score, tiles, speed), and with it,
    on request, the statistics the benchmark reports for the running world: how long its ticks
    take (over the last STATS_WINDOW ticks), how that time splits by phase, what the cache
    replays, and the memory. They belong to the session, not to the world: nothing here is
    saved.

    TODO: the tutorial engine will want the same lines; move them to engines/common then
*/

/// the ticks the statistics are taken over
constexpr size_t STATS_WINDOW = 64;

/**
    Which status lines are shown (Tab cycles them).
*/
typedef enum {
    VIEW_GAME,          ///< the game line
    VIEW_DETAILS,       ///< the game line and the statistics
    VIEW_NONE,          ///< nothing
    VIEW_COUNT
} view_t;

/**
    The statistics of the last ticks.
*/
typedef struct {
    uint64_t tick_ns[STATS_WINDOW];                 ///< the time of each tick, as the engine measured it
    uint64_t phase_ns[STATS_WINDOW][PHASE_COUNT];   ///< each tick's phases, as the automata timed them
    uint64_t gained[STATS_WINDOW];                  ///< each tick's score
    size_t next;                                    ///< where the next tick goes
    size_t count;                                   ///< ticks kept (up to STATS_WINDOW)
    automata_stats_t last;                          ///< the automata's report after the last tick
    size_t peak_memory;                             ///< the most memory the automata held after a tick
} stats_t;


/**
 * Notes a tick.
 *
 * @param stats the statistics
 * @param ns how long the tick took (its whole slot)
 * @param report what the automata reported after it
 * @param events the tick's events
 * @param mode the game's mode (for its score)
 */
void stats_tick(stats_t *stats, uint64_t ns, const automata_stats_t *report, const events_t *events, game_mode_t mode);


/**
 * Adds the status lines of a view.
 *
 * @param stats the statistics
 * @param game the game
 * @param view which lines
 * @param status where they go
 */
void stats_status(const stats_t *stats, const game_t *game, view_t view, status_t *status);

#endif // STATS_H
