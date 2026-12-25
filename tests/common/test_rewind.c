/*
    Tests for engines/common/rewind: the ladder of snapshots (taken as the game goes, trimmed to
    its budget, shared with a branch), seeking to any past state (in any order, in pieces of a
    time budget) and going on from one.
*/
#include <stdio.h>
#include <stdlib.h>

#include "automata/automata.h"
#include "engines/common/game.h"
#include "engines/common/rewind.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


static const new_world_t SMALL_WORLD = { .mode = MODE_FREEPLAY, .side_bits = 7, .border = false, .background = T_EMPTY };


// a random session, noted in the ladder as if each slot took a fortieth of the spacing
static bool play(game_t *game, rewind_t *r, unsigned count, unsigned seed)
{
    static const input_t INPUTS[] = { INPUT_NONE, INPUT_NONE, INPUT_UP, INPUT_DOWN, INPUT_LEFT, INPUT_RIGHT, INPUT_FORWARD };
    slot_result_t result;
    for (unsigned i = 0; i < count; i++) {
        seed = seed * 1103515245 + 12345;
        if (game_slot(game, INPUTS[(seed >> 16) % 7], &result) != STEP_OK) return false;
        rewind_note(r, game, r->spacing_ns / 40);
    }
    return true;
}


// the hash and score of the world after the first steps of a game, replayed from its start
static bool state_at(const game_t *game, uint64_t steps, uint64_t *hash, play_state_t *state)
{
    step_log_t log;
    if (!log_copy(&log, &game->log, steps)) return false;
    bool ok = game_replay(game->start, game->start_len, game->mode, &log, hash, state);
    log_free(&log);
    return ok;
}


// seeks to a state, as long as it takes, and checks the world shown against a replay
static bool seek_matches(seek_t *s, const game_t *game, rewind_t *r, uint64_t steps)
{
    seek_move(s, game, (int64_t)steps - (int64_t)s->target);
    for (int i = 0; i < 1000000 && !seek_run(s, game, r, UINT64_MAX); i++) {}
    uint64_t hash;
    play_state_t state;
    return s->at == steps && state_at(game, steps, &hash, &state) && automata_hash(seek_world(s, game)) == hash
           && play_state_equal(&s->at_state, &state);
}


// seeking: back, forward, to the start and the present, by steps and to the limits
static void test_seek(void)
{
    game_t game;
    rewind_t r;
    check(game_new(&game, &SMALL_WORLD) && rewind_init(&r, &game, REWIND_MAX_BYTES), "a new game and its ladder");
    game.speed = SPEED_FAST;
    check(play(&game, &r, 2000, 3) && r.count > 10 && r.points[0].steps == 0, "snapshots are taken as the game goes");
    bool ordered = true;
    for (size_t i = 1; i < r.count; i++) ordered = ordered && r.points[i - 1].steps < r.points[i].steps;
    check(ordered, "in the order of their steps");

    uint64_t end = rewind_steps(&game);
    seek_t s;
    seek_start(&s, &game);
    check(seek_run(&s, &game, &r, 0) && seek_world(&s, &game) == game.automata, "a seek starts at the present, showing the game's world");
    check(seek_matches(&s, &game, &r, end - 1), "one step back");
    check(seek_matches(&s, &game, &r, end / 2), "far back");
    check(seek_matches(&s, &game, &r, end / 2 + 1), "one step forward");
    check(seek_matches(&s, &game, &r, end / 3), "back again");
    check(seek_matches(&s, &game, &r, 0), "to the start");
    check(seek_matches(&s, &game, &r, 3 * end / 4), "far forward");
    seek_move(&s, &game, -(int64_t)end * 4);
    check(s.target == 0, "moving back stops at the start");
    seek_move(&s, &game, (int64_t)end * 4);
    check(s.target == end && seek_run(&s, &game, &r, 0) && seek_world(&s, &game) == game.automata && s.at == end,
          "moving forward stops at the present, which is the game's own world");

    // in pieces: the world shown stays the last one reached until the replay gets there
    seek_move(&s, &game, -(int64_t)end / 2);
    int runs = 1;
    while (!seek_run(&s, &game, &r, 0) && runs < 100000) {
        runs++;
        check(s.shown == nullptr && s.at == end, "a replay in progress is not shown");
    }
    uint64_t hash;
    play_state_t state;
    check(runs > 1 && state_at(&game, s.target, &hash, &state) && automata_hash(seek_world(&s, &game)) == hash,
          "a seek in pieces gets there");
    check(automata_hash(game.automata) != 0 && rewind_steps(&game) == end, "the game is left as it was");
    seek_free(&s);
    rewind_free(&r);
    game_free(&game);
}


// a loaded game has only its start: seeking fills the ladder in as it replays
static void test_fill_in(void)
{
    game_t game;
    rewind_t played, loaded;
    check(game_new(&game, &SMALL_WORLD) && rewind_init(&played, &game, REWIND_MAX_BYTES), "a new game");
    game.speed = SPEED_FAST;
    check(play(&game, &played, 1000, 5), "played");
    check(rewind_init(&loaded, &game, REWIND_MAX_BYTES) && loaded.count == 1, "a ladder as after loading: only the start");
    loaded.spacing_ns = 0;      // a snapshot after every step replayed
    seek_t s;
    seek_start(&s, &game);
    check(seek_matches(&s, &game, &loaded, rewind_steps(&game) / 2) && loaded.count > 1, "seeking adds snapshots on the way");
    check(seek_matches(&s, &game, &loaded, rewind_steps(&game) / 4) && seek_matches(&s, &game, &loaded, rewind_steps(&game) - 3),
          "and seeks from them");
    seek_free(&s);
    rewind_free(&loaded);
    rewind_free(&played);
    game_free(&game);
}


// a ladder over its budget drops every other snapshot and doubles its spacing
static void test_trim(void)
{
    game_t game;
    rewind_t r;
    check(game_new(&game, &SMALL_WORLD) && rewind_init(&r, &game, 8 * game.start_len), "a ladder with room for about 8 snapshots");
    uint64_t spacing = r.spacing_ns;
    check(play(&game, &r, 3000, 9) && r.count <= 9 && r.spacing_ns > spacing && r.points[0].steps == 0,
          "it is trimmed, keeping the start, and its spacing grows");
    seek_t s;
    seek_start(&s, &game);
    check(seek_matches(&s, &game, &r, rewind_steps(&game) / 3), "and it still seeks");
    seek_free(&s);
    rewind_free(&r);
    game_free(&game);
}


// going on from a past state: a branch with its own log and a shared ladder; the original kept
static void test_resume(void)
{
    game_t game, branch;
    rewind_t r, branch_r;
    check(game_new(&game, &SMALL_WORLD) && rewind_init(&r, &game, REWIND_MAX_BYTES), "a new game");
    game.speed = SPEED_FAST;
    check(play(&game, &r, 2000, 13), "played");
    uint64_t end = rewind_steps(&game), end_hash = automata_hash(game.automata), mid = end / 2;
    seek_t s;
    seek_start(&s, &game);
    check(!seek_resume(&s, &game, &r, &branch, &branch_r), "at the present there is nothing to go on from");
    check(seek_matches(&s, &game, &r, mid), "a past state");
    uint64_t hash = automata_hash(seek_world(&s, &game));
    check(seek_resume(&s, &game, &r, &branch, &branch_r) && rewind_steps(&branch) == mid && automata_hash(branch.automata) == hash
          && s.shown == nullptr && s.at == mid, "the branch goes on from it, and the seek is at the branch's present");
    bool shared = branch_r.count > 0 && branch_r.points[branch_r.count - 1].steps <= mid;
    for (size_t i = 0; i < branch_r.count; i++) shared = shared && branch_r.points[i].snapshot->refs == 2;
    check(shared, "its ladder holds the snapshots up to there, shared");
    check(rewind_steps(&game) == end && automata_hash(game.automata) == end_hash, "the original is left as it was");

    play_state_t state;
    check(play(&branch, &branch_r, 500, 14) && game_replay(branch.start, branch.start_len, branch.mode, &branch.log, &hash, &state)
          && hash == automata_hash(branch.automata) && play_state_equal(&state, &branch.state), "the branch is played on, and its proof replays");
    seek_free(&s);
    seek_start(&s, &branch);
    check(seek_matches(&s, &branch, &branch_r, mid / 2) && seek_matches(&s, &branch, &branch_r, mid + 100),
          "seeking in the branch, before and after where it began");
    seek_free(&s);
    rewind_free(&r);            // the shared snapshots stay with the branch
    seek_start(&s, &branch);
    check(seek_matches(&s, &branch, &branch_r, mid / 3), "after the original's ladder is gone");
    seek_free(&s);
    rewind_free(&branch_r);
    game_free(&branch);
    game_free(&game);
}


int main(void)
{
    test_seek();
    test_fill_in();
    test_trim();
    test_resume();

    if (failures > 0) {
        fprintf(stderr, "rewind: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("rewind: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
