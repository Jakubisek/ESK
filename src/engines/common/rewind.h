#ifndef REWIND_H
#define REWIND_H

#include "automata/automata.h"
#include "engines/common/game.h"

/**
    @file
    Seeking back (and forth) through a game's proof: any past state of its world, from the
    start to the present, shown without touching the game, and a new game that goes on from
    the state shown (game_branch()).

    A past state is its snapshot's world replayed to it. The snapshots are kept in a ladder
    (rewind_t), spaced by the computation between them rather than by steps: about
    REWIND_SPACING_NS of replaying from one to the next, so reaching any state costs at most
    about that much, in a slow world as in a fast one. The ladder grows as the game is played
    (rewind_note(), after each slot, with the time the slot took), and while seeking, wherever
    the replay passes a stretch without a snapshot (a loaded game has nothing but its start).
    When its snapshots take more than their budget, every other one is dropped and the spacing
    doubles, so the ladder holds a long game too, a little slower to seek in.

    The seek (seek_t) replays in pieces of a time budget (seek_run(), once per frame), so the
    engine keeps drawing and taking keys while a long replay goes on. The world shown is the
    last state reached; the world being replayed is shown only once it gets there.

    The snapshots are shared between the ladders of a game and of its branches (rewind_branch()),
    not copied: their bytes are counted and freed with the last ladder that holds them.
*/

/// the computation between two snapshots of the ladder (at first: it doubles when the ladder is trimmed)
constexpr uint64_t REWIND_SPACING_NS = 50000000;

/// the memory a ladder's snapshots may take, before every other one is dropped
constexpr size_t REWIND_MAX_BYTES = (size_t)64 << 20;

/**
    A snapshot's bytes (automata_encode()), shared by the ladders that hold it.
*/
typedef struct {
    size_t refs;            ///< the ladders that hold it
    size_t len;
    uint8_t *bytes;
} rewind_bytes_t;

/**
    One past state of the world.
*/
typedef struct {
    uint64_t steps;         ///< the steps of the log before it
    uint64_t ticks;         ///< of which ticks
    play_state_t state;     ///< the state of play then
    rewind_bytes_t *snapshot;
} rewind_point_t;

/**
    The ladder of a game: its snapshots, in the order of their steps; the first is the start.
*/
typedef struct {
    rewind_point_t *points;
    size_t count;
    size_t cap;
    size_t bytes;           ///< the snapshots' size
    size_t max_bytes;       ///< what they may take (REWIND_MAX_BYTES, smaller in the tests)
    uint64_t spacing_ns;    ///< the computation between two snapshots, now
    uint64_t since_ns;      ///< the game's computation since the last snapshot at its present
} rewind_t;

/**
    A seek through a game's proof.
*/
typedef struct {
    uint64_t target;        ///< the steps of the state asked for
    // ---- the world shown: the last state reached ----
    automata_t *shown;      ///< nullptr: the game's own world, at its present
    uint64_t at;            ///< its steps
    uint64_t at_ticks;
    play_state_t at_state;
    // ---- the world being replayed toward the target ----
    automata_t *work;       ///< nullptr: none
    uint64_t work_at;
    uint64_t work_ticks;
    play_state_t work_state;
    log_cursor_t cursor;    ///< the work's next step in the log
    uint64_t since_ns;      ///< the work's computation since its last snapshot
    // ---- the step into the state shown, as replayed (see rewind_describe()) ----
    bool has_last;          ///< known for the state shown (not for the start, nor the present)
    step_t last;
    bool last_moved;        ///< an action that moved the player
    bool last_grab_before;  ///< the player held a tile before it
    bool last_grab_after;   ///< and after it
    // ---- the same for the work, moved to the above with it ----
    bool work_has_last;
    step_t work_last;
    bool work_moved, work_grab_before, work_grab_after;
} seek_t;


/**
 * A ladder with the game's start as its only snapshot (where a loaded or new game begins).
 *
 * @param r the ladder to fill (its previous contents are ignored)
 * @param game the game (at its start or later)
 * @param max_bytes the memory its snapshots may take (REWIND_MAX_BYTES)
 * @return true on success, false if memory ran out (the ladder is then empty)
 */
bool rewind_init(rewind_t *r, const game_t *game, size_t max_bytes);


/**
 * Notes a slot of the game: a snapshot of its present is taken once its computation since
 * the last one reaches the spacing. A snapshot that cannot be taken is only left out.
 *
 * @param r the game's ladder
 * @param game the game, after the slot
 * @param ns how long the slot took
 */
void rewind_note(rewind_t *r, const game_t *game, uint64_t ns);


/**
 * The ladder of a branch (see game_branch()): the snapshots up to its steps, shared.
 *
 * @param out the ladder to fill (its previous contents are ignored)
 * @param r the ladder of the game it branches from (left as it was)
 * @param steps the steps the branch starts after
 * @return true on success, false if memory ran out (the ladder is then empty)
 */
bool rewind_branch(rewind_t *out, const rewind_t *r, uint64_t steps);


/**
 * Releases a ladder (and every snapshot no other ladder holds), which is left empty.
 *
 * @param r the ladder
 */
void rewind_free(rewind_t *r);


/**
 * The steps of a game's log: its present, and the last state a seek can reach.
 *
 * @param game the game
 * @return the steps
 */
uint64_t rewind_steps(const game_t *game);


/**
 * Starts a seek at the game's present.
 *
 * @param s the seek to fill (its previous contents are ignored)
 * @param game the game
 */
void seek_start(seek_t *s, const game_t *game);


/**
 * Asks for another state: steps forward (or back, when negative) from the one asked for
 * last, within the start and the present.
 *
 * @param s the seek
 * @param game the game
 * @param by the steps to move
 */
void seek_move(seek_t *s, const game_t *game, int64_t by);


/**
 * Replays toward the state asked for, for about a time budget (at least one step, so a seek
 * always gets somewhere), adding snapshots to the ladder on the way. The replay starts before
 * the state asked for (from a snapshot of an earlier one), so the step into it is replayed
 * too, and can be described (rewind_describe()).
 *
 * @param s the seek
 * @param game the game
 * @param r its ladder
 * @param budget_ns the time to spend
 * @return true once the world shown is the state asked for, false while the replay goes on
 *         or if memory ran out (the world shown is then the last one reached)
 */
bool seek_run(seek_t *s, const game_t *game, rewind_t *r, uint64_t budget_ns);


/**
 * The step into the state shown, in plain words, for the screen: "world update", "move up",
 * "bought block capacity"; where the replay saw it, also "grab left", "pull right", "move
 * down (blocked)". The present is not replayed (its world is the game's own), so it gets the
 * plain words of its log alone; the start has no step: "the start".
 *
 * @param s the seek
 * @param game the game
 * @param out receives the words
 * @param size room in `out` (64 is always enough)
 */
void rewind_describe(const seek_t *s, const game_t *game, char *out, size_t size);


/**
 * The world to show.
 *
 * @param s the seek
 * @param game the game
 * @return the world shown: a past state, or the game's own world
 */
const automata_t *seek_world(const seek_t *s, const game_t *game);


/**
 * A new game going on from the state shown (which must be a past one: seek_world() is not
 * the game's own), with its ladder. The seek gives its world to the new game and is left at
 * the new game's present.
 *
 * @param s the seek
 * @param game the game (left as it was)
 * @param r its ladder (left as it was)
 * @param out the new game
 * @param out_r its ladder
 * @return true on success, false if there is no past state shown, or if memory ran out (the
 *         world shown is then lost, and the seek back at the game's present; the new game and
 *         ladder are empty)
 */
bool seek_resume(seek_t *s, const game_t *game, const rewind_t *r, game_t *out, rewind_t *out_r);


/**
 * Releases what a seek holds.
 *
 * @param s the seek
 */
void seek_free(seek_t *s);

#endif // REWIND_H
