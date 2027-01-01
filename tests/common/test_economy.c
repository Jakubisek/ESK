/*
    Tests for engines/common/economy and the economy in games: the starting score, rewards and
    their upgrades, the cost of matter and the all-or-nothing budget, survival's moves and its
    end, the goal, and purchases replayed by the proof and by rewinding.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "engines/common/economy.h"
#include "engines/common/game.h"
#include "engines/common/rewind.h"
#include "engines/common/save.h"
#include "engines/common/text.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


// a game whose world starts as the text (one row), with the player at the middle of a 2^7 world
static bool game_of(game_t *game, game_mode_t mode, const char *row)
{
    size_t w = strlen(row);
    tile_t tiles[64];
    for (size_t i = 0; i < w; i++) tiles[i] = tile_from_letter(row[i]);
    setup_t setup = { .origin = { 64, 64 }, .border = 0, .side_bits = 7, .background = T_EMPTY };
    return game_from_start(game, mode, setup, w, 1, tiles);
}


// a game of a machine from tests/worlds, in a mode, in a borderless 2^7 world
static bool game_of_file(game_t *game, game_mode_t mode, const char *path)
{
    uint8_t *text;
    size_t len, w, h;
    tile_t *tiles = nullptr;
    if (!file_read(path, &text, &len)) return false;
    bool ok = text_parse((const char *)text, len, &w, &h, &tiles) == nullptr;
    free(text);
    setup_t setup = { .origin = { 64, 64 }, .border = 0, .side_bits = 7, .background = T_EMPTY };
    ok = ok && game_from_start(game, mode, setup, w, h, tiles);
    free(tiles);
    return ok;
}


// a slot with an input
static bool slot(game_t *game, input_t input, slot_result_t *r)
{
    return game_slot(game, input, r) == STEP_OK;
}


// the starting score, the cost of matter, rewards and their upgrades
static void test_rules(void)
{
    check(economy_start(MODE_FREEPLAY).score == ECONOMY_START_SCORE && economy_start(MODE_SURVIVAL).score == ECONOMY_START_SCORE
          && economy_start(MODE_CREATIVE).score == 0, "freeplay and survival start with a score, creative without");
    play_state_t state = { 0 };
    check(economy_matter_cost(&state, 0) == 1 && economy_matter_cost(&state, 50) == 1 && economy_matter_cost(&state, 51) == 2
          && economy_matter_cost(&state, 101) == 3, "matter costs 1 up to 50 blocks, 2 from 51, 3 from 101");
    check(economy_blocks_to_dearer(&state, 0) == 51 && economy_blocks_to_dearer(&state, 1) == 50
          && economy_blocks_to_dearer(&state, 50) == 1 && economy_blocks_to_dearer(&state, 51) == 50
          && economy_blocks_to_dearer(&state, 60) == 41, "the blocks left until matter costs one more");
    uint64_t huge = (uint64_t)1 << 60, left = economy_blocks_to_dearer(&state, huge);
    check(economy_blocks_to_dearer(&state, UINT64_MAX) <= ECONOMY_CAPACITY && left <= ECONOMY_CAPACITY
          && economy_matter_cost(&state, huge + left - 1) == economy_matter_cost(&state, huge)
          && economy_matter_cost(&state, huge + left) == economy_matter_cost(&state, huge) + 1,
          "even in a huge world, the count left is small and right");
    state.levels[UPGRADE_CAPACITY] = 1;
    check(economy_matter_cost(&state, 70) == 1 && economy_matter_cost(&state, 71) == 2, "a capacity level: 20 blocks more");
    state.levels[UPGRADE_REWARD_PLAYER] = 2;
    state.levels[UPGRADE_REWARD_MACHINES] = 3;
    check(economy_reward(&state, true) == 1200 && economy_reward(&state, false) == 1300, "the two rewards, upgraded apart");

    game_t game;
    slot_result_t r;
    check(game_of(&game, MODE_FREEPLAY, "@FS.") && (game.state.levels[UPGRADE_REWARD_PLAYER] = 2, slot(&game, INPUT_RIGHT, &r))
          && r.action.destroyed[T_SCORE] == 1 && game.state.score == ECONOMY_START_SCORE + 1200,
          "the player's push pays the player's reward");
    game_free(&game);
}


// a generator pulled away from matter: the matter costs, and nothing is made without the score
static void test_pull(void)
{
    game_t game;
    slot_result_t r;
    // "MG@.": a push into the generator (held by the matter) grabs it, a step back pulls it
    check(game_of(&game, MODE_FREEPLAY, "MG@.") && slot(&game, INPUT_LEFT, &r) && slot(&game, INPUT_RIGHT, &r)
          && r.action.spawns == 1 && game.state.score == ECONOMY_START_SCORE - 1, "a pulled generator's matter costs 1");
    game_free(&game);
    check(game_of(&game, MODE_FREEPLAY, "MG@.") && (game.state.score = 0, slot(&game, INPUT_LEFT, &r))
          && slot(&game, INPUT_RIGHT, &r) && r.action.spawns == 0 && r.action.player_moved && game.state.score == 0,
          "without score the pull still happens, but makes nothing");
    game_free(&game);
    check(game_of(&game, MODE_CREATIVE, "SG@.") && slot(&game, INPUT_LEFT, &r) && slot(&game, INPUT_RIGHT, &r)
          && r.action.created[T_SCORE] == 1 && game.state.score == 0, "creative copies anything, for nothing");
    game_free(&game);
}


// survival: every move costs 1, a 0 loses the world, and a lost world takes no more steps
static void test_survival(void)
{
    game_t game;
    slot_result_t r;
    check(game_of(&game, MODE_SURVIVAL, "MG@..") && slot(&game, INPUT_RIGHT, &r) && game.state.score == ECONOMY_START_SCORE - 1,
          "a move costs 1");
    check(slot(&game, INPUT_LEFT, &r) && slot(&game, INPUT_LEFT, &r) && game.state.score == ECONOMY_START_SCORE - 2,
          "a push into the held generator (a grab) is free");
    check(slot(&game, INPUT_RIGHT, &r) && r.action.spawns == 1 && game.state.score == ECONOMY_START_SCORE - 2 - 1 - 1,
          "a pull pays its matter and its move");
    game_free(&game);

    check(game_of(&game, MODE_SURVIVAL, "MG@..") && (game.state.score = 2, slot(&game, INPUT_LEFT, &r))
          && slot(&game, INPUT_RIGHT, &r) && r.action.spawns == 1 && game.state.score == 0 && game_lost(&game),
          "the last score spent: the world is lost");
    uint64_t steps = log_steps(&game.log);
    check(slot(&game, INPUT_LEFT, &r) && !r.acted && !r.ticked && log_steps(&game.log) == steps, "and takes no more steps");
    game_free(&game);

    check(game_of(&game, MODE_SURVIVAL, "MG@..") && (game.state.score = 1, slot(&game, INPUT_LEFT, &r))
          && slot(&game, INPUT_RIGHT, &r) && r.action.spawns == 0 && game.state.score == 0,
          "a pull keeps the move's 1 back: no matter, and the move takes the last point");
    game_free(&game);
}


// a machine's ticks: each pays its matter (as much as the score allows, or none) and gets its score blocks' reward
static void test_ticks(void)
{
    game_t game;
    slot_result_t r;
    if (!game_of_file(&game, MODE_FREEPLAY, "tests/worlds/machines/3t_score_v2.txt")) {
        check(false, "the score machine");
        return;
    }
    game.speed = SPEED_FAST;
    bool accounted = true;
    uint64_t spawned = 0, destroyed = 0;
    for (int i = 0; i < 2000; i++) {
        play_state_t before = game.state;
        uint64_t cost = economy_matter_cost(&before, economy_blocks(game.automata));
        if (!slot(&game, INPUT_NONE, &r)) break;
        if (!r.ticked) continue;
        uint64_t expected = before.score - r.tick.spawns * cost + r.tick.destroyed[T_SCORE] * economy_reward(&before, false);
        accounted = accounted && game.state.score == expected && r.tick.spawns * cost <= before.score;
        spawned += r.tick.spawns;
        destroyed += r.tick.destroyed[T_SCORE];
    }
    check(accounted && spawned > 0 && destroyed > 0, "every tick pays its matter at the cost before it, and gets its reward");
    uint64_t hash;
    play_state_t replayed;
    check(game_replay(game.start, game.start_len, game.mode, &game.log, &hash, &replayed)
          && hash == automata_hash(game.automata) && play_state_equal(&replayed, &game.state), "and the proof replays it");
    game_free(&game);

    check(game_of_file(&game, MODE_FREEPLAY, "tests/worlds/machines/3t_score_v2.txt"), "the machine again");
    game.state.score = 0;
    bool none = true;
    int broke = 0;          // ticks begun without score
    for (int i = 0; i < 400; i++) {
        bool zero = game.state.score == 0;
        if (!slot(&game, INPUT_NONE, &r)) break;
        if (!r.ticked || !zero) continue;
        broke++;
        none = none && r.tick.spawns == 0;
    }
    check(none && broke > 0, "a tick begun without score makes no matter (all or nothing)");
    game_free(&game);
}


// the goal: reached once, and it stays reached
static void test_goal(void)
{
    game_t game;
    slot_result_t r;
    check(game_of(&game, MODE_FREEPLAY, "@FSS.") && (game.state.score = ECONOMY_GOAL - 500, slot(&game, INPUT_RIGHT, &r))
          && r.goal && game.state.won, "the goal is reached");
    check(slot(&game, INPUT_NONE, &r) && !r.goal && game.state.won, "once");
    game_free(&game);
    check(game_of(&game, MODE_CREATIVE, "@FS.") && (game.state.score = ECONOMY_GOAL, slot(&game, INPUT_RIGHT, &r)) && !game.state.won,
          "creative has no goal");
    game_free(&game);
}


// score made by pushing a fusion block along a row of score blocks
static bool earn(game_t *game, int pushes)
{
    slot_result_t r;
    for (int i = 0; i < pushes; i++) {
        if (!slot(game, INPUT_RIGHT, &r)) return false;
    }
    return true;
}


// purchases with score earned in the game: the proof replays them, a rewind passes them
static void test_purchases(void)
{
    game_t game;
    bool bought;
    check(game_of(&game, MODE_FREEPLAY, "@FSSSSSSSSSS.") && earn(&game, 5) && game.state.score >= 3000, "score earned");
    uint64_t score = game.state.score;
    check(game_buy(&game, UPGRADE_CAPACITY, &bought) == STEP_OK && bought && game.state.score == score - 2000, "an upgrade bought");
    check(earn(&game, 3), "played on");
    uint64_t hash;
    play_state_t replayed;
    check(game_replay(game.start, game.start_len, game.mode, &game.log, &hash, &replayed)
          && hash == automata_hash(game.automata) && play_state_equal(&replayed, &game.state)
          && replayed.levels[UPGRADE_CAPACITY] == 1, "the proof replays the purchase");
    uint8_t *bytes;
    size_t len;
    game_t from_proof;
    check(game_proof_to_bytes(&game, &bytes, &len) && game_from_proof_bytes(&from_proof, bytes, len) == nullptr
          && play_state_equal(&from_proof.state, &game.state), "and so does an exported proof");
    free(bytes);
    game_free(&from_proof);

    rewind_t ladder;
    seek_t seek;
    check(rewind_init(&ladder, &game, REWIND_MAX_BYTES), "a ladder");
    seek_start(&seek, &game);
    seek_move(&seek, &game, -5);        // before the purchase: back over the last 3 pushes, the purchase and one push
    while (!seek_run(&seek, &game, &ladder, UINT64_MAX)) {}
    step_log_t before;
    bool ok = log_copy(&before, &game.log, seek.at) && game_replay(game.start, game.start_len, game.mode, &before, &hash, &replayed);
    log_free(&before);
    check(ok && seek.at == 4 && seek.at_state.levels[UPGRADE_CAPACITY] == 0 && play_state_equal(&seek.at_state, &replayed),
          "rewound past it: the upgrade is not bought there");
    seek_move(&seek, &game, 2);
    while (!seek_run(&seek, &game, &ladder, UINT64_MAX)) {}
    char words[64];
    rewind_describe(&seek, &game, words, sizeof words);
    check(seek.at_state.levels[UPGRADE_CAPACITY] == 1 && strcmp(words, "bought block capacity") == 0,
          "and forward again: bought, and told so");
    seek_free(&seek);
    rewind_free(&ladder);
    game_free(&game);
}


// a seek to a step of a game, described
static bool described(seek_t *seek, const game_t *game, rewind_t *ladder, uint64_t steps, const char *expected)
{
    seek_move(seek, game, (int64_t)steps - (int64_t)seek->target);
    while (!seek_run(seek, game, ladder, UINT64_MAX)) {}
    char words[64];
    rewind_describe(seek, game, words, sizeof words);
    if (strcmp(words, expected) != 0) fprintf(stderr, "step %llu: \"%s\"\n", (unsigned long long)steps, words);
    return strcmp(words, expected) == 0;
}


// rewinding tells the step into the state shown in plain words
static void test_describe(void)
{
    game_t game;
    slot_result_t r;
    rewind_t ladder;
    seek_t seek;
    // a grab of the generator held by the matter, a pull (making matter), a move, a blocked move, then ticks
    bool ok = game_of(&game, MODE_FREEPLAY, "MG@..") && slot(&game, INPUT_LEFT, &r) && slot(&game, INPUT_RIGHT, &r)
              && slot(&game, INPUT_UP, &r) && slot(&game, INPUT_DOWN, &r) && slot(&game, INPUT_LEFT, &r);
    for (int i = 0; ok && i < 60; i++) ok = slot(&game, INPUT_NONE, &r);
    check(ok && rewind_init(&ladder, &game, REWIND_MAX_BYTES), "a game with a grab, a pull and moves");
    seek_start(&seek, &game);
    check(described(&seek, &game, &ladder, 0, "the start"), "the start");
    check(described(&seek, &game, &ladder, 1, "grab left"), "a grab");
    check(described(&seek, &game, &ladder, 2, "pull right"), "a pull");
    check(described(&seek, &game, &ladder, 3, "move up"), "a move");
    check(described(&seek, &game, &ladder, 6, "world update"), "a tick");
    check(described(&seek, &game, &ladder, rewind_steps(&game), "world update"), "the present, from its log");
    seek_free(&seek);
    rewind_free(&ladder);
    game_free(&game);
}


int main(void)
{
    test_rules();
    test_pull();
    test_survival();
    test_ticks();
    test_goal();
    test_purchases();
    test_describe();

    if (failures > 0) {
        fprintf(stderr, "economy: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("economy: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
