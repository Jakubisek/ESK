#include "render/markdown.h"
#include "automata/tiles.h"

#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// building: the pieces point into the text by offset while it grows, and become segments at the end

typedef struct {
    style_t style;
    tile_t tile;
    size_t text;            ///< its offset in the text (a 0 ends it)
} piece_t;

typedef struct {
    size_t first;           ///< its first piece
    size_t count;
    uint8_t hang;           ///< as status_line_t has it: the column wrapped rows begin at, plus one
} row_t;

typedef struct {
    piece_t *pieces;
    size_t piece_count, piece_cap;
    row_t *rows;
    size_t row_count, row_cap;
    char *text;
    size_t text_len, text_cap;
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


// a piece at the end of the last row: `len` characters of text (none for a tile)
static void add(builder_t *b, style_t style, tile_t tile, const char *text, size_t len)
{
    if (b->row_count == 0) new_row(b, 1);
    if (!reserve(b, (void **)&b->pieces, &b->piece_cap, b->piece_count + 1, sizeof *b->pieces)) return;
    if (!reserve(b, (void **)&b->text, &b->text_cap, b->text_len + len + 1, 1)) return;
    memcpy(b->text + b->text_len, text, len);
    b->pieces[b->piece_count++] = (piece_t){ .style = style, .tile = tile, .text = b->text_len };
    b->text_len += len;
    b->text[b->text_len++] = '\0';
    b->rows[b->row_count - 1].count++;
}


// ---------------------------------------------------------------------------------------------
// inline text

// whether text is tile letters alone, each on its own or separated by single spaces: `P . N`
static bool all_tiles(const char *s, size_t n)
{
    if (n == 0 || n % 2 == 0) return false;
    for (size_t i = 0; i < n; i++) {
        if (i % 2 == 1 ? s[i] != ' ' : tile_from_letter(s[i]) == T_COUNT) return false;
    }
    return true;
}


// tile letters as tiles, side by side; returns their width
static size_t tiles(builder_t *b, const char *s, size_t n, bool emit)
{
    for (size_t i = 0; emit && i < n; i += 2) add(b, STYLE_TILE, tile_from_letter(s[i]), "", 0);
    return 3 * ((n + 1) / 2);
}


/*
    A line's text with **bold**, *emphasis* and `code`; `bold` starts it bold (a heading, a
    table's header). Returns its width in columns, and adds its pieces only if `emit` (a table
    measures its cells first). An unclosed `code` is plain text.
*/
static size_t inline_text(builder_t *b, const char *s, size_t n, bool bold, bool emit)
{
    size_t width = 0, i = 0;
    while (i < n) {
        if (s[i] == '`') {
            const char *close = memchr(s + i + 1, '`', n - i - 1);
            if (close != nullptr) {
                size_t len = (size_t)(close - (s + i + 1));
                if (all_tiles(s + i + 1, len)) {
                    width += tiles(b, s + i + 1, len, emit);
                } else {
                    if (emit) add(b, STYLE_BOLD, 0, s + i + 1, len);
                    width += len;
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
        if (s[i] == '*' && i + 1 < n && s[i + 1] != ' ') {     // emphasis: its markers left out
            i++;
            continue;
        }
        size_t run = 1;     // plain text, up to the next marker
        while (i + run < n && s[i + run] != '`' && s[i + run] != '*') run++;
        if (emit) add(b, bold ? STYLE_BOLD : STYLE_TEXT, 0, s + i, run);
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
    apart, the first row bold. Lines wider than the box are wrapped like any other.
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
            size_t w = inline_text(b, starts[c], lens[c], false, false);
            if (w > widths[c]) widths[c] = w;
        }
    }
    static const char SPACES[] = "                                                                ";
    for (size_t i = first; i < last; i++) {
        if (rule_row(lines[i])) continue;
        size_t n = cells(lines[i], starts, lens);
        size_t second = columns > 1 ? widths[0] + 2 : 0;   // wrapped rows go under the second column
        new_row(b, (uint8_t)(second < 40 ? second + 1 : 1));
        for (size_t c = 0; c < n; c++) {
            size_t w = inline_text(b, starts[c], lens[c], i == first, true);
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
    One line outside tables and code blocks, by how it begins: a heading, a list item (the
    marker dimmed, the wrapped rows under its text), a quote, a rule, or a paragraph's line.
*/
static void line(builder_t *b, const char *s)
{
    size_t indent = 0;
    while (s[indent] == ' ') indent++;
    const char *t = s + indent;
    size_t n = strlen(t);
    if (n == 0 || horizontal_rule(t)) {
        new_row(b, 1);
        return;
    }
    if (*t == '#') {
        size_t level = 0;
        while (t[level] == '#') level++;
        if (t[level] == ' ') {
            new_row(b, 1);
            inline_text(b, t + level + 1, n - level - 1, true, true);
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
        inline_text(b, t + marker, n - marker, false, true);
        return;
    }
    if (starts_with(t, "> ") || strcmp(t, ">") == 0) {
        new_row(b, 3);
        add(b, STYLE_DIM, 0, "| ", 2);
        if (n > 2) inline_text(b, t + 2, n - 2, false, true);
        return;
    }
    new_row(b, (uint8_t)(indent + 1));
    if (indent > 0) add(b, STYLE_TEXT, 0, s, indent);
    inline_text(b, t, n, false, true);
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
    if (b.failed || out->segments == nullptr || out->lines == nullptr) {
        free(out->segments);
        free(out->lines);
        free(b.pieces);
        free(b.rows);
        free(b.text);
        *out = (markdown_t){ 0 };
        return false;
    }
    for (size_t i = 0; i < b.piece_count; i++) {
        const piece_t *p = &b.pieces[i];
        out->segments[i] = (segment_t){ .style = p->style, .text = b.text + p->text, .tile = p->tile };
    }
    for (size_t i = 0; i < b.row_count; i++) {
        out->lines[i] = (status_line_t){ .segments = out->segments + b.rows[i].first, .count = b.rows[i].count,
                                         .hang = b.rows[i].hang };
    }
    out->count = b.row_count;
    out->text = b.text;
    free(b.pieces);
    free(b.rows);
    return true;
}


void markdown_free(markdown_t *md)
{
    free(md->lines);
    free(md->segments);
    free(md->text);
    *md = (markdown_t){ 0 };
}
