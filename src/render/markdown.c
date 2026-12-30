#include "render/markdown.h"
#include "automata/tiles.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// building: the pieces point into the text by offset while it grows, and become segments at the end

typedef struct {
    style_t style;
    tile_t tile;
    uint8_t attrs;          ///< ATTR_* on top of the style
    uint16_t link;          ///< the link it is part of (0: none)
    size_t text;            ///< its offset in the text (a 0 ends it)
} piece_t;

typedef struct {
    size_t name;            ///< its offset in the text
    size_t line;
} anchor_t;

typedef struct {
    size_t first;           ///< its first piece
    size_t count;
    uint8_t hang;           ///< as status_line_t has it: the column wrapped rows begin at, plus one
    bool centered;
} row_t;

typedef struct {
    piece_t *pieces;
    size_t piece_count, piece_cap;
    row_t *rows;
    size_t row_count, row_cap;
    char *text;
    size_t text_len, text_cap;
    size_t *targets;        ///< each link's target, by its offset in the text
    size_t link_count, target_cap;
    anchor_t *anchors;
    size_t anchor_count, anchor_cap;
    uint16_t link;          ///< the link the pieces added now are part of (0: none)
    bool failed;            ///< memory ran out: everything after is ignored
} builder_t;


// room for one more of `size` bytes in a growing array; false (and `failed`) if memory ran out
static bool reserve(builder_t *b, void **array, size_t *cap, size_t need, size_t size)
{
    if (b->failed) return false;
    if (need <= *cap) return true;
    size_t grown = *cap ? *cap : 64;
    while (grown < need) grown *= 2;
    void *p = realloc(*array, grown * size);
    if (p == nullptr) {
        b->failed = true;
        return false;
    }
    *array = p;
    *cap = grown;
    return true;
}


static void new_row(builder_t *b, uint8_t hang)
{
    if (!reserve(b, (void **)&b->rows, &b->row_cap, b->row_count + 1, sizeof *b->rows)) return;
    b->rows[b->row_count++] = (row_t){ .first = b->piece_count, .hang = hang };
}


// `len` characters into the text, ended by a 0; returns their offset (SIZE_MAX if memory ran out)
static size_t keep(builder_t *b, const char *text, size_t len)
{
    if (!reserve(b, (void **)&b->text, &b->text_cap, b->text_len + len + 1, 1)) return SIZE_MAX;
    size_t at = b->text_len;
    memcpy(b->text + at, text, len);
    b->text_len += len;
    b->text[b->text_len++] = '\0';
    return at;
}


// a piece at the end of the last row: `len` characters of text (none for a tile or a rule), with attributes
static void add_with(builder_t *b, style_t style, uint8_t attrs, tile_t tile, const char *text, size_t len)
{
    if (b->row_count == 0) new_row(b, 1);
    if (!reserve(b, (void **)&b->pieces, &b->piece_cap, b->piece_count + 1, sizeof *b->pieces)) return;
    size_t at = keep(b, text, len);
    if (at == SIZE_MAX) return;
    b->pieces[b->piece_count++] = (piece_t){ .style = style, .tile = tile, .attrs = attrs, .link = b->link, .text = at };
    b->rows[b->row_count - 1].count++;
}


// a piece without attributes
static void add(builder_t *b, style_t style, tile_t tile, const char *text, size_t len)
{
    add_with(b, style, 0, tile, text, len);
}


// ---------------------------------------------------------------------------------------------
// inline text

/*
    Whether a code span is tiles: single tile letters, each between spaces, the span starting
    and ending with a space (" P ", " P . N "). Anything else in backticks is code, so `L` is a
    key and never read as a tile (a lone letter without its spaces is code too).
*/
static bool tile_span(const char *s, size_t n)
{
    if (n < 3 || n % 2 == 0) return false;
    for (size_t i = 0; i < n; i++) {
        if (i % 2 == 0 ? s[i] != ' ' : tile_from_letter(s[i]) == T_COUNT) return false;
    }
    return true;
}


// tile letters, each followed by one space ("P . N" or "P . N "), as tiles side by side; returns their width
static size_t tiles(builder_t *b, const char *s, size_t n, bool emit)
{
    for (size_t i = 0; emit && i < n; i += 2) add(b, STYLE_TILE, tile_from_letter(s[i]), "", 0);
    return 3 * ((n + 1) / 2);
}


static bool word_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}


/*
    Whether a * or _ at i opens or closes emphasis: it opens before a non-space, and closes
    after one; an _ inside a word (snake_case) does neither.
*/
static bool emphasis_mark(const char *s, size_t n, size_t i, bool open)
{
    char before = i > 0 ? s[i - 1] : ' ', after = i + 1 < n ? s[i + 1] : ' ';
    if (s[i] == '_' && word_char(before) && word_char(after)) return false;
    return open ? after != ' ' : before != ' ';
}


/*
    A link at s, "[text](target)": the length of its text and of the whole link, or false if
    s holds none (an unclosed bracket is plain text).
*/
static bool link_at(const char *s, size_t n, size_t *text_len, size_t *total)
{
    if (n < 4 || s[0] != '[') return false;
    const char *close = memchr(s, ']', n);
    if (close == nullptr || (size_t)(close - s) + 1 >= n || close[1] != '(') return false;
    const char *end = memchr(close + 2, ')', n - (size_t)(close + 2 - s));
    if (end == nullptr) return false;
    *text_len = (size_t)(close - s) - 1;
    *total = (size_t)(end - s) + 1;
    return true;
}


static size_t inline_text(builder_t *b, const char *s, size_t n, uint8_t base, bool emit);

/*
    A link: its text as any inline text, underlined, every piece of it numbered with the link
    (a link inside a link is plain text), and its target kept. Returns its width.
*/
static size_t link(builder_t *b, const char *s, size_t text_len, size_t total, uint8_t base, bool emit)
{
    if (!emit) return inline_text(b, s + 1, text_len, base, false);
    const char *target = s + text_len + 3;
    size_t at = keep(b, target, total - text_len - 4);
    if (at == SIZE_MAX || b->link_count == UINT16_MAX
        || !reserve(b, (void **)&b->targets, &b->target_cap, b->link_count + 1, sizeof *b->targets)) {
        return inline_text(b, s + 1, text_len, base, true);       // no room to number it: plain text
    }
    b->targets[b->link_count++] = at;
    b->link = (uint16_t)b->link_count;
    size_t width = inline_text(b, s + 1, text_len, base | ATTR_UNDERLINE, true);
    b->link = 0;
    return width;
}


/*
    A line's text with **bold**, *italic* (or _italic_), `code` and [links](target), on top of
    attributes the line gives it (a heading's, a quote's). Returns its width in columns, and
    adds its pieces only if `emit` (a table measures its cells first). Code is drawn with a
    column of its background on each side, like a key cap; an unclosed ` is plain text.
*/
static size_t inline_text(builder_t *b, const char *s, size_t n, uint8_t base, bool emit)
{
    size_t width = 0, i = 0;
    bool bold = false, italic = false;
    while (i < n) {
        size_t text_len, total;
        if (s[i] == '[' && b->link == 0 && link_at(s + i, n - i, &text_len, &total)) {
            uint8_t attrs = base | (bold ? ATTR_BOLD : 0) | (italic ? ATTR_ITALIC : 0);
            width += link(b, s + i, text_len, total, attrs, emit);
            i += total;
            continue;
        }
        if (s[i] == '`') {
            const char *close = memchr(s + i + 1, '`', n - i - 1);
            if (close != nullptr) {
                const char *code = s + i + 1;
                size_t len = (size_t)(close - code);
                if (tile_span(code, len)) {
                    width += tiles(b, code + 1, len - 1, emit);
                } else {
                    if (emit) {
                        add(b, STYLE_CODE, 0, " ", 1);
                        add(b, STYLE_CODE, 0, code, len);
                        add(b, STYLE_CODE, 0, " ", 1);
                    }
                    width += len + 2;
                }
                i += len + 2;
                continue;
            }
        }
        if (s[i] == '*' && i + 1 < n && s[i + 1] == '*') {
            bold = !bold;
            i += 2;
            continue;
        }
        if ((s[i] == '*' || s[i] == '_') && emphasis_mark(s, n, i, !italic)) {
            italic = !italic;
            i++;
            continue;
        }
        size_t run = 1;     // plain text, up to the next mark
        while (i + run < n && s[i + run] != '`' && s[i + run] != '*' && s[i + run] != '['
               && !(s[i + run] == '_' && emphasis_mark(s, n, i + run, !italic))) {
            run++;
        }
        uint8_t attrs = base | (bold ? ATTR_BOLD : 0) | (italic ? ATTR_ITALIC : 0);
        if (emit) add_with(b, STYLE_TEXT, attrs, 0, s + i, run);
        width += run;
        i += run;
    }
    return width;
}


/*
    A line of a code block: its runs of tile letters (single letters, each separated by one
    space, between spaces or the line's ends) as tiles, the rest as it is: ". P N    ->    P N ."
    is two strips of tiles with an arrow between them.
*/
static void code_line(builder_t *b, const char *s, size_t n)
{
    size_t text = 0, i = 0;     // the text not added yet starts at `text`
    while (i < n) {
        bool starts = (i == 0 || s[i - 1] == ' ') && tile_from_letter(s[i]) != T_COUNT && (i + 1 == n || s[i + 1] == ' ');
        if (!starts) {
            i++;
            continue;
        }
        size_t end = i + 1;     // one past the run's last letter
        while (end + 1 < n && s[end] == ' ' && tile_from_letter(s[end + 1]) != T_COUNT && (end + 2 == n || s[end + 2] == ' ')) {
            end += 2;
        }
        if (i > text) add(b, STYLE_TEXT, 0, s + text, i - text);
        tiles(b, s + i, end - i, true);
        text = i = end;
    }
    if (n > text) add(b, STYLE_TEXT, 0, s + text, n - text);
}


// ---------------------------------------------------------------------------------------------
// tables

enum { MAX_COLUMNS = 16 };

// a table row's cells, between its |: their starts and lengths, trimmed; returns their number
static size_t cells(const char *line, const char *starts[MAX_COLUMNS], size_t lens[MAX_COLUMNS])
{
    const char *p = line + 1, *end = line + strlen(line);
    while (end > p && (end[-1] == ' ' || end[-1] == '|')) end--;
    size_t count = 0;
    while (p <= end && count < MAX_COLUMNS) {
        const char *bar = memchr(p, '|', (size_t)(end - p));
        const char *stop = bar != nullptr ? bar : end;
        const char *a = p, *z = stop;
        while (a < z && *a == ' ') a++;
        while (z > a && z[-1] == ' ') z--;
        starts[count] = a;
        lens[count++] = (size_t)(z - a);
        if (bar == nullptr) break;
        p = bar + 1;
    }
    return count;
}


// the rule under a table's header: dashes, colons and spaces between the bars
static bool rule_row(const char *line)
{
    for (const char *p = line; *p != '\0'; p++) {
        if (*p != '|' && *p != '-' && *p != ':' && *p != ' ') return false;
    }
    return true;
}


/*
    The table in lines [first, last): the columns as wide as their widest cell, two spaces
    apart, the first row bold, and a thin dark line between every two rows, as wide as the
    table (or the box, if the table is wider). Lines wider than the box are wrapped, their
    wrapped rows under the last column (the one that wraps); the lines between the rows keep a
    wrapped row's parts together, the holes it leaves in the other columns bounded.
*/
static void table(builder_t *b, const char *const *lines, size_t first, size_t last)
{
    size_t widths[MAX_COLUMNS] = { 0 }, columns = 0;
    const char *starts[MAX_COLUMNS];
    size_t lens[MAX_COLUMNS];
    for (size_t i = first; i < last; i++) {
        if (rule_row(lines[i])) continue;
        size_t n = cells(lines[i], starts, lens);
        if (n > columns) columns = n;
        for (size_t c = 0; c < n; c++) {
            size_t w = inline_text(b, starts[c], lens[c], 0, false);
            if (w > widths[c]) widths[c] = w;
        }
    }
    static const char SPACES[] = "                                                                ";
    size_t total = 0;
    for (size_t c = 0; c < columns; c++) total += widths[c] + (c + 1 < columns ? 2 : 0);
    bool first_row = true;
    for (size_t i = first; i < last; i++) {
        if (rule_row(lines[i])) continue;
        if (!first_row) {
            new_row(b, 1);
            for (size_t left = total; left > 0;) {
                size_t chunk = left < sizeof SPACES - 1 ? left : sizeof SPACES - 1;
                add(b, STYLE_SEPARATOR, 0, SPACES, chunk);
                left -= chunk;
            }
        }
        first_row = false;
        size_t n = cells(lines[i], starts, lens);
        // wrapped rows go under the last column (the one that wraps), if it leaves them room
        size_t last = 0;
        for (size_t c = 0; c + 1 < columns; c++) last += widths[c] + 2;
        new_row(b, (uint8_t)(last < 60 ? last + 1 : 1));
        for (size_t c = 0; c < n; c++) {
            size_t w = inline_text(b, starts[c], lens[c], i == first ? ATTR_BOLD : 0, true);
            size_t pad = c + 1 < columns ? widths[c] - w + 2 : 0;
            while (pad > 0) {
                size_t chunk = pad < sizeof SPACES - 1 ? pad : sizeof SPACES - 1;
                add(b, STYLE_TEXT, 0, SPACES, chunk);
                pad -= chunk;
            }
        }
    }
}


// ---------------------------------------------------------------------------------------------
// lines

static bool starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}


/*
    A heading's anchor, as GitHub makes it from the heading's text: the marks of code and
    emphasis left out, letters in lowercase, spaces as dashes, digits, dashes, underscores and
    anything beyond ASCII kept, other punctuation left out. A name the document already has
    gets "-1", "-2", ... after it (the first stays as it is).

    GitHub works from the heading as rendered, where a code span drops one space on each side
    of its content if it has both (so "Matter ` M `" gives "matter-m", not "matter--m-"):
    those two spaces are skipped here too.
*/
static void anchor(builder_t *b, const char *s, size_t n)
{
    char name[256];
    size_t len = 0;
    size_t skip_at = SIZE_MAX, skip_end = SIZE_MAX;   // the padding spaces of the code span at i
    for (size_t i = 0; i < n && len + 8 < sizeof name; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '`' && skip_at == SIZE_MAX) {
            // a code span: its closing backtick, and whether its content is padded on both sides
            size_t close = i + 1;
            while (close < n && s[close] != '`') close++;
            bool padded = close < n && close - i > 3 && s[i + 1] == ' ' && s[close - 1] == ' ';
            if (padded) { skip_at = i + 1; skip_end = close - 1; }
            continue;
        }
        if (c == '`') { skip_at = skip_end = SIZE_MAX; continue; }
        if (i == skip_at || i == skip_end) continue;
        if (c == '_' && !(i > 0 && word_char(s[i - 1]) && i + 1 < n && word_char(s[i + 1]))) continue;   // emphasis
        if (c >= 'A' && c <= 'Z') name[len++] = (char)(c - 'A' + 'a');
        else if (c == ' ') name[len++] = '-';
        else if (word_char((char)c) || c == '-' || c == '_' || c >= 0x80) name[len++] = (char)c;
    }
    size_t base = len;
    for (int repeat = 1;; repeat++) {
        name[len] = '\0';
        bool taken = false;
        for (size_t a = 0; a < b->anchor_count && !taken; a++) taken = strcmp(b->text + b->anchors[a].name, name) == 0;
        if (!taken) break;
        len = base + (size_t)snprintf(name + base, sizeof name - base, "-%d", repeat);
    }
    size_t at = keep(b, name, len);
    if (at == SIZE_MAX || !reserve(b, (void **)&b->anchors, &b->anchor_cap, b->anchor_count + 1, sizeof *b->anchors)) return;
    b->anchors[b->anchor_count++] = (anchor_t){ .name = at, .line = b->row_count - 1 };
}


// a horizontal rule: three dashes or more, and nothing else
static bool horizontal_rule(const char *s)
{
    size_t dashes = 0;
    for (; *s != '\0'; s++) {
        if (*s != '-') return false;
        dashes++;
    }
    return dashes >= 3;
}


/*
    One line outside tables and code blocks, by how it begins:
    - a heading: # bold, underlined and centered, ## bold and underlined, ### and below bold;
    - a list item: its marker dimmed, its wrapped rows under its text;
    - a quote: dimmed, after a dim bar (which also marks its wrapped rows);
    - a rule (---): a dim line across the row;
    - otherwise a paragraph's line.
*/
static void line(builder_t *b, const char *s)
{
    size_t indent = 0;
    while (s[indent] == ' ') indent++;
    const char *t = s + indent;
    size_t n = strlen(t);
    if (n == 0) {
        new_row(b, 1);
        return;
    }
    if (horizontal_rule(t)) {
        new_row(b, 1);
        add(b, STYLE_RULE, 0, "", 0);
        return;
    }
    if (*t == '#') {
        size_t level = 0;
        while (t[level] == '#') level++;
        if (t[level] == ' ') {
            new_row(b, 1);
            b->rows[b->row_count - 1].centered = level == 1;
            anchor(b, t + level + 1, n - level - 1);
            uint8_t attrs = level <= 2 ? ATTR_BOLD | ATTR_UNDERLINE : ATTR_BOLD;
            inline_text(b, t + level + 1, n - level - 1, attrs, true);
            return;
        }
    }
    size_t digits = 0;
    while (t[digits] >= '0' && t[digits] <= '9') digits++;
    size_t marker = starts_with(t, "- ") || starts_with(t, "* ") ? 2
                    : digits > 0 && t[digits] == '.' && t[digits + 1] == ' ' ? digits + 2
                    : 0;
    if (marker > 0) {
        new_row(b, (uint8_t)(indent + marker + 1));
        if (indent > 0) add(b, STYLE_TEXT, 0, s, indent);
        add(b, STYLE_DIM, 0, t, marker);
        inline_text(b, t + marker, n - marker, 0, true);
        return;
    }
    if (starts_with(t, "> ") || strcmp(t, ">") == 0) {
        new_row(b, 3);
        add(b, STYLE_DIM, 0, "| ", 2);
        if (n > 2) inline_text(b, t + 2, n - 2, ATTR_DIM, true);
        return;
    }
    new_row(b, (uint8_t)(indent + 1));
    if (indent > 0) add(b, STYLE_TEXT, 0, s, indent);
    inline_text(b, t, n, 0, true);
}


/*
    Code blocks are taken line by line as they are (a line of tile letters as tiles), tables
    as a whole, everything else line by line. The pieces become segments once everything is
    in, when the text no longer moves.
*/
bool markdown_lines(markdown_t *out, const char *const *source, size_t count)
{
    *out = (markdown_t){ 0 };
    builder_t b = { 0 };
    bool code = false;
    for (size_t i = 0; i < count && !b.failed; i++) {
        const char *s = source[i];
        if (starts_with(s, "```")) {
            code = !code;
            continue;
        }
        if (code) {
            new_row(&b, 1);
            code_line(&b, s, strlen(s));
            continue;
        }
        if (s[0] == '|') {
            size_t last = i;
            while (last < count && source[last][0] == '|') last++;
            table(&b, source, i, last);
            i = last - 1;
            continue;
        }
        line(&b, s);
    }

    out->segments = malloc((b.piece_count + 1) * sizeof *out->segments);
    out->lines = malloc((b.row_count + 1) * sizeof *out->lines);
    out->targets = malloc((b.link_count + 1) * sizeof *out->targets);
    out->anchors = malloc((b.anchor_count + 1) * sizeof *out->anchors);
    bool failed = b.failed || out->segments == nullptr || out->lines == nullptr || out->targets == nullptr
                  || out->anchors == nullptr;
    if (failed) {
        free(out->segments);
        free(out->lines);
        free(out->targets);
        free(out->anchors);
        free(b.pieces);
        free(b.rows);
        free(b.text);
        free(b.targets);
        free(b.anchors);
        *out = (markdown_t){ 0 };
        return false;
    }
    for (size_t i = 0; i < b.piece_count; i++) {
        const piece_t *p = &b.pieces[i];
        out->segments[i] = (segment_t){ .style = p->style, .text = b.text + p->text, .tile = p->tile, .attrs = p->attrs,
                                        .link = p->link };
    }
    for (size_t i = 0; i < b.link_count; i++) out->targets[i] = b.text + b.targets[i];
    for (size_t i = 0; i < b.anchor_count; i++) {
        out->anchors[i] = (md_anchor_t){ .name = b.text + b.anchors[i].name, .line = b.anchors[i].line };
    }
    out->link_count = b.link_count;
    out->anchor_count = b.anchor_count;
    free(b.targets);
    free(b.anchors);
    for (size_t i = 0; i < b.row_count; i++) {
        out->lines[i] = (status_line_t){ .segments = out->segments + b.rows[i].first, .count = b.rows[i].count,
                                         .hang = b.rows[i].hang, .centered = b.rows[i].centered };
    }
    out->count = b.row_count;
    out->text = b.text;
    free(b.pieces);
    free(b.rows);
    return true;
}


size_t markdown_find(const markdown_t *md, const char *anchor)
{
    for (size_t i = 0; i < md->anchor_count; i++) {
        if (strcmp(md->anchors[i].name, anchor) == 0) return md->anchors[i].line;
    }
    return SIZE_MAX;
}


void markdown_free(markdown_t *md)
{
    free(md->targets);
    free(md->anchors);
    free(md->lines);
    free(md->segments);
    free(md->text);
    *md = (markdown_t){ 0 };
}
