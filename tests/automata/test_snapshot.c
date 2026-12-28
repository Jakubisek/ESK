/*
    Tests for automata/internal/snapshot, through the public interface: small worlds and the
    exact bytes FORMAT.md says they encode to, those bytes decoded back, and broken snapshots
    that must be refused. The expected bytes are written out by hand, so every build (any chunk
    size) must produce and accept exactly them.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "automata/internal/state.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


// creates a world from text; a start with a player puts it on the origin
static automata_t *create(setup_t setup, const char *text)
{
    size_t w = strcspn(text, "\n"), h = 1;
    for (const char *c = text; *c != '\0'; c++) h += *c == '\n' && c[1] != '\0';
    tile_t *start = calloc(w * h, sizeof *start);
    size_t i = 0;
    for (const char *c = text; *c != '\0'; c++) {
        if (*c != '\n') start[i++] = tile_from_letter(*c);
    }
    automata_t *a = automata_create(setup, CACHE_OFF, w, h, start);
    free(start);
    return a;
}


// whether a world encodes to exactly these bytes
static bool encodes_to(const automata_t *a, const uint8_t *expected, size_t len)
{
    uint8_t *bytes = nullptr;
    size_t got = 0;
    if (a == nullptr || !automata_encode(a, &bytes, &got)) return false;
    bool same = got == len && memcmp(bytes, expected, len) == 0;
    if (!same) {
        fprintf(stderr, "    got:");
        for (size_t i = 0; i < got; i++) fprintf(stderr, " %02X", bytes[i]);
        fprintf(stderr, "\n");
    }
    free(bytes);
    return same;
}


static const setup_t PLAIN = { .origin = { 5, 7 }, .border = 0, .side_bits = 16, .background = T_EMPTY };


static void test_layout(void)
{
    automata_t *a = create(PLAIN, "@M");
    static const uint8_t example[] = { 0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B };
    check(encodes_to(a, example, sizeof example), "the example of FORMAT.md");
    automata_free(a);

    // two rows, the second two below the first; its stretches: x 5 (length 3, odd), gap to x 10
    setup_t s = PLAIN;
    s.border = 3;
    s.origin = (pos_t){ 300, 7 };
    a = create(s, "@.....\n......\nPNM..F");
    static const uint8_t rows[] = {
        0x02, 0x10, 0x00, 0x03, 0xAC, 0x02, 0x07, 0x00,     // border 3, origin (300, 7): 300 is AC 02
        0x02,                                               // two rows
        0x07, 0x01, 0xAC, 0x02, 0x01, 0x0B,                 // y 7: x 300, one cell: @
        0x02, 0x02,                                         // y 9 (7 + 2), two stretches
        0xAC, 0x02, 0x03, 0x23, 0x01,                       // x 300, three cells: P N | M (high bits 0)
        0x02, 0x01, 0x07,                                   // gap 2 (303 -> 305), one cell: F
    };
    check(encodes_to(a, rows, sizeof rows), "rows, stretches, gaps, an odd length and a two-byte number");
    automata_free(a);
}


static void test_background_and_grab(void)
{
    // in a matter world the matter is the background, and a carved empty cell is listed
    setup_t s = PLAIN;
    s.background = T_MATTER;
    automata_t *a = create(s, "@.M");
    static const uint8_t matter[] = { 0x02, 0x10, 0x01, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x0B };
    check(encodes_to(a, matter, sizeof matter), "a matter world lists its empty cells, not its matter");
    automata_free(a);

    // a failed push to the right grabs the M
    a = create(PLAIN, "@MM");
    events_t e;
    check(a != nullptr && automata_step_action(a, DIR_RIGHT, RULES_NORMAL, 0, &e) == STEP_OK, "the push fails and grabs");
    static const uint8_t grab[] = {
        0x02, 0x10, 0x00, 0x00, 0x05, 0x07,
        0x04, 0x06, 0x07,                                   // grabbed by a push right (3 + 1), at (6, 7)
        0x01, 0x07, 0x01, 0x05, 0x03, 0x1B, 0x01,
    };
    check(encodes_to(a, grab, sizeof grab), "the grab and its direction");
    automata_free(a);
}


// decodes bytes given as a list; nullptr if refused
static automata_t *decode(const uint8_t *bytes, size_t len)
{
    return automata_decode(bytes, len, CACHE_OFF);
}


#define BYTES(...) (const uint8_t[]){ __VA_ARGS__ }, sizeof (const uint8_t[]){ __VA_ARGS__ }


/*
    The tile values are the format's own, whatever the enum's order: every tile that can be
    listed is written as FORMAT.md numbers it (version 2), and read back as the same tile; a
    version 1 snapshot of the same world, with its own values, reads as the same world too.
*/
static void test_tile_values(void)
{
    automata_t *a = create(PLAIN, "@PNMFWBGSC");
    static const uint8_t values[] = {
        0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x0A,
        0x3B, 0x12, 0x57, 0x46, 0x98,                       // @ P | N M | F W | B G | S C, two per byte, low first
    };
    check(encodes_to(a, values, sizeof values), "every tile by the format's values");
    uint8_t *bytes = nullptr;
    size_t len = 0;
    automata_t *back = automata_encode(a, &bytes, &len) ? automata_decode(bytes, len, CACHE_OFF) : nullptr;
    bool same = back != nullptr && automata_hash(back) == automata_hash(a);
    for (tile_t t = T_EMPTY + 1; t < T_COUNT && same; t++) same = automata_count(back, t) == automata_count(a, t);
    check(same, "and each read back as the same tile");
    automata_free(back);
    back = decode(BYTES(0x01, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x0A, 0x1B, 0x32, 0x54, 0x76, 0x98));
    check(back != nullptr && automata_hash(back) == automata_hash(a), "the same world in version 1, by its own values");
    free(bytes);
    automata_free(back);
    automata_free(a);
}


static void test_canonical(void)
{
    // the same world reached two ways: by a tick, and created as it is after that tick
    automata_t *ticked = create(PLAIN, "@....\n.....\nP.N.P");
    automata_t *made = create(PLAIN, "@....\n.....\n.PNP.");
    events_t e;
    uint8_t *a = nullptr, *b = nullptr;
    size_t len_a = 0, len_b = 0;
    bool ok = ticked != nullptr && made != nullptr && automata_step_world(ticked, 0, &e) == STEP_OK
              && automata_encode(ticked, &a, &len_a) && automata_encode(made, &b, &len_b);
    check(ok && len_a == len_b && memcmp(a, b, len_a) == 0, "the same world gives the same bytes, whatever its history");
    free(a);
    free(b);
    automata_free(ticked);
    automata_free(made);

    automata_t *failed = create(PLAIN, "@");
    failed->failed = true;
    uint8_t *bytes = nullptr;
    size_t len = 0;
    check(!automata_encode(failed, &bytes, &len) && bytes == nullptr, "a failed automata is never encoded");
    automata_free(failed);
}


// whether a snapshot is refused
static bool refused(const uint8_t *bytes, size_t len)
{
    automata_t *a = decode(bytes, len);
    automata_free(a);
    return a == nullptr;
}


static void test_decode(void)
{
    automata_t *a = decode(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B));
    setup_t s = a != nullptr ? automata_setup(a) : (setup_t){ 0 };
    pos_t player = a != nullptr ? automata_player(a) : (pos_t){ 0 };
    check(a != nullptr && s.side_bits == 16 && s.border == 0 && s.background == T_EMPTY && s.origin.x == 5
          && s.origin.y == 7 && player.x == 5 && player.y == 7 && automata_get(a, (pos_t){ 6, 7 }) == T_MATTER
          && automata_count(a, T_MATTER) == 1 && !automata_grab(a, nullptr),
          "the example of FORMAT.md decodes to its world");
    automata_free(a);

    a = decode(BYTES(0x01, 0x10, 0x03, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x0B));
    check(a != nullptr && automata_setup(a).background == T_MATTER && automata_get(a, (pos_t){ 6, 7 }) == T_EMPTY,
          "version 1, with its own value for a matter background");
    automata_free(a);

    a = decode(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x04, 0x06, 0x07, 0x01, 0x07, 0x01, 0x05, 0x03, 0x1B, 0x01));
    pos_t at = { 0 };
    check(a != nullptr && automata_grab(a, &at) && at.x == 6 && at.y == 7 && a->grab_dir == DIR_RIGHT,
          "the grab decodes with its direction");
    automata_free(a);
}


static void test_refused(void)
{
    // the example, broken in one place at a time
    check(refused(BYTES(0x03, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B)), "an unknown version");
    check(refused(BYTES(0x00, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B)), "version 0");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02)), "bytes ending early");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B, 0x00)), "a byte left over");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x85, 0x00, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B)),
          "a varint longer than needed (5 written as 85 00)");
    check(refused(BYTES(0x02, 0x21, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B)), "side bits above 32");
    check(refused(BYTES(0x02, 0x10, 0x05, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B)), "a background other than empty or matter");
    check(refused(BYTES(0x02, 0x10, 0x03, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x0B)), "matter's version 1 value as a background");
    check(refused(BYTES(0x02, 0x10, 0x0C, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B)), "a background value of 12");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x05, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B)), "a grab byte above 4");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x00)), "a row without stretches");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x00)), "an empty stretch");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0xFF, 0xFF, 0x03, 0x02, 0x1B)),
          "a stretch past the edge of the world");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0xCB)), "a tile value of 12");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x0B)), "an empty cell listed in an empty world");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x01, 0x1B)), "high bits after an odd stretch");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0x11)), "no player");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x01, 0x05, 0x02, 0xBB)), "two players");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x02, 0x07, 0x01, 0x05, 0x02, 0x1B, 0x00, 0x01, 0x07, 0x01, 0x01)),
          "a row not below the previous one");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x00, 0x01, 0x07, 0x02, 0x05, 0x01, 0x0B, 0x00, 0x01, 0x01)),
          "two stretches that touch");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x03, 0x05, 0x07, 0x00, 0x01, 0x07, 0x02, 0x01, 0x01, 0x01, 0x03, 0x01, 0x0B)),
          "a tile in the border band");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x04, 0x07, 0x07, 0x01, 0x07, 0x01, 0x05, 0x02, 0x1B)), "a grab on an empty cell");
    check(refused(BYTES(0x02, 0x10, 0x00, 0x00, 0x05, 0x07, 0x04, 0x06, 0x07, 0x01, 0x07, 0x01, 0x05, 0x02, 0x8B)), "a grab on a score block");
}


int main(void)
{
    test_layout();
    test_background_and_grab();
    test_tile_values();
    test_canonical();
    test_decode();
    test_refused();

    if (failures > 0) {
        fprintf(stderr, "snapshot: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("snapshot: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
