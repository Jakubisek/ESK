#include "engines/common/game.h"
#include "automata/tiles.h"
#include "engines/common/economy.h"

#include <stdlib.h>
#include <string.h>

/// the delay of each speed, in milliseconds
static const unsigned SPEED_MS[SPEED_COUNT] = { [SPEED_SLOW] = 10000, [SPEED_NORMAL] = 200, [SPEED_FAST] = 50 };


unsigned game_speed_slots(speed_t speed)
{
    unsigned slots = (SPEED_MS[speed] + SLOT_MS / 2) / SLOT_MS;
    return slots > 0 ? slots : 1;
}


// ---------------------------------------------------------------------------------------------
// steps

/*
    One step on an automata, with the rules of the mode and its economy (see economy.h): the
    step's budget for spawns first, from the score and the cost of matter before it; then
    what the step made is paid, its score blocks pay out, a survival move costs its 1, and the
    goal is marked once reached. Without an economy nothing is counted, and spawns have no
    limit. A purchase changes only the state of play (and only if it can be paid: one that
    cannot changes nothing, though a game never logs one).
*/
step_status_t game_apply(automata_t *a, game_mode_t mode, step_t step, events_t *events, play_state_t *state)
{
    if (step.kind == KIND_PURCHASE) {
        *events = (events_t){ 0 };
        (void)economy_buy(state, mode, step.upgrade);
        return STEP_OK;
    }
    bool economy = economy_on(mode), action = step.kind == KIND_ACTION;
    uint64_t cost = 0, budget = UINT64_MAX;
    if (economy) {
        uint64_t reserve = mode == MODE_SURVIVAL && action ? 1 : 0;    // the move's own 1
        cost = economy_matter_cost(state, economy_blocks(a));
        budget = state->score > reserve ? (state->score - reserve) / cost : 0;
    }
    step_status_t status = action ? automata_step_action(a, step.dir, mode == MODE_CREATIVE ? RULES_CREATIVE : RULES_NORMAL,
                                                         budget, events)
                                  : automata_step_world(a, budget, events);
    if (status != STEP_OK || !economy) return status;
    state->score -= events->spawns * cost;          // within the budget: the score covers it
    state->score += events->destroyed[T_SCORE] * economy_reward(state, action);
    if (mode == MODE_SURVIVAL && action && events->player_moved && state->score > 0) state->score--;
    if (state->score >= ECONOMY_GOAL) state->won = true;
    return STEP_OK;
}


// a snapshot of the world, kept for game_recover(); a failure only keeps the older one
static void take_checkpoint(game_t *game)
{
    uint8_t *bytes;
    size_t len;
    if (!automata_encode(game->automata, &bytes, &len)) return;
    free(game->checkpoint);
    game->checkpoint = bytes;
    game->checkpoint_len = len;
    game->checkpoint_steps = log_steps(&game->log);
    game->checkpoint_state = game->state;
}


/*
    Replays the steps of a log from a cursor on an automata, changing the state of play as they
    go. Stops at the first step that fails.
*/
static step_status_t replay_from(automata_t *a, game_mode_t mode, const step_log_t *log, log_cursor_t cursor, play_state_t *state)
{
    step_t step;
    events_t events;
    while (log_next(log, &cursor, &step)) {
        step_status_t status = game_apply(a, mode, step, &events, state);
        if (status != STEP_OK) return status;
    }
    return STEP_OK;
}


bool game_recover(game_t *game)
{
    automata_t *a = automata_decode(game->checkpoint, game->checkpoint_len, GAME_CACHE);
    if (a == nullptr) return false;
    play_state_t state = game->checkpoint_state;
    if (replay_from(a, game->mode, &game->log, log_seek(&game->log, game->checkpoint_steps), &state) != STEP_OK) {
        automata_free(a);
        return false;
    }
    automata_free(game->automata);
    game->automata = a;
    game->state = state;
    automata_set_phase_hook(a, game->phase_hook, game->hook_context);
    return true;
}


void game_set_phase_hook(game_t *game, phase_hook_t hook, void *context)
{
    game->phase_hook = hook;
    game->hook_context = context;
    if (game->automata != nullptr) automata_set_phase_hook(game->automata, hook, context);
}


/*
    One step of the game: calculated, scored and logged. Room in the log is made first, so a
    step that was calculated is always logged. A step that fails leaves the automata unusable;
    the world is then rebuilt (game_recover()) and the step tried once more, which may succeed
    now that the rebuilt world holds less memory.
*/
static step_status_t step_game(game_t *game, step_t step, events_t *events)
{
    if (!log_reserve(&game->log)) return STEP_OUT_OF_MEMORY;
    step_status_t status = game_apply(game->automata, game->mode, step, events, &game->state);
    if (status != STEP_OK) {
        if (!game_recover(game)) return STEP_OUT_OF_MEMORY;
        status = game_apply(game->automata, game->mode, step, events, &game->state);
        if (status != STEP_OK) return status;
    }
    log_step(&game->log, step);
    if (log_steps(&game->log) - game->checkpoint_steps >= CHECKPOINT_STEPS) take_checkpoint(game);
    return STEP_OK;
}


/*
    The action first, then the tick if one is due: after the speed's delay, or after the fast
    speed's delay once fast-forward was asked for. Slots are counted from the last tick, so a
    tick always ends a slot that came after the previous tick.
*/
step_status_t game_slot(game_t *game, input_t input, slot_result_t *result)
{
    *result = (slot_result_t){ 0 };
    if (game_lost(game)) return STEP_OK;
    bool won = game->state.won;
    game->slots++;
    if (input >= INPUT_UP && input <= INPUT_RIGHT) {
        static const dir_t DIRS[] = { [INPUT_UP] = DIR_UP, [INPUT_DOWN] = DIR_DOWN, [INPUT_LEFT] = DIR_LEFT, [INPUT_RIGHT] = DIR_RIGHT };
        step_status_t status = step_game(game, (step_t){ .kind = KIND_ACTION, .dir = DIRS[input] }, &result->action);
        if (status != STEP_OK) return status;
        result->acted = true;
        result->goal = game->state.won && !won;
        if (game_lost(game)) return STEP_OK;        // nothing more, not even the tick
    }
    if (input == INPUT_FORWARD) game->forward = true;

    bool due = game->slots >= game_speed_slots(game->speed)
               || (game->forward && game->slots >= game_speed_slots(SPEED_FAST));
    if (!due) return STEP_OK;
    step_status_t status = step_game(game, (step_t){ .kind = KIND_TICK }, &result->tick);
    if (status != STEP_OK) return status;
    result->ticked = true;
    result->goal = game->state.won && !won;
    game->slots = 0;
    game->forward = false;
    return STEP_OK;
}


bool game_lost(const game_t *game)
{
    return game->mode == MODE_SURVIVAL && game->state.score == 0;
}


/*
    A purchase is a step of its own, logged like any other, so the proof replays it. One that
    cannot be paid is not taken, and not logged.
*/
step_status_t game_buy(game_t *game, upgrade_t upgrade, bool *bought)
{
    *bought = false;
    play_state_t after = game->state;
    if (!economy_buy(&after, game->mode, upgrade)) return STEP_OK;
    events_t events;
    step_status_t status = step_game(game, (step_t){ .kind = KIND_PURCHASE, .upgrade = upgrade }, &events);
    *bought = status == STEP_OK;
    return status;
}


// ---------------------------------------------------------------------------------------------
// creating and replaying

/*
    The world as it starts is the proof's start, and the first checkpoint too. The speed starts
    at normal, the state of play as the mode starts it (see economy_start()).
*/
bool game_from_start(game_t *game, game_mode_t mode, setup_t setup, size_t w, size_t h, const tile_t *tiles)
{
    *game = (game_t){ .mode = mode, .speed = SPEED_NORMAL, .state = economy_start(mode) };
    game->automata = automata_create(setup, GAME_CACHE, w, h, tiles);
    if (game->automata == nullptr || !automata_encode(game->automata, &game->start, &game->start_len)) {
        game_free(game);
        return false;
    }
    game->checkpoint = malloc(game->start_len);
    if (game->checkpoint == nullptr) {
        game_free(game);
        return false;
    }
    memcpy(game->checkpoint, game->start, game->start_len);
    game->checkpoint_len = game->start_len;
    game->checkpoint_state = game->state;
    return true;
}


bool game_new(game_t *game, const new_world_t *settings)
{
    static const char KIT[] =
        "F...M"
        "....."
        "..@.."
        "....."
        "M...G";
    tile_t tiles[25];
    for (size_t i = 0; i < 25; i++) tiles[i] = tile_from_letter(KIT[i]);
    coord_t middle = (coord_t)1 << (settings->side_bits - 1);
    setup_t setup = { .origin = { middle, middle }, .border = settings->border ? NEW_WORLD_BORDER : 0,
                      .side_bits = settings->side_bits, .background = settings->background };
    return game_from_start(game, settings->mode, setup, 5, 5, tiles);
}


/*
    The new game shares nothing with the old one: the start, the log's first steps and a
    checkpoint of the world are copies of their own.
*/
bool game_branch(game_t *out, const game_t *game, uint64_t steps, automata_t *world, const play_state_t *state)
{
    *out = (game_t){ .automata = world, .mode = game->mode, .speed = game->speed, .state = *state,
                     .played_ms = game->played_ms, .phase_hook = game->phase_hook, .hook_context = game->hook_context };
    out->start = malloc(game->start_len);
    if (out->start == nullptr || !log_copy(&out->log, &game->log, steps)) {
        game_free(out);
        return false;
    }
    memcpy(out->start, game->start, game->start_len);
    out->start_len = game->start_len;
    take_checkpoint(out);
    if (out->checkpoint == nullptr) {
        game_free(out);
        return false;
    }
    automata_set_phase_hook(world, game->phase_hook, game->hook_context);
    return true;
}


bool game_replay(const uint8_t *start, size_t start_len, game_mode_t mode, const step_log_t *log,
                 uint64_t *hash, play_state_t *state)
{
    automata_t *a = automata_decode(start, start_len, GAME_CACHE);
    if (a == nullptr) return false;
    *state = economy_start(mode);
    bool ok = replay_from(a, mode, log, (log_cursor_t){ 0 }, state) == STEP_OK;
    if (ok) *hash = automata_hash(a);
    automata_free(a);
    return ok;
}


/*
    The replay is done on the world that becomes the game's, and the present is its first
    checkpoint (a proof carries none of its own).
*/
bool game_from_proof(game_t *game, const uint8_t *start, size_t start_len, game_mode_t mode, step_log_t *log)
{
    *game = (game_t){ .mode = mode, .speed = SPEED_NORMAL, .state = economy_start(mode), .log = *log };
    *log = (step_log_t){ 0 };
    game->automata = automata_decode(start, start_len, GAME_CACHE);
    game->start = malloc(start_len);
    if (game->automata == nullptr || game->start == nullptr
        || replay_from(game->automata, mode, &game->log, (log_cursor_t){ 0 }, &game->state) != STEP_OK) {
        game_free(game);
        return false;
    }
    memcpy(game->start, start, start_len);
    game->start_len = start_len;
    take_checkpoint(game);
    if (game->checkpoint == nullptr) {
        game_free(game);
        return false;
    }
    return true;
}


bool play_state_equal(const play_state_t *a, const play_state_t *b)
{
    if (a->score != b->score || a->won != b->won) return false;
    for (size_t i = 0; i < UPGRADE_COUNT; i++) {
        if (a->levels[i] != b->levels[i]) return false;
    }
    return true;
}


void game_free(game_t *game)
{
    automata_free(game->automata);
    free(game->start);
    free(game->checkpoint);
    log_free(&game->log);
    *game = (game_t){ 0 };
}
