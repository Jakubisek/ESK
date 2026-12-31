#include "engines/common/text.h"
#include "automata/tiles.h"
#include "engines/common/save.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

// characters that are not part of the notation, only of its layout
static bool spacing(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}


// the end of a row: a line's end, or a slash, so a small world fits on one line ("P.N/M@")
static bool row_end(char c)
{
    return c == '\n' || c == '/';
}


/*
    Two passes: the first measures the rows and checks every letter, the second fills the
    tiles. A player is added in a row of its own when there is none.
*/
const char *text_parse(const char *text, size_t len, size_t *w, size_t *h, tile_t **tiles)
{
    size_t width = 0, height = 0, row = 0, col = 0, players = 0;
    for (size_t i = 0; i < len; i++) {
        char c = text[i];
        if (row_end(c)) {
            row++;
            col = 0;
            continue;
        }
        if (spacing(c)) continue;
        tile_t t = tile_from_letter(c);
        if (t >= T_COUNT) {
            // a static buffer holds the letter: the message is read before the next parse
            static char error[64];
            if (isprint((unsigned char)c)) snprintf(error, sizeof error, "the text contains an unknown letter (%c)", c);
            else snprintf(error, sizeof error, "the text contains an unknown character (byte %u)", (unsigned)(unsigned char)c);
            return error;
        }
        if (t == T_BORDER) return "a text world cannot contain border tiles (#)";
        players += t == T_PLAYER;
        col++;
        if (col > width) width = col;
        height = row + 1;
    }
    if (width == 0) return "the text does not contain any tiles";
    if (players > 1) return "the text has more than one player (@)";

    size_t top = players == 0 ? 1 : 0;      // the row for a missing player
    tile_t *out = calloc(width * (height + top), sizeof *out);     // T_EMPTY is 0
    if (out == nullptr) return "not enough memory for the world";
    if (top) out[0] = T_PLAYER;
    row = col = 0;
    for (size_t i = 0; i < len; i++) {
        char c = text[i];
        if (row_end(c)) {
            row++;
            col = 0;
            continue;
        }
        if (spacing(c)) continue;
        out[(row + top) * width + col++] = tile_from_letter(c);
    }
    *w = width;
    *h = height + top;
    *tiles = out;
    return nullptr;
}


const char *game_from_text(game_t *game, const char *text, size_t len)
{
    *game = (game_t){ 0 };
    size_t w, h;
    tile_t *tiles;
    const char *error = text_parse(text, len, &w, &h, &tiles);
    if (error != nullptr) return error;
    coord_t middle = (coord_t)1 << (TEXT_WORLD_BITS - 1);
    setup_t setup = { .origin = { middle, middle }, .border = 0, .side_bits = TEXT_WORLD_BITS, .background = T_EMPTY };
    bool ok = game_from_start(game, MODE_CREATIVE, setup, w, h, tiles);
    free(tiles);
    return ok ? nullptr : "not enough memory for the world";
}


bool game_to_text(const game_t *game, char **out, size_t *len)
{
    pos_t corner;
    size_t w, h;
    automata_bounds(game->automata, &corner, &w, &h);
    tile_t *tiles = malloc(w * h * sizeof *tiles);
    char *text = malloc((w + 1) * h + 1);
    if (tiles == nullptr || text == nullptr) {
        free(tiles);
        free(text);
        return false;
    }
    automata_read_rect(game->automata, corner, w, h, tiles);
    size_t n = 0;
    for (size_t y = 0; y < h; y++) {
        for (size_t x = 0; x < w; x++) text[n++] = tile_letter(tiles[y * w + x]);
        text[n++] = '\n';
    }
    text[n] = '\0';
    free(tiles);
    *out = text;
    *len = n;
    return true;
}


const char *game_load_text(game_t *game, const char *path)
{
    *game = (game_t){ 0 };
    uint8_t *bytes;
    size_t len;
    if (!file_read(path, &bytes, &len)) return "the text file could not be read";
    const char *error = game_from_text(game, (const char *)bytes, len);
    free(bytes);
    return error;
}


const char *game_save_text(const game_t *game, const char *path)
{
    char *text;
    size_t len;
    if (!game_to_text(game, &text, &len)) return "not enough memory to save";
    bool written = file_write(path, text, len);
    free(text);
    return written ? nullptr : "the text file could not be written";
}
