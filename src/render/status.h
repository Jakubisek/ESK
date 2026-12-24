#ifndef STATUS_H
#define STATUS_H

#include "render/render.h"

#include <stdarg.h>

/**
    @file
    Status lines put together piece by piece, with their own storage, for a frame:

        status_t s;
        status_clear(&s);
        status_add(&s, STYLE_BOLD, "FREEPLAY");
        status_add(&s, STYLE_TEXT, "  score %llu", score);
        status_line(&s);                      // the next pieces go on a new line
        ...
        frame.lines = s.lines;
        frame.line_count = s.count;

    The same serves the contents of windows (window_t), which are lines too. Pieces that do not
    fit (more lines, segments or text than the storage holds) are left out.
*/

enum { STATUS_LINES = 64, STATUS_SEGMENTS = 512, STATUS_TEXT = 8192 };

/**
    Status lines and the storage they point into.
*/
typedef struct {
    status_line_t lines[STATUS_LINES];
    size_t count;                                   ///< lines started (the last one may be empty)
    segment_t segments[STATUS_SEGMENTS];        ///< the segments of all lines, line after line
    size_t segment_count;
    char text[STATUS_TEXT];                     ///< the text of all segments
    size_t text_len;
} status_t;


/**
 * Empties the status lines (no line at all, until something is added).
 *
 * @param status the status lines
 */
void status_clear(status_t *status);


/**
 * Starts a new line: the next pieces go there. A line with nothing in it is still a line
 * (an empty row).
 *
 * @param status the status lines
 */
void status_line(status_t *status);


/**
 * Adds a piece to the current line (the first piece starts the first line), formatted as by
 * printf().
 *
 * @param status the status lines
 * @param style how it looks
 * @param format the format, then its values
 */
[[gnu::format(printf, 3, 4)]] void status_add(status_t *status, style_t style, const char *format, ...);


/**
 * Adds a tile to the current line: its letter on its colour (see STYLE_TILE).
 *
 * @param status the status lines
 * @param tile the tile
 */
void status_add_tile(status_t *status, tile_t tile);

#endif // STATUS_H
