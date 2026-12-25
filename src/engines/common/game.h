#ifndef GAME_H
#define GAME_H

#include "automata/automata.h"
#include "engines/common/log.h"

/**
    @file
    A game: a world, the rules of play around it (mode, score) and its timing, shared by every
    engine. No clock and no terminal: the engine's loop calls game_slot() once per slot (every
    SLOT_MS) with the input of that slot, and draws what the game holds.

    Time is counted in slots. Each speed is a number of slots between ticks (its delay rounded
    to whole slots). In every slot the player may act once; a tick comes at the end of a slot,
    so before every tick there was at least one slot to act in. Fast-forward (F) asks for the
    next tick as soon as the fast speed would allow it: holding it runs the world exactly at
    the fast speed, never faster, so no score depends on holding a key.

    Every step is logged (log.h). The log, the world it started from, the game's mode and the
    rules (GAME_RULES and AUTOMATA_RULES) make the proof of a game: replaying the log from the
    start under the same rules gives the same world and the same score. The goal is not part
    of it: a proof says what was reached, whatever the goal.
*/

/// the length of one slot, in milliseconds: how often the engine takes input
constexpr unsigned SLOT_MS = 10;

/// the version of the rules of play (score, modes, the economy): a proof replays only under the same one
constexpr uint32_t GAME_RULES = 2;     // 2: the economy

/// the score of every score block destroyed, by the player or by the world, before upgrades
constexpr uint64_t SCORE_PER_BLOCK = 1000;

/// how a game's automata caches periodic regions (an engine setting, never saved)
constexpr cache_setup_t GAME_CACHE = { .max_period = 32, .max_bytes = (size_t)256 << 20 };

/// steps between two checkpoints the game can rebuild its world from (see game_recover())
constexpr uint64_t CHECKPOINT_STEPS = 4096;

/**
    The modes of play. The values are saved: never change one.
*/
typedef enum : uint8_t {
    MODE_FREEPLAY = 0,  ///< score counts and pays for matter, generators make only matter
    MODE_CREATIVE = 1,  ///< no score, a generator pulled away copies any regular tile
    MODE_SURVIVAL = 2,  ///< freeplay, and every move costs 1: a score of 0 loses the world
    MODE_COUNT
} game_mode_t;

/**
    The world's speeds. The values are saved: never change one.
*/
typedef enum : uint8_t {
    SPEED_SLOW = 0,     ///< a tick every 10 s
    SPEED_NORMAL = 1,   ///< a tick every 200 ms
    SPEED_FAST = 2,     ///< a tick every 50 ms
    SPEED_COUNT
} speed_t;

/**
    The upgrades score can buy (see economy.h). The values are logged in proofs: never change
    one.
*/
typedef enum : uint8_t {
    UPGRADE_CAPACITY = 0,           ///< more blocks in the world before matter gets dearer
    UPGRADE_REWARD_PLAYER = 1,      ///< more score for every score block the player destroys
    UPGRADE_REWARD_MACHINES = 2,    ///< more score for every score block the world destroys
    UPGRADE_COUNT
} upgrade_t;

/**
    The state of play besides the world: what the steps of a game change besides its tiles,
    and what replaying its proof gives back along with the world.
*/
typedef struct {
    uint64_t score;
    uint32_t levels[UPGRADE_COUNT];     ///< the level of each upgrade bought
    bool won;                           ///< the goal was reached (and stays reached)
} play_state_t;

/**
    The input of one slot.
*/
typedef enum : uint8_t {
    INPUT_NONE,
    INPUT_UP,
    INPUT_DOWN,
    INPUT_LEFT,
    INPUT_RIGHT,
    INPUT_FORWARD,      ///< F: the next tick as soon as the fast speed allows
} input_t;

/**
    What one slot did.
*/
typedef struct {
    bool acted;         ///< the player's action was taken
    bool ticked;        ///< the world ticked at the end of the slot
    bool goal;          ///< the goal was reached in this slot (for the first time)
    events_t action;    ///< the action's events, if acted
    events_t tick;      ///< the tick's events, if ticked
} slot_result_t;

/**
    One game.
*/
typedef struct {
    automata_t *automata;
    game_mode_t mode;
    speed_t speed;
    play_state_t state;     ///< the score, the upgrades, the goal
    uint64_t played_ms;     ///< the time the world has been played, in milliseconds (the engine counts it)
    unsigned slots;         ///< slots since the last tick
    bool forward;           ///< fast-forward was asked for since the last tick
    // ---- the proof ----
    uint8_t *start;         ///< the world the log starts from (a snapshot, automata_encode())
    size_t start_len;
    step_log_t log;
    // ---- for rebuilding the world after a failed step ----
    uint8_t *checkpoint;    ///< a snapshot of the world after `checkpoint_steps` steps
    size_t checkpoint_len;
    uint64_t checkpoint_steps;
    play_state_t checkpoint_state;
    // ---- the engine's phase hook, kept on every automata the game makes ----
    phase_hook_t phase_hook;
    void *hook_context;
} game_t;


/**
 * The delay of a speed in slots: its delay rounded to whole slots, at least one.
 *
 * @param speed the speed
 * @return the slots from one tick to the next
 */
unsigned game_speed_slots(speed_t speed);


/// the width of a new world's border band, when it has one
constexpr coord_t NEW_WORLD_BORDER = 1;

/// the sizes a new world comes in, as powers of two: small (1024 x 1024, small enough to come
/// round to where one started), normal (65536 x 65536, the default: large, but a player can
/// still cross it) and large (the largest an automata takes)
constexpr uint8_t WORLD_BITS_SMALL = 10;
constexpr uint8_t WORLD_BITS_NORMAL = 16;
constexpr uint8_t WORLD_BITS_LARGE = 32;

/**
    The settings of a new world.
*/
typedef struct {
    game_mode_t mode;
    uint8_t side_bits;      ///< the world is 2^side_bits x 2^side_bits cells
    bool border;            ///< a border band (NEW_WORLD_BORDER wide) around it, instead of wrapping
    tile_t background;      ///< T_EMPTY, or T_MATTER: a world filled with matter
} new_world_t;


/**
 * A new game in a new world: the starting kit (a fusion block, two matter blocks and a
 * generator on the corners of a 5 x 5 square, the rest of the square empty) around the player,
 * who stands at the middle of the world.
 *
 * @param game the game to fill (its previous contents are ignored)
 * @param settings the new world's settings
 * @return true on success, false if memory ran out (the game is then empty)
 */
bool game_new(game_t *game, const new_world_t *settings);


/**
 * A new game whose world starts as given (for tests and for worlds made elsewhere, such as
 * the tutorial's levels).
 *
 * @param game the game to fill (its previous contents are ignored)
 * @param mode the mode of play
 * @param setup the world's setup
 * @param w the start's width
 * @param h its height
 * @param tiles its tiles, as automata_create() takes them
 * @return true on success, false if the world was refused or memory ran out (the game is
 *         then empty)
 */
bool game_from_start(game_t *game, game_mode_t mode, setup_t setup, size_t w, size_t h, const tile_t *tiles);


/**
 * Sets the phase hook (see automata_set_phase_hook()) on the game's automata, and on every
 * automata it makes later (when the world is rebuilt after a failed step).
 *
 * @param game the game
 * @param hook the hook, or nullptr for none
 * @param context passed to the hook
 */
void game_set_phase_hook(game_t *game, phase_hook_t hook, void *context);


/**
 * One slot: the player's action if the input is one, then the tick if one is due. A lost
 * game (game_lost()) takes no more steps: the slot does nothing.
 *
 * @param game the game
 * @param input the slot's input
 * @param result receives what the slot did
 * @return STEP_OK, or why a step could not be calculated even after rebuilding the world
 *         (the game is then unusable: save nothing, and load it again)
 */
step_status_t game_slot(game_t *game, input_t input, slot_result_t *result);


/**
 * One step on any automata, under the rules of a mode, as the game takes it: for replaying a
 * game's steps on a world of its own (when seeking back through its proof, see rewind.h).
 *
 * @param a the automata
 * @param mode the mode of play
 * @param step the step
 * @param events receives the step's events
 * @param state the state of play, which the step changes
 * @return as automata_step_world() and automata_step_action() return
 */
step_status_t game_apply(automata_t *a, game_mode_t mode, step_t step, events_t *events, play_state_t *state);


/**
 * A game that goes on from a past state of another: the same start, mode, speed and time
 * played, its log cut after that state's steps. The world is that state, calculated by the
 * caller (replayed from the start or from a snapshot with game_apply()), and the new game
 * takes it over: it is the game's world from then on, and its first checkpoint.
 *
 * @param out the game to fill (its previous contents are ignored)
 * @param game the game it branches from (left as it was)
 * @param steps the steps of the past state (at most all of the game's)
 * @param world the world after those steps; taken over, even on failure (it is then freed)
 * @param state the state of play after those steps
 * @return true on success, false if memory ran out (the new game is then empty)
 */
bool game_branch(game_t *out, const game_t *game, uint64_t steps, automata_t *world, const play_state_t *state);


/**
 * Whether the game is lost: in survival, once the score is 0. It takes no more steps.
 *
 * @param game the game
 * @return true if it is lost
 */
bool game_lost(const game_t *game);


/**
 * Buys an upgrade's next level with score (see economy.h), as a step of the game: logged, so
 * its proof replays it. Nothing happens if it cannot be bought (no economy in the mode, the
 * highest level, not enough score).
 *
 * @param game the game
 * @param upgrade the upgrade
 * @param bought receives whether it was bought
 * @return STEP_OK, or why the step could not be logged (as game_slot())
 */
step_status_t game_buy(game_t *game, upgrade_t upgrade, bool *bought);


/**
 * Rebuilds the world from the last checkpoint and the steps logged since, after a failed
 * step left it unusable. game_slot() does it on its own; it is public for the tests.
 *
 * @param game the game
 * @return true on success, false if memory ran out
 */
bool game_recover(game_t *game);


/**
 * Replays a proof: the steps of a log from a start, under the current rules, in a world of
 * its own. Used to verify a game and its saves.
 *
 * @param start the start snapshot
 * @param start_len its length
 * @param mode the mode of play
 * @param log the log
 * @param hash receives the hash of the world at the end (automata_hash())
 * @param state receives the state of play at the end
 * @return true on success, false if the start is refused or memory ran out
 */
bool game_replay(const uint8_t *start, size_t start_len, game_mode_t mode, const step_log_t *log,
                 uint64_t *hash, play_state_t *state);


/**
 * A game from a proof alone (an exported proof, see save.h): its world and state of play are
 * the proof's start replayed through the whole log. The speed is normal and no time is
 * played; the log is taken over.
 *
 * @param game the game to fill (its previous contents are ignored; left empty on failure)
 * @param start the proof's start (a snapshot), copied
 * @param start_len its length
 * @param mode the mode of play
 * @param log the steps; taken over, even on failure (it is then freed)
 * @return true on success, false if the start is refused, a step fails or memory ran out
 */
bool game_from_proof(game_t *game, const uint8_t *start, size_t start_len, game_mode_t mode, step_log_t *log);


/**
 * Whether two states of play are the same.
 *
 * @param a one
 * @param b the other
 * @return true if they are
 */
bool play_state_equal(const play_state_t *a, const play_state_t *b);


/**
 * Releases the memory of a game, which is left empty.
 *
 * @param game the game
 */
void game_free(game_t *game);

#endif // GAME_H
