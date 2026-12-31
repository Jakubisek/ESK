/*
    Tests for engines/common/text: reading worlds written as text (and refusing what is not
    one), text worlds as games, and writing them back.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "engines/common/game.h"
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


// parsing: spacing ignored, short rows padded, every refusal with its reason
static void test_parse(void)
{
    const char *text = "P N\r\nM@\n\nB\n";
    size_t w, h;
    tile_t *t;
    const char *error = text_parse(text, strlen(text), &w, &h, &t);
    check(error == nullptr && w == 2 && h == 4 && t[0] == T_POS && t[1] == T_NEG && t[2] == T_MATTER && t[3] == T_PLAYER
          && t[4] == T_EMPTY && t[5] == T_EMPTY && t[6] == T_BOND && t[7] == T_EMPTY,
          "spaces and carriage returns are ignored, short and empty rows are padded");
    if (error == nullptr) free(t);

    error = text_parse("P.N/M@", 6, &w, &h, &t);
    check(error == nullptr && w == 3 && h == 2 && t[0] == T_POS && t[2] == T_NEG && t[3] == T_MATTER && t[4] == T_PLAYER,
          "a slash ends a row, as a line's end does");
    if (error == nullptr) free(t);

    error = text_parse("MM\n", 3, &w, &h, &t);
    check(error == nullptr && w == 2 && h == 2 && t[0] == T_PLAYER && t[2] == T_MATTER, "a missing player gets a row above");
    if (error == nullptr) free(t);

    static const struct { const char *text, *why; } BAD[] = {
        { "M?M", "unknown letter (?)" }, { "@#", "border" }, { "@.@", "more than one player" }, { " \n\n", "any tiles" },
    };
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        error = text_parse(BAD[i].text, strlen(BAD[i].text), &w, &h, &t);
        check(error != nullptr && strstr(error, BAD[i].why) != nullptr, BAD[i].why);
    }
}


// a text world: creative, full size, the player at the middle; written back as it was read
static void test_world(void)
{
    const char *text = "F...M\n.....\n..@..\n.....\nM...G\n";
    game_t game;
    const char *error = game_from_text(&game, text, strlen(text));
    check(error == nullptr, error ? error : "a text world");
    if (error != nullptr) return;
    setup_t setup = automata_setup(game.automata);
    pos_t p = automata_player(game.automata);
    check(game.mode == MODE_CREATIVE && setup.side_bits == TEXT_WORLD_BITS && setup.border == 0 && setup.background == T_EMPTY
          && p.x == 1u << (TEXT_WORLD_BITS - 1) && p.y == p.x, "creative, full size, no border, empty, the player at the middle");
    char *out;
    size_t len;
    check(game_to_text(&game, &out, &len) && len == strlen(text) && strcmp(out, text) == 0, "written back exactly as read");
    free(out);

    // the world changes, and goes to a file and back
    slot_result_t r;
    bool ok = game_slot(&game, INPUT_LEFT, &r) == STEP_OK && game_slot(&game, INPUT_UP, &r) == STEP_OK;
    const char *path = "build/test_text_world.txt";
    error = ok ? game_save_text(&game, path) : "the game did not run";
    check(error == nullptr, error ? error : "saved as text");
    game_t loaded;
    error = game_load_text(&loaded, path);
    check(error == nullptr, error ? error : "and loaded");
    if (error == nullptr) {
        char *a, *b;
        size_t la, lb;
        check(game_to_text(&game, &a, &la) && game_to_text(&loaded, &b, &lb) && la == lb && memcmp(a, b, la) == 0,
              "with the same tiles");
        free(a);
        free(b);
        game_free(&loaded);
    }
    remove(path);
    game_free(&game);
}


int main(void)
{
    test_parse();
    test_world();

    if (failures > 0) {
        fprintf(stderr, "text: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("text: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
