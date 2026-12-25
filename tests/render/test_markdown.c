/*
    Tests for render/markdown: the markdown of the help as status lines.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/tiles.h"
#include "engines/common/docs.h"
#include "render/markdown.h"

static size_t failures = 0;
static size_t checks = 0;


static void check(bool ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    if (failures <= 10) fprintf(stderr, "FAILED: %s\n", what);
}


// a line as plain text, a tile as its letter in brackets: "[P]"
static const char *flat(const status_line_t *line)
{
    static char out[512];
    size_t n = 0;
    for (size_t k = 0; k < line->count && n < sizeof out - 8; k++) {
        const segment_t *s = &line->segments[k];
        if (s->style == STYLE_TILE) n += (size_t)snprintf(out + n, sizeof out - n, "[%c]", tile_letter(s->tile));
        else n += (size_t)snprintf(out + n, sizeof out - n, "%s", s->text);
    }
    out[n] = '\0';
    return out;
}


// the style of the segment that holds `text`
static style_t style_of(const status_line_t *line, const char *text)
{
    for (size_t k = 0; k < line->count; k++) {
        if (line->segments[k].style != STYLE_TILE && strstr(line->segments[k].text, text) != nullptr) return line->segments[k].style;
    }
    return STYLE_TILE;
}


int main(void)
{
    const char *source[] = {
        "# Heading",
        "",
        "Some **bold** and *emphasis*, `code`, a tile `P` and tiles `P . N`.",
        "- an item",
        "12. a numbered one",
        "> a quote",
        "---",
        "| key | what |",
        "|---|---|",
        "| `w` | up |",
        "| Tab | the lines |",
        "```",
        ". P P .    ->    P . . P",
        "```",
        "a `left unclosed",
    };
    markdown_t md;
    check(markdown_lines(&md, source, sizeof source / sizeof source[0]) && md.count == 12, "laid out, one line each but the table's rule and the fences");
    check(strcmp(flat(&md.lines[0]), "Heading") == 0 && style_of(&md.lines[0], "Heading") == STYLE_BOLD, "a heading: bold, its # gone");
    check(md.lines[1].count == 0, "an empty line");
    check(strcmp(flat(&md.lines[2]), "Some bold and emphasis, code, a tile [P] and tiles [P][.][N].") == 0,
          "inline markers gone, tile letters as tiles");
    check(style_of(&md.lines[2], "bold") == STYLE_BOLD && style_of(&md.lines[2], "code") == STYLE_BOLD
          && style_of(&md.lines[2], "emphasis") == STYLE_TEXT, "bold and code bold, emphasis plain");
    check(strcmp(flat(&md.lines[3]), "- an item") == 0 && style_of(&md.lines[3], "- ") == STYLE_DIM && md.lines[3].hang == 3,
          "a list item: its marker dimmed, its wrapped rows under its text");
    check(strcmp(flat(&md.lines[4]), "12. a numbered one") == 0 && md.lines[4].hang == 5, "a numbered item");
    check(strcmp(flat(&md.lines[5]), "| a quote") == 0, "a quote: a bar before it");
    check(md.lines[6].count == 0, "a rule: an empty line");
    check(strcmp(flat(&md.lines[7]), "key  what") == 0 && style_of(&md.lines[7], "key") == STYLE_BOLD, "a table's header, bold");
    check(strcmp(flat(&md.lines[8]), "w    up") == 0 && strcmp(flat(&md.lines[9]), "Tab  the lines") == 0 && md.lines[9].hang == 6,
          "its rows: columns aligned, the rule left out, wrapped rows under the second column");
    check(strcmp(flat(&md.lines[10]), "[.][P][P][.]    ->    [P][.][.][P]") == 0, "a code line: runs of tile letters as tiles");
    check(strcmp(flat(&md.lines[11]), "a `left unclosed") == 0, "an unclosed code span is plain text");
    markdown_free(&md);

    // the help documents built into the game lay out
    const doc_t *docs[] = { &DOC_CONTROLS, &DOC_RULES, &DOC_RULES_FULL };
    bool all = true;
    for (size_t i = 0; i < 3; i++) {
        all = all && docs[i]->count > 10 && markdown_lines(&md, docs[i]->lines, docs[i]->count) && md.count > 10;
        markdown_free(&md);
    }
    check(all, "the three help documents");

    if (failures > 0) {
        fprintf(stderr, "markdown: %zu of %zu checks FAILED\n", failures, checks);
        return EXIT_FAILURE;
    }
    printf("markdown: all %zu checks passed\n", checks);
    return EXIT_SUCCESS;
}
