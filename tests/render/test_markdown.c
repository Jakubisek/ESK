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


// the segment that holds `text` (nullptr if none)
static const segment_t *segment_of(const status_line_t *line, const char *text)
{
    for (size_t k = 0; k < line->count; k++) {
        const segment_t *s = &line->segments[k];
        if (s->style != STYLE_TILE && s->style != STYLE_RULE && strstr(s->text, text) != nullptr) return s;
    }
    return nullptr;
}


// whether the segment that holds `text` has the style and the attributes
static bool looks(const status_line_t *line, const char *text, style_t style, uint8_t attrs)
{
    const segment_t *s = segment_of(line, text);
    return s != nullptr && s->style == style && s->attrs == attrs;
}


int main(void)
{
    const char *source[] = {
        "# Heading",
        "",
        "Some **bold** and *italic*, `code`, a tile ` P ` and tiles ` P . N `.",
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
        "## Second",
        "### Third",
        "keys `L` and `I`, _italic_ and gen_worlds, ***both***",
    };
    markdown_t md;
    check(markdown_lines(&md, source, sizeof source / sizeof source[0]) && md.count == 15,
          "laid out, one line each but the table's rule and the fences");
    check(strcmp(flat(&md.lines[0]), "Heading") == 0 && looks(&md.lines[0], "Heading", STYLE_TEXT, ATTR_BOLD | ATTR_UNDERLINE)
          && md.lines[0].centered, "# : bold, underlined, centered");
    check(md.lines[1].count == 0, "an empty line");
    check(strcmp(flat(&md.lines[2]), "Some bold and italic,  code , a tile [P] and tiles [P][.][N].") == 0,
          "inline marks gone, code padded, tile spans as tiles");
    check(looks(&md.lines[2], "bold", STYLE_TEXT, ATTR_BOLD) && looks(&md.lines[2], "italic", STYLE_TEXT, ATTR_ITALIC)
          && looks(&md.lines[2], "code", STYLE_CODE, 0), "bold, italic, code");
    check(strcmp(flat(&md.lines[3]), "- an item") == 0 && looks(&md.lines[3], "- ", STYLE_DIM, 0) && md.lines[3].hang == 3,
          "a list item: its marker dimmed, its wrapped rows under its text");
    check(strcmp(flat(&md.lines[4]), "12. a numbered one") == 0 && md.lines[4].hang == 5, "a numbered item");
    check(strcmp(flat(&md.lines[5]), "| a quote") == 0 && looks(&md.lines[5], "a quote", STYLE_TEXT, ATTR_DIM),
          "a quote: a bar before it, dimmed");
    check(md.lines[6].count == 1 && md.lines[6].segments[0].style == STYLE_RULE, "a rule: a line across the row");
    check(strcmp(flat(&md.lines[7]), "key  what") == 0 && looks(&md.lines[7], "key", STYLE_TEXT, ATTR_BOLD), "a table's header, bold");
    check(strcmp(flat(&md.lines[8]), " w   up") == 0 && strcmp(flat(&md.lines[9]), "Tab  the lines") == 0 && md.lines[9].hang == 6,
          "its rows: columns aligned, the rule left out, wrapped rows under the second column");
    check(strcmp(flat(&md.lines[10]), "[.][P][P][.]    ->    [P][.][.][P]") == 0, "a code line: runs of tile letters as tiles");
    check(strcmp(flat(&md.lines[11]), "a `left unclosed") == 0, "an unclosed code span is plain text");
    check(looks(&md.lines[12], "Second", STYLE_TEXT, ATTR_BOLD | ATTR_UNDERLINE) && !md.lines[12].centered,
          "## : bold, underlined");
    check(looks(&md.lines[13], "Third", STYLE_TEXT, ATTR_BOLD) && !md.lines[13].centered, "### : bold");
    check(strcmp(flat(&md.lines[14]), "keys  L  and  I , italic and gen_worlds, both") == 0
          && looks(&md.lines[14], "L", STYLE_CODE, 0) && looks(&md.lines[14], "italic", STYLE_TEXT, ATTR_ITALIC)
          && looks(&md.lines[14], "gen_worlds", STYLE_TEXT, 0) && looks(&md.lines[14], "both", STYLE_TEXT, ATTR_BOLD | ATTR_ITALIC),
          "a key is code, never a tile; _ inside a word is no mark; bold and italic together");
    markdown_free(&md);

    // the help documents built into the game lay out
    const doc_t *docs[] = { &DOC_CONTROLS, &DOC_RULES, &DOC_RULES_FULL };
    bool all = true;
    for (size_t i = 0; i < 3; i++) {
        all = all && docs[i]->count > 1 && markdown_lines(&md, docs[i]->lines, docs[i]->count) && md.count > 1;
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
