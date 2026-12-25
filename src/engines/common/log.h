#ifndef LOG_H
#define LOG_H

#include "automata/automata.h"

/**
    @file
    The step log: every step a game took since its world was created, in order. A step is a
    player's action (a direction), a world tick, or a purchase (an upgrade bought with score).
    Nothing else changes a game, so the log and the world it started from (the proof's start,
    see game.h) give back every later state. Slots without input, the world's speed and
    fast-forward leave no trace: they only decide when a tick happens, never what it does.

    The log is kept as tokens, which is also how it is saved (as varints):
    - 0 to 3: one action, in that direction (dir_t);
    - 4 to 15: a purchase of the upgrade (token - 4) (upgrade_t, see game.h; the log takes
      any of the 12, the game knows which exist);
    - 16 and more: a run of (token - 15) ticks with no other step between them.
    Most ticks have no action, so long idle stretches take a single token. Purchases are rare.
*/

/// the token of a purchase of the first upgrade (the others follow it)
constexpr uint64_t LOG_PURCHASE = 4;

/// the first token of a run of ticks (a run of one tick)
constexpr uint64_t LOG_RUN = 16;

/// the upgrades a purchase token can name
constexpr uint64_t LOG_PURCHASES = LOG_RUN - LOG_PURCHASE;

/**
    The step log of one world.
*/
typedef struct {
    uint64_t *tokens;
    size_t count;
    size_t cap;
    uint64_t ticks;     ///< ticks in the log
    uint64_t actions;   ///< actions in the log
    uint64_t purchases; ///< purchases in the log
} step_log_t;

/**
    The kinds of steps.
*/
typedef enum : uint8_t {
    KIND_ACTION,
    KIND_TICK,
    KIND_PURCHASE,
} step_kind_t;

/**
    One step, as the log hands it out.
*/
typedef struct {
    step_kind_t kind;
    dir_t dir;          ///< an action's direction
    uint8_t upgrade;    ///< a purchase's upgrade (below LOG_PURCHASES)
} step_t;

/**
    Where a walk over the log has got to (see log_next()).
*/
typedef struct {
    size_t token;       ///< the token being walked
    uint64_t into;      ///< ticks of that token's run handed out already
} log_cursor_t;


/**
 * Makes room for one more token, so that the next log_action() or log_tick() cannot fail.
 *
 * @param log the log
 * @return true on success, false if memory ran out
 */
bool log_reserve(step_log_t *log);


/**
 * Appends an action.
 *
 * @param log the log
 * @param dir its direction
 * @return true on success, false if memory ran out (the log is then unchanged)
 */
bool log_action(step_log_t *log, dir_t dir);


/**
 * Appends a purchase.
 * @param log the log
 * @param upgrade the upgrade bought (below LOG_PURCHASES)
 * @return true on success, false if memory ran out (the log is then unchanged)
 */
bool log_purchase(step_log_t *log, uint8_t upgrade);


/**
 * Appends a step of any kind (log_action(), log_tick() or log_purchase()).
 * @param log the log
 * @param step the step
 * @return true on success, false if memory ran out (the log is then unchanged)
 */
bool log_step(step_log_t *log, step_t step);


/**
 * All the steps in the log.
 * @param log the log
 * @return its ticks, actions and purchases together
 */
uint64_t log_steps(const step_log_t *log);


/**
 * Appends a tick: the last token grows by one if it is a run of ticks, otherwise a new run
 * of one tick starts.
 *
 * @param log the log
 * @return true on success, false if memory ran out (the log is then unchanged)
 */
bool log_tick(step_log_t *log);


/**
 * Hands out the next step of a walk over the log:
 *
 *     log_cursor_t cursor = { 0 };
 *     step_t step;
 *     while (log_next(log, &cursor, &step)) { ... }
 *
 * @param log the log
 * @param cursor where the walk has got to, updated
 * @param step receives the next step
 * @return true if there was one, false at the end of the log
 */
bool log_next(const step_log_t *log, log_cursor_t *cursor, step_t *step);


/**
 * A cursor at a given step (counted from 0), for walking from there on.
 *
 * @param log the log
 * @param steps how many steps to pass (at most all of them)
 * @return the cursor
 */
log_cursor_t log_seek(const step_log_t *log, uint64_t steps);


/**
 * Copies the first steps of a log (all of them, or the log up to a past state of its world).
 * @param out the copy to fill (its previous contents are ignored)
 * @param log the log
 * @param steps how many steps to copy (at most all of them)
 * @return true on success, false if memory ran out (the copy is then empty)
 */
bool log_copy(step_log_t *out, const step_log_t *log, uint64_t steps);


/**
 * Takes a log from saved tokens, checking them: every token is valid (a direction, or a run
 * of at least one tick, or a purchase), and no run of ticks directly follows another (log_tick() would have
 * merged them), so a log has exactly one form.
 *
 * @param log the log to fill (its previous contents are ignored)
 * @param tokens the tokens
 * @param count how many there are
 * @return true on success, false if a token is invalid or memory ran out (the log is then empty)
 */
bool log_from_tokens(step_log_t *log, const uint64_t *tokens, size_t count);


/**
 * Releases the memory of a log, which is left empty.
 *
 * @param log the log
 */
void log_free(step_log_t *log);

#endif // LOG_H
