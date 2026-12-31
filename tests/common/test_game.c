/*
    Tests for engines/common: the step log, games (slots, speeds, fast-forward, score,
    recovery, replaying the proof) and world files (saving, loading, refusing damaged ones).
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "engines/common/economy.h"
#include "engines/common/game.h"
#include "engines/common/log.h"
#include "engines/common/save.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


// the small looping test world
static const new_world_t SMALL_WORLD = { .mode = MODE_FREEPLAY, .side_bits = 7, .border = false, .background = T_EMPTY };


// a game whose world starts as the text (one row), with the player at the middle of a 2^7 world
static bool game_of(game_t *game, game_mode_t mode, const char *row)
{
    size_t w = strlen(row);
    tile_t tiles[64];
    for (size_t i = 0; i < w; i++) tiles[i] = tile_from_letter(row[i]);
    setup_t setup = { .origin = { 64, 64 }, .border = 0, .side_bits = 7, .background = T_EMPTY };
    return game_from_start(game, mode, setup, w, 1, tiles);
}


// runs slots with one input; counts the ticks
static unsigned slots(game_t *game, input_t input, unsigned count)
{
    unsigned ticks = 0;
    slot_result_t r;
    for (unsigned i = 0; i < count; i++) {
        if (game_slot(game, input, &r) != STEP_OK) return 0;
        ticks += r.ticked;
    }
    return ticks;
}


// the log: actions, runs of ticks merged, walking and seeking, and checking saved tokens
static void test_log(void)
{
    step_log_t log = { 0 };
    bool ok = log_action(&log, DIR_LEFT) && log_tick(&log) && log_tick(&log) && log_tick(&log) && log_action(&log, DIR_UP)
              && log_tick(&log);
    check(ok && log.count == 4 && log.tokens[0] == DIR_LEFT && log.tokens[1] == LOG_RUN + 2 && log.tokens[2] == DIR_UP
          && log.tokens[3] == LOG_RUN && log.ticks == 4 && log.actions == 2, "ticks without actions between them make one run");
    check(log_purchase(&log, UPGRADE_REWARD_MACHINES) && log_tick(&log) && log.count == 6
          && log.tokens[4] == LOG_PURCHASE + UPGRADE_REWARD_MACHINES && log.tokens[5] == LOG_RUN && log.purchases == 1
          && log_steps(&log) == 8, "a purchase is a token of its own, and ends a run");

    log_cursor_t cursor = { 0 };
    step_t step;
    char walked[16] = { 0 };
    for (int i = 0; log_next(&log, &cursor, &step) && i < 15; i++) {
        walked[i] = step.kind == KIND_TICK ? 't' : step.kind == KIND_PURCHASE ? (char)('0' + step.upgrade) : "^v<>"[step.dir];
    }
    check(strcmp(walked, "<ttt^t2t") == 0, "a walk hands out every step in order");
    cursor = log_seek(&log, 2);
    check(log_next(&log, &cursor, &step) && step.kind == KIND_TICK && log_next(&log, &cursor, &step) && step.kind == KIND_TICK
          && log_next(&log, &cursor, &step) && step.kind == KIND_ACTION && step.dir == DIR_UP, "seeking can stop inside a run");

    step_log_t copy;
    check(log_from_tokens(&copy, log.tokens, log.count) && copy.ticks == 5 && copy.actions == 2 && copy.purchases == 1,
          "saved tokens are taken back");
    log_free(&copy);
    check(log_copy(&copy, &log, 3) && copy.count == 2 && copy.tokens[1] == LOG_RUN + 1 && copy.ticks == 2 && copy.actions == 1,
          "a copy of the first steps cuts a run inside it");
    log_free(&copy);
    check(log_copy(&copy, &log, 7) && copy.count == 5 && copy.purchases == 1 && copy.ticks == 4,
          "a copy ending at a purchase");
    log_free(&copy);
    check(log_copy(&copy, &log, 100) && copy.count == log.count && memcmp(copy.tokens, log.tokens, log.count * sizeof *log.tokens) == 0
          && copy.ticks == 5 && copy.actions == 2 && copy.purchases == 1, "a copy of more steps than there are is the whole log");
    log_free(&copy);
    check(log_copy(&copy, &log, 0) && copy.count == 0, "a copy of no steps is empty");
    log_free(&copy);
    uint64_t two_runs[] = { DIR_RIGHT, LOG_RUN, LOG_RUN + 1 };
    check(!log_from_tokens(&copy, two_runs, 3), "two runs in a row are refused (a log has one form only)");
    log_free(&log);
}


// a new game: the starting kit around the player, in a borderless 128 x 128 world
static void test_new(void)
{
    game_t game;
    check(game_new(&game, &SMALL_WORLD), "a new game");
    pos_t p = automata_player(game.automata);
    pos_t f = { p.x - 2, p.y - 2 }, g = { p.x + 2, p.y + 2 }, wrapped = { p.x + 128, p.y };
    check(p.x == 64 && p.y == 64 && automata_get(game.automata, f) == T_FUSION && automata_get(game.automata, g) == T_GEN
          && automata_count(game.automata, T_MATTER) == 2, "the starting kit lies around the player, in the middle");
    check(automata_get(game.automata, wrapped) == T_PLAYER && automata_count(game.automata, T_BORDER) == 0,
          "the world wraps around, without a border");
    check(game.state.score == ECONOMY_START_SCORE && game.speed == SPEED_NORMAL && game.log.count == 0,
          "it starts with the starting score, at normal speed");
    game_free(&game);

    // a border, a matter background: the kit's square is carved out of the matter
    new_world_t settings = { .mode = MODE_FREEPLAY, .side_bits = 7, .border = true, .background = T_MATTER };
    check(game_new(&game, &settings), "a new bordered world of matter");
    setup_t setup = automata_setup(game.automata);
    p = automata_player(game.automata);
    pos_t empty = { p.x + 1, p.y }, outside = { p.x + 3, p.y };
    check(setup.border == NEW_WORLD_BORDER && setup.background == T_MATTER && automata_get(game.automata, empty) == T_EMPTY
          && automata_get(game.automata, outside) == T_MATTER, "with its border, and the kit's square empty in the matter");
    game_free(&game);
}


// slots until a tick, the first with the given input and the rest without (0: none within `limit`)
static unsigned until_tick(game_t *game, input_t first, unsigned limit)
{
    slot_result_t r;
    for (unsigned i = 1; i <= limit; i++) {
        if (game_slot(game, i == 1 ? first : INPUT_NONE, &r) != STEP_OK) return 0;
        if (r.ticked) return i;
    }
    return 0;
}


/*
    Slots: each speed's delay in slots (its milliseconds over SLOT_MS, rounded, at least one;
    the checks hold for any slot length up to 50 ms, at which fast is one slot). An action is
    taken in its slot. Fast-forward ticks as soon as fast would, counted from the last tick, and
    holding it is exactly the fast speed.
*/
static void test_slots(void)
{
    unsigned slow = game_speed_slots(SPEED_SLOW), normal = game_speed_slots(SPEED_NORMAL), fast = game_speed_slots(SPEED_FAST);
    check(slow == (10000 + SLOT_MS / 2) / SLOT_MS && normal == (200 + SLOT_MS / 2) / SLOT_MS && fast == (50 + SLOT_MS / 2) / SLOT_MS
          && fast >= 1 && fast < normal && normal < slow, "the speeds in slots");
    game_t game;
    if (!game_new(&game, &SMALL_WORLD)) {
        check(false, "a new game");
        return;
    }
    check(slots(&game, INPUT_NONE, normal - 1) == 0 && slots(&game, INPUT_NONE, 1) == 1, "normal speed: a tick after its slots");
    slot_result_t r;
    pos_t before = automata_player(game.automata);
    check(game_slot(&game, INPUT_RIGHT, &r) == STEP_OK && r.acted && !r.ticked && r.action.player_moved
          && automata_player(game.automata).x == before.x + 1, "an action is taken in its slot");
    // the action was the first slot since the tick; fast-forward asked for in the second
    unsigned expected = fast > 2 ? fast - 1 : 1;
    check(until_tick(&game, INPUT_FORWARD, normal) == expected,
          "fast-forward ticks as soon as fast would, counted from the last tick, and asking once is enough");
    check(slots(&game, INPUT_FORWARD, 4 * fast) == 4, "holding fast-forward runs exactly at the fast speed");
    game.speed = SPEED_FAST;
    check(slots(&game, INPUT_FORWARD, 4 * fast) == 4 && slots(&game, INPUT_NONE, 4 * fast) == 4, "at the fast speed it changes nothing");
    game.speed = SPEED_SLOW;
    check(slots(&game, INPUT_NONE, slow - 1) == 0 && slots(&game, INPUT_NONE, 1) == 1, "slow speed: a tick after its slots");
    check(game.log.actions == 1 && game.log.ticks == 1 + 1 + 4 + 4 + 4 + 1, "every action and tick is logged");
    game_free(&game);
}


// score: 1000 per score block destroyed, by the player's push as by the world; none in creative
static void test_score(void)
{
    game_t game;
    slot_result_t r;
    check(game_of(&game, MODE_FREEPLAY, "@FS.") && game_slot(&game, INPUT_RIGHT, &r) == STEP_OK && r.action.destroyed[T_SCORE] == 1
          && game.state.score == ECONOMY_START_SCORE + SCORE_PER_BLOCK, "a score block pushed into fusion: 1000");
    game_free(&game);
    check(game_of(&game, MODE_CREATIVE, "@FS.") && game_slot(&game, INPUT_RIGHT, &r) == STEP_OK
          && r.action.destroyed[T_SCORE] == 1 && game.state.score == 0, "creative keeps no score");
    game_free(&game);
}


// a random session: actions and fast-forward among empty slots
static bool play(game_t *game, unsigned count, unsigned seed)
{
    static const input_t INPUTS[] = { INPUT_NONE, INPUT_NONE, INPUT_NONE, INPUT_UP, INPUT_DOWN, INPUT_LEFT, INPUT_RIGHT, INPUT_FORWARD };
    slot_result_t r;
    for (unsigned i = 0; i < count; i++) {
        seed = seed * 1103515245 + 12345;
        if (game_slot(game, INPUTS[(seed >> 16) % 8], &r) != STEP_OK) return false;
    }
    return true;
}


// the proof replays to the same world and score; rebuilding from the checkpoint changes nothing
static void test_proof_and_recovery(void)
{
    game_t game;
    if (!game_new(&game, &SMALL_WORLD)) {
        check(false, "a new game");
        return;
    }
    game.speed = SPEED_FAST;
    uint64_t hash;
    play_state_t state;
    check(play(&game, 3000, 7) && game_replay(game.start, game.start_len, game.mode, &game.log, &hash, &state)
          && hash == automata_hash(game.automata) && play_state_equal(&state, &game.state), "the proof replays to the same world and score");
    check(game.checkpoint_steps > 0 || log_steps(&game.log) < CHECKPOINT_STEPS, "checkpoints are taken as the game goes");
    uint64_t before = automata_hash(game.automata);
    check(game_recover(&game) && automata_hash(game.automata) == before && play_state_equal(&game.state, &state),
          "rebuilding from the checkpoint gives the same world");
    check(play(&game, 500, 8) && game_replay(game.start, game.start_len, game.mode, &game.log, &hash, &state)
          && hash == automata_hash(game.automata), "and the game goes on as before");
    game_free(&game);
}


// a branch from a past state: the log cut there, and a game that goes on as any other
static void test_branch(void)
{
    game_t game, branch;
    if (!game_new(&game, &SMALL_WORLD)) {
        check(false, "a new game");
        return;
    }
    game.speed = SPEED_FAST;
    bool ok = play(&game, 2000, 11);
    uint64_t steps = log_steps(&game.log) / 2;
    play_state_t state = economy_start(game.mode);

    // the state after half the steps, replayed from the start
    automata_t *a = automata_decode(game.start, game.start_len, GAME_CACHE);
    log_cursor_t cursor = { 0 };
    step_t step;
    events_t events;
    for (uint64_t i = 0; ok && a != nullptr && i < steps && log_next(&game.log, &cursor, &step); i++) {
        ok = game_apply(a, game.mode, step, &events, &state) == STEP_OK;
    }
    step_log_t half;
    uint64_t hash = 0;
    play_state_t replayed;
    ok = ok && a != nullptr && log_copy(&half, &game.log, steps);
    ok = ok && game_replay(game.start, game.start_len, game.mode, &half, &hash, &replayed);
    log_free(&half);
    check(ok && automata_hash(a) == hash && play_state_equal(&state, &replayed), "a past state, replayed with game_apply()");

    if (!ok) {              // game_branch() takes the world over, so it is freed here only if never handed over
        automata_free(a);
        game_free(&game);
        return;
    }
    check(game_branch(&branch, &game, steps, a, &state) && log_steps(&branch.log) == steps
          && play_state_equal(&branch.state, &state) && branch.speed == game.speed && branch.checkpoint_steps == steps
          && log_steps(&game.log) > steps, "the branch's log ends there, and the original keeps its own");
    check(play(&branch, 500, 12) && game_replay(branch.start, branch.start_len, branch.mode, &branch.log, &hash, &replayed)
          && hash == automata_hash(branch.automata) && play_state_equal(&replayed, &branch.state), "the branch goes on, and its proof replays");
    uint64_t before = automata_hash(branch.automata);
    check(game_recover(&branch) && automata_hash(branch.automata) == before, "and it is rebuilt from its own checkpoint");
    game_free(&branch);
    game_free(&game);
}


// upgrades: the prototype's prices, bought with score as steps of the game, replayed with its proof
static void test_upgrades(void)
{
    play_state_t state = { 0 };
    check(economy_price(&state, UPGRADE_CAPACITY) == 2000 && economy_price(&state, UPGRADE_REWARD_MACHINES) == 3000,
          "the first prices");
    state.levels[UPGRADE_CAPACITY] = 2;
    state.levels[UPGRADE_REWARD_PLAYER] = 3;
    check(economy_price(&state, UPGRADE_CAPACITY) == 4500 && economy_price(&state, UPGRADE_REWARD_PLAYER) == 4394,
          "each level dearer, rounded down once per level (2000, 3000, 4500; 2000, 2600, 3380, 4394)");
    state.levels[UPGRADE_REWARD_MACHINES] = 1000;
    check(economy_price(&state, UPGRADE_REWARD_MACHINES) == UINT64_MAX, "a price too high to count saturates");

    game_t game;
    bool bought;
    if (!game_new(&game, &SMALL_WORLD)) {
        check(false, "a new game");
        return;
    }
    game.state.score = 4000;        // a test's score, not from play: the proof is not replayed here
    check(game_buy(&game, UPGRADE_REWARD_PLAYER, &bought) == STEP_OK && bought && game.state.score == 2000
          && game.state.levels[UPGRADE_REWARD_PLAYER] == 1 && game.log.purchases == 1, "an upgrade is bought, and logged");
    check(game_buy(&game, UPGRADE_REWARD_MACHINES, &bought) == STEP_OK && !bought && game.state.score == 2000
          && game.log.purchases == 1, "one the score cannot pay is not, and leaves no trace");
    game_free(&game);

    check(game_new(&game, &(new_world_t){ .mode = MODE_CREATIVE, .side_bits = 7 }), "a creative game");
    game.state.score = 1000000;
    check(game_buy(&game, UPGRADE_CAPACITY, &bought) == STEP_OK && !bought && game.log.purchases == 0, "creative buys nothing");
    game_free(&game);

    // a file whose proof buys an upgrade that does not exist is refused
    uint8_t *bytes;
    size_t len;
    game_t loaded;
    check(game_new(&game, &SMALL_WORLD) && log_purchase(&game.log, UPGRADE_COUNT) && game_to_bytes(&game, &bytes, &len),
          "a proof buying an unknown upgrade");
    check(game_from_bytes(&loaded, bytes, len) != nullptr, "is refused");
    free(bytes);
    game_free(&game);
}


// proof files: a proof exported and loaded is replayed to the same game; anything else is refused
static void test_proof_files(void)
{
    game_t game, loaded;
    if (!game_new(&game, &SMALL_WORLD)) {
        check(false, "a new game");
        return;
    }
    game.speed = SPEED_FAST;
    uint8_t *bytes = nullptr, *world_bytes = nullptr;
    size_t len = 0, world_len = 0;
    check(play(&game, 2000, 21) && game_proof_to_bytes(&game, &bytes, &len) && game_to_bytes(&game, &world_bytes, &world_len)
          && len < world_len, "a proof exported (smaller than the world file: no world, no header)");
    const char *error = game_from_proof_bytes(&loaded, bytes, len);
    check(error == nullptr && automata_hash(loaded.automata) == automata_hash(game.automata)
          && play_state_equal(&loaded.state, &game.state) && log_steps(&loaded.log) == log_steps(&game.log)
          && loaded.mode == game.mode && loaded.start_len == game.start_len && memcmp(loaded.start, game.start, game.start_len) == 0,
          error ? error : "loaded: replayed to the same world, state of play and log");
    slot_result_t r;
    check(game_slot(&loaded, INPUT_UP, &r) == STEP_OK && r.acted, "and it goes on as a game");
    game_free(&loaded);

    check(game_from_proof_bytes(&loaded, world_bytes, world_len) != nullptr, "a world file is not a proof file");
    check(game_from_bytes(&loaded, bytes, len) != nullptr, "nor a proof file a world file");
    bytes[len / 2] ^= 0x10;
    check(game_from_proof_bytes(&loaded, bytes, len) != nullptr, "a damaged proof is refused");
    free(bytes);
    free(world_bytes);

    check(log_purchase(&game.log, UPGRADE_COUNT) && game_proof_to_bytes(&game, &bytes, &len)
          && game_from_proof_bytes(&loaded, bytes, len) != nullptr, "and one buying an upgrade that does not exist");
    free(bytes);

    const char *path = "build/test_proof.eskp";
    game_t creative;
    check(game_new(&creative, &(new_world_t){ .mode = MODE_CREATIVE, .side_bits = 7 }) && play(&creative, 500, 22)
          && game_save_proof(&creative, path) == nullptr && game_load_proof(&loaded, path) == nullptr
          && loaded.mode == MODE_CREATIVE && automata_hash(loaded.automata) == automata_hash(creative.automata),
          "a creative proof, through a file");
    remove(path);
    game_free(&loaded);
    game_free(&creative);
    game_free(&game);
}


// saving and loading: everything comes back, and the loaded game goes on as the original
static void test_save_load(void)
{
    game_t game, loaded;
    if (!game_new(&game, &SMALL_WORLD)) {
        check(false, "a new game");
        return;
    }
    game.speed = SPEED_FAST;
    game.played_ms = 3723000;
    game.state.score = 5000;
    game.state.won = true;
    bool bought;
    const char *path = "build/test_world.eskw";
    const char *error = play(&game, 1000, 3) && game_buy(&game, UPGRADE_CAPACITY, &bought) == STEP_OK && bought && play(&game, 1000, 5)
                            ? game_save(&game, path)
                            : "play failed";
    check(error == nullptr, error ? error : "a game is saved");
    error = game_load(&loaded, path);
    check(error == nullptr, error ? error : "and loaded");
    if (error != nullptr) {
        game_free(&game);
        return;
    }
    check(automata_hash(loaded.automata) == automata_hash(game.automata) && play_state_equal(&loaded.state, &game.state)
          && loaded.mode == game.mode && loaded.speed == game.speed && loaded.played_ms == game.played_ms
          && loaded.log.count == game.log.count
          && memcmp(loaded.log.tokens, game.log.tokens, game.log.count * sizeof *game.log.tokens) == 0
          && loaded.start_len == game.start_len && memcmp(loaded.start, game.start, game.start_len) == 0,
          "with its world, state of play (score, upgrades, goal), mode, speed, time played and proof");
    loaded.slots = game.slots;
    loaded.forward = game.forward;
    check(play(&game, 1000, 9) && play(&loaded, 1000, 9) && automata_hash(loaded.automata) == automata_hash(game.automata)
          && play_state_equal(&loaded.state, &game.state), "the loaded game goes on exactly as the original");
    game_free(&loaded);
    remove(path);

    // damaged files are refused: every byte changed, the file cut short, other rules
    uint8_t *bytes;
    size_t len;
    if (!game_to_bytes(&game, &bytes, &len)) {
        check(false, "a game to bytes");
        game_free(&game);
        return;
    }
    bool refused = true;
    for (size_t i = 0; i < len && refused; i++) {
        bytes[i] ^= 0x41;
        refused = game_from_bytes(&loaded, bytes, len) != nullptr;
        bytes[i] ^= 0x41;
    }
    check(refused, "a file with any byte changed is refused");
    for (size_t cut = 0; cut < len && refused; cut += 1 + cut / 8) refused = game_from_bytes(&loaded, bytes, cut) != nullptr;
    check(refused, "a file cut short is refused");
    check(game_from_bytes(&loaded, bytes, len) == nullptr, "the file itself is taken");
    game_free(&loaded);

    // the game rules are the header's first value (after the magic, the version, and the
    // section's type and length); another one, with a matching checksum, is refused
    bytes[14] = GAME_RULES + 1;
    uint64_t h = 0xcbf29ce484222325;
    for (size_t i = 0; i < len - 8; i++) h = (h ^ bytes[i]) * 0x100000001b3;
    for (int i = 0; i < 8; i++) bytes[len - 8 + i] = (uint8_t)(h >> (8 * i));
    const char *why = game_from_bytes(&loaded, bytes, len);
    check(why != nullptr && strstr(why, "rules") != nullptr, "a file made under other rules is refused, and says so");
    char expected[64];
    snprintf(expected, sizeof expected, "game v%u", GAME_RULES + 1);
    check(why != nullptr && strstr(why, expected) != nullptr, "the refusal names the versions, written as v3");
    free(bytes);
    game_free(&game);
}


int main(void)
{
    test_log();
    test_new();
    test_slots();
    test_score();
    test_proof_and_recovery();
    test_branch();
    test_upgrades();
    test_proof_files();
    test_save_load();

    if (failures > 0) {
        fprintf(stderr, "game: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("game: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
