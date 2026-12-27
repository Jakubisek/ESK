#ifndef MARKDOWN_H
#define MARKDOWN_H

#include "render/render.h"

/**
    @file
    Markdown as status lines, for the help: a document is turned into lines of styled segments
    once, and shown like any other lines (wrapped to the box, scrolled). Not a full markdown
    renderer: it reads what the help documents use, and leaves anything else as plain text.

    - Headings: # bold, underlined and centered; ## bold and underlined; ### and below bold.
    - Lists (-, *, 1.): the marker dimmed, the wrapped rows indented under the text.
    - Quotes (>): dimmed, after a dim bar.
    - Tables: the columns aligned, the header bold, the rule under it left out.
    - Code blocks (between lines of three backticks): their lines as they are, every run of
      single tile letters separated by spaces drawn as tiles (". P P .    ->    P . . P" is two
      strips of tiles and an arrow).
    - **bold**, *italic* or _italic_ (upright where the terminal has no italics), and `code`
      (white on dark gray, a column of it on each side, like a key cap).
    - A code span of tile letters, each between spaces, starting and ending with a space
      (" P ", " P . N " between the backticks), is drawn as tiles: each letter on its colour,
      three columns wide, side by side. Without the spaces it is code, so a key such as `L`
      is never taken for a tile. (GitHub strips the outer spaces, and shows the letters.)
    - Horizontal rules (---): a dim line across the row.
*/

/**
    A document's lines, and the storage they point into.
*/
typedef struct {
    status_line_t *lines;
    size_t count;
    segment_t *segments;
    char *text;
} markdown_t;


/**
 * Turns markdown into lines.
 *
 * @param out the lines to fill (their previous contents are ignored)
 * @param source the markdown, one line per string
 * @param count the number of lines
 * @return true on success, false if memory ran out (`out` is then empty)
 */
bool markdown_lines(markdown_t *out, const char *const *source, size_t count);


/**
 * Releases the lines, which are left empty.
 *
 * @param md the lines
 */
void markdown_free(markdown_t *md);

#endif // MARKDOWN_H
