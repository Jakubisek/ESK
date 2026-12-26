#ifndef MARKDOWN_H
#define MARKDOWN_H

#include "render/render.h"

/**
    @file
    Markdown as status lines, for the help: a document is turned into lines of styled segments
    once, and shown like any other lines (wrapped to the box, scrolled). Not a full markdown
    renderer: it reads what the help documents use, and leaves anything else as plain text.

    - Headings (#, ##, ...): bold.
    - Lists (-, *, 1.): the marker dimmed, the wrapped rows indented under the text.
    - Quotes (>): a dimmed bar before them.
    - Tables: the columns aligned, the header bold, the rule under it left out.
    - Code blocks (between lines of three backticks): their lines as they are.
    - **bold**, *emphasis* (shown as plain text: the terminal has no italics to rely on),
      and `code` (bold).
    - A code span that is nothing but tile letters, each on its own or separated by single
      spaces (`P`, `P . N`), is drawn as tiles: each letter on its colour, three columns wide,
      side by side. So is every such run of letters in a line of a code block, the rest of the
      line left as it is (". P P .    ->    P . . P" is two strips of tiles and an arrow).
    - Horizontal rules (---): an empty line.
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
