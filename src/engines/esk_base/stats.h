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
    saved (the time played, which is, belongs to the game).

    The statistics also measure the score the world makes by itself, in its ticks (the player's
    own moves are left out): per tick, over the last STATS_WINDOW ticks and over every tick
    since the statistics started (the world was loaded), and per second at the current speed.
    They measure it in every mode, creative included, which keeps no score: so a machine can be
    built and tested for its output there.

    The phases are timed here, with the engines' clock: stats_phase() is the automata's phase
    hook (see automata_set_phase_hook()), with the statistics as its context.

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
    uint64_t gained[STATS_WINDOW];                  ///< each tick's score (counted in every mode)
    uint64_t all_gained;                            ///< the score of every tick so far
    uint64_t all_ticks;                             ///< every tick so far
    size_t next;                                    ///< where the next tick goes
    size_t count;                                   ///< ticks kept (up to STATS_WINDOW)
    automata_stats_t last;                          ///< the automata's report after the last tick
    size_t peak_memory;                             ///< the most memory the automata held after a tick
    // ---- the tick being timed (see stats_phase()) ----
    uint64_t current[PHASE_COUNT];                  ///< its phases so far
    phase_t running;                                ///< the phase running now
    int64_t since;                                  ///< when it began
    bool in_tick;                                   ///< a tick is being timed
} stats_t;


/**
 * The phase hook: times the phase that ends (the time since the last call), and the next one
 * from now. The first call of a tick starts its times afresh.
 *
 * @param context the statistics (stats_t)
 * @param next the phase that begins, or PHASE_COUNT at the tick's end
 */
void stats_phase(void *context, phase_t next);


/**
 * Notes a tick, with the phase times stats_phase() took for it.
 *
 * @param stats the statistics
 * @param ns how long the tick took (its whole slot)
 * @param report what the automata reported after it
 * @param events the tick's events (for the score it made, counted in every mode)
 */
void stats_tick(stats_t *stats, uint64_t ns, const automata_stats_t *report, const events_t *events);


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
