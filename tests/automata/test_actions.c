/*
    Tests for automata/internal/actions, through the public interface: hand-made worlds, the
    player's actions on them, and the world they leave. The expected worlds are the evaluator's.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


static const setup_t SETUP = { .origin = { 1u << 15, 1u << 15 }, .border = 4, .side_bits = 16, .background = T_EMPTY };

// the top left corner of the last world created (its player lands on the origin)
static pos_t corner;
// the events of the last action
static events_t last_events;


/*
    Creates an automata from text (one '@' in it, so the start is placed with the player on the
    origin) and carries out the actions in `keys`, one letter each: < > ^ v.
*/
static uint64_t budget = UINT64_MAX;     // the spawn budget of every action run() carries out
static rules_t rules = RULES_NORMAL;     // the rules of every action run() carries out


static automata_t *run(setup_t setup, const char *text, const char *keys)
{
    size_t w = strcspn(text, "\n"), h = 1;
    for (const char *c = text; *c != '\0'; c++) h += *c == '\n' && c[1] != '\0';
    tile_t *start = calloc(w * h, sizeof *start);
    size_t i = 0, player = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c == '\n') continue;
        if (*c == '@') player = i;
        start[i++] = tile_from_letter(*c);
    }
    automata_t *a = automata_create(setup, CACHE_OFF, w, h, start);
    free(start);
    corner = (pos_t){ setup.origin.x - (coord_t)(player % w), setup.origin.y - (coord_t)(player / w) };
    for (const char *k = keys; a != nullptr && *k != '\0'; k++) {
        dir_t d = *k == '<' ? DIR_LEFT : *k == '>' ? DIR_RIGHT : *k == '^' ? DIR_UP : DIR_DOWN;
        if (automata_step_action(a, d, rules, budget, &last_events) != STEP_OK) {
            automata_free(a);
            return nullptr;
        }
    }
    return a;
}


// whether the world, read in the rows and columns of `expected` from the corner, is `expected`
static bool world_is(const automata_t *a, const char *expected)
{
    size_t x = 0, y = 0;
    for (const char *c = expected; *c != '\0'; c++) {
        if (*c == '\n') {
            x = 0;
            y++;
            continue;
        }
        pos_t pos = { corner.x + (coord_t)x, corner.y + (coord_t)y };
        if (tile_letter(automata_get(a, pos)) != *c) return false;
        x++;
    }
    return true;
}


static void expect(const char *what, const char *before, const char *keys, const char *after)
{
    automata_t *a = run(SETUP, before, keys);
    check(a != nullptr && world_is(a, after), what);
    automata_free(a);
}


static void test_step_and_push(void)
{
    expect("a step onto an empty cell", "@.M", ">", ".@M");
    check(last_events.player_moved, "a step moves the player");
    expect("a push moves exactly one tile", "@M.", ">", ".@M");
    expect("a score block can be pushed", "@S.", ">", ".@S");
    expect("a bonded tile is pushed out of its body", "@M.\n.B.", ">", ".@M\n.B.");
    expect("a step jumps a warp corridor", "@..\n.W.", ">", "..@\n.W.");
    expect("a push into a full cell fails", "@MM", ">", "@MM");
    check(!last_events.player_moved, "and the player stays");
}


// whether the last action destroyed and created exactly these tiles (one letter per tile)
static bool events_are(const char *destroyed, const char *created)
{
    uint64_t d[T_COUNT] = { 0 }, c[T_COUNT] = { 0 };
    for (const char *t = destroyed; *t != '\0'; t++) d[tile_from_letter(*t)]++;
    for (const char *t = created; *t != '\0'; t++) c[tile_from_letter(*t)]++;
    for (tile_t t = 0; t < T_COUNT; t++) {
        if (last_events.destroyed[t] != d[t] || last_events.created[t] != c[t]) return false;
    }
    return true;
}


static void test_fusion(void)
{
    expect("a pushed fusion block destroys its near victim", "@FM.", ">", ".@F.");
    check(events_are("M", ""), "one M destroyed");
    expect("and turns the far victim into the recipe product", "@FMM", ">", ".@FN");
    check(events_are("MM", "N"), "the near M destroyed, the far M converted");
    expect("a fusion block that destroys corrosion becomes a score block", "@FC.", ">", ".@S.");
    check(events_are("CF", "S"), "C destroyed, F turned into S");
    expect("destroying a score block is counted (the engine's score)", "@FS.", ">", ".@F.");
    check(events_are("S", ""), "one S destroyed");
    expect("a fusion block cannot fuse another one: the push fails", "@FF.", ">", "@FF.");
    check(events_are("", ""), "nothing destroyed");
}


static void test_grab(void)
{
    automata_t *a = run(SETUP, "@MM", ">");
    pos_t at;
    check(a != nullptr && automata_grab(a, &at) && pos_equal(at, (pos_t){ corner.x + 1, corner.y }),
          "a failed push grabs the tile");
    check(a != nullptr && automata_step_action(a, DIR_RIGHT, RULES_NORMAL, UINT64_MAX, &last_events) == STEP_OK
          && automata_grab(a, &at), "repeating the failed push keeps the grab");
    automata_free(a);

    a = run(SETUP, "@MM", "><");
    check(a != nullptr && !automata_grab(a, nullptr), "any other action ends the grab");
    automata_free(a);

    a = run(SETUP, "@S#", ">");
    check(a != nullptr && !automata_grab(a, nullptr) && world_is(a, "@S#"), "an immovable tile is never grabbed");
    automata_free(a);

    a = run(SETUP, "@.MM\n.W..", ">");
    check(a != nullptr && !automata_grab(a, nullptr) && world_is(a, "@.MM\n.W.."),
          "a tile across warp space is never grabbed");
    automata_free(a);
}


static void test_pull(void)
{
    expect("pulling a tile backwards: it takes the player's old cell", "MM@.", "<>", "M.M@");
    expect("pulling sideways", "MM@.\n....", "<v", "M...\n.M@.");
    expect("a pulled tile leaves its body", "MB@.", "<>", "M.B@");
    expect("a pull into a full cell is blocked", "MM@M", "<>", "MM@M");
    automata_t *a = run(SETUP, "MM@M", "<>");
    check(a != nullptr && !automata_grab(a, nullptr), "and the grab is gone");
    automata_free(a);
    expect("a pull across warp space breaks: the player jumps alone", "MM@..\n...W.", "<>", "MM..@\n...W.");

    expect("a generator pulled away from matter spawns matter", "MG@.", "<>", "MMG@");
    check(last_events.spawns == 1 && last_events.created[T_MATTER] == 1, "one spawn counted");
    expect("not from warp space", "MG@.\n.W..", "<>", "M.G@\n.W..");
    budget = 0;
    expect("not over the budget", "MG@.", "<>", "M.G@");
    check(last_events.spawns == 0, "no spawn counted");
    budget = UINT64_MAX;
}


static void test_creative(void)
{
    rules = RULES_CREATIVE;
    expect("creative: the player's generator copies any regular tile", "SG@.", "<>", "SSG@");
    check(last_events.created[T_SCORE] == 1 && last_events.spawns == 0, "counted as created, not as a spawn");
    expect("fusion blocks too", "FG@.", "<>", "FFG@");
    budget = 0;
    expect("matter too, and without a budget", "MG@.", "<>", "MMG@");
    check(last_events.spawns == 0, "a copy is no spawn");
    budget = UINT64_MAX;
    expect("but never the border", "#G@.", "<>", "#.G@");
    expect("and not from warp space", "SG@.\n.W..", "<>", "S.G@\n.W..");
    expect("an immovable tile is still never grabbed: the player just steps away", "SS@.", "<>", "SS.@");
    rules = RULES_NORMAL;
    expect("the normal rules copy only matter", "SG@.", "<>", "S.G@");
}


static void test_border(void)
{
    // the band covers the four outermost cells on each side, so the player stands right at it
    setup_t near_band = SETUP;
    near_band.origin = (pos_t){ 4, 100 };
    automata_t *a = run(near_band, "@", "<");
    check(a != nullptr && pos_equal(automata_player(a), near_band.origin) && !automata_grab(a, nullptr),
          "a push into the border band fails, and the border is not grabbed");
    automata_free(a);
}


int main(void)
{
    test_step_and_push();
    test_fusion();
    test_grab();
    test_pull();
    test_creative();
    test_border();

    if (failures > 0) {
        fprintf(stderr, "actions: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("actions: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
