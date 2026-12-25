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

    The score is measured per tick, over the last STATS_WINDOW ticks, the same way in every
    mode (creative included, which keeps no score, so a machine can be built and tested for its
    output there): the score the machines make, in the ticks alone, on the game line (when it
    is not 0), and the whole score gained, the player's moves included, in the statistics.

    The phases are timed here, with the engines' clock: stats_phase() is the automata's phase
    hook (see automata_set_phase_hook()), with the statistics as its context.

    TODO: the tutorial engine will want the same lines; move them to engines/common then
*/

/// the ticks the statistics are taken over: a multiple of the periods of the common machines
/// (1, 2, 3, 4, 6, 8, 9, 12, 18, 24, 36), so their score per tick reads exactly once it is full
constexpr size_t STATS_WINDOW = 72;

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
    uint64_t made[STATS_WINDOW];                    ///< the score each tick made (counted in every mode)
    uint64_t gained[STATS_WINDOW];                  ///< the same, with the score of the moves before it
    uint64_t moves_gained;                          ///< the score of the moves since the last tick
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
 * Notes the player's move: its score counts with the next tick's.
 *
 * @param stats the statistics
 * @param events the move's events (for the score it made, counted in every mode)
 * @param reward the reward of a score block the player destroys (economy_reward())
 */
void stats_move(stats_t *stats, const events_t *events, uint64_t reward);


/**
 * Notes a tick, with the phase times stats_phase() took for it.
 *
 * @param stats the statistics
 * @param ns how long the tick took (its whole slot)
 * @param report what the automata reported after it
 * @param events the tick's events (for the score it made, counted in every mode)
 * @param reward the reward of a score block the world destroys (economy_reward())
 */
void stats_tick(stats_t *stats, uint64_t ns, const automata_stats_t *report, const events_t *events, uint64_t reward);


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
