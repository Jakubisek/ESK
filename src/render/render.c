#include "render/render.h"

#include "automata/tiles.h"

#include <ncurses.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// colours

/*
    Fixed indices of the xterm 256-colour palette (16 to 255, the same in every theme), as in
    the previous versions of ESK: a terminal that changes its first 16 colours with its theme
    leaves these alone.
*/
static const short PALETTE[T_COUNT] = {
    [T_EMPTY]  = 16,    // black
    [T_POS]    = 160,   // red
    [T_NEG]    = 27,    // blue
    [T_MATTER] = 244,   // gray
    [T_FUSION] = 208,   // orange
    [T_WARP]   = 43,    // teal
    [T_BOND]   = 34,    // green
    [T_GEN]    = 93,    // magenta
    [T_SCORE]  = 226,   // yellow
    [T_CORR]   = 205,   // pink
    [T_BORDER] = 16,    // no colour of its own: outlined with lines instead (draw_border())
    [T_PLAYER] = 231,   // white
};

enum { COLOR_TEXT_WHITE = 231, COLOR_TEXT_GRAY = 244, COLOR_TEXT_BLACK = 16, COLOR_BORDER_LABEL = 238 };

// the lines between a table's rows: darker than a rule (---), so the two never read as one
enum { COLOR_SEPARATOR = 237 };

// links in the help: a light blue, apart from every tile's colour and from text
enum { COLOR_LINK = 75 };

// the colours of STYLE_GOOD, STYLE_WARNING and STYLE_DANGER (the prototype's score gauge)
enum { COLOR_GOOD = 34, COLOR_WARNING = 178, COLOR_DANGER = 160 };

// the background of STYLE_CODE: as dark as it gets while still standing out from the black
enum { COLOR_CODE_BACK = 235 };

/*
    The colour pairs: one per tile as a solid block, one per tile as a label (its letter in
    black or white, whichever reads better on its colour), then the text styles.
*/
enum {
    PAIR_TILE = 1,
    PAIR_LABEL = PAIR_TILE + T_COUNT,
    PAIR_TEXT = PAIR_LABEL + T_COUNT,
    PAIR_DIM,
    PAIR_GOOD,
    PAIR_WARNING,
    PAIR_DANGER,
    PAIR_CODE,
    PAIR_SEPARATOR,
    PAIR_LINK,
    PAIR_LINK_MARKED,
    PAIR_COUNT
};


// the rough brightness of an xterm-256 colour (0 to 255), to pick black or white letters on it
static int brightness(short c)
{
    static const int LEVELS[6] = { 0, 95, 135, 175, 215, 255 };
    int r, g, b;
    if (c >= 232) r = g = b = 8 + 10 * (c - 232);
    else if (c >= 16) {
        r = LEVELS[(c - 16) / 36];
        g = LEVELS[(c - 16) / 6 % 6];
        b = LEVELS[(c - 16) % 6];
    }
    else r = g = b = c == 0 ? 0 : 192;
    return (299 * r + 587 * g + 114 * b) / 1000;
}


// ---------------------------------------------------------------------------------------------
// the terminal and the keys

/*
    Raw mode, so Ctrl+C and Ctrl+S arrive as keys; a short escape delay, so a bare Esc is
    taken at once; the mouse wheel as mouse events, so it never turns into arrow keys
    (selecting text then needs Shift held, as in the previous versions).
*/
const char *render_open(void)
{
    initscr();
    raw();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    set_escdelay(25);
#if defined(BUTTON4_PRESSED) && defined(BUTTON5_PRESSED)
    mousemask(BUTTON4_PRESSED | BUTTON5_PRESSED, nullptr);
    mouseinterval(0);
#endif
    if (!has_colors() || (start_color(), COLORS < 256 || COLOR_PAIRS < PAIR_COUNT)) {
        endwin();
        return "this terminal does not report 256 colours\n(if it supports them, run with TERM=xterm-256color; "
               "if it does not, forcing it garbles the screen)";
    }
    for (tile_t t = 0; t < T_COUNT; t++) {
        init_pair((short)(PAIR_TILE + t), PALETTE[t], PALETTE[t]);
        // the border gets a colour of its own as a label, so its letter can be seen
        short back = t == T_BORDER ? COLOR_BORDER_LABEL : PALETTE[t];
        short fore = t == T_EMPTY ? COLOR_TEXT_GRAY : brightness(back) > 140 ? COLOR_TEXT_BLACK : COLOR_TEXT_WHITE;
        init_pair((short)(PAIR_LABEL + t), fore, back);
    }
    init_pair(PAIR_TEXT, COLOR_TEXT_WHITE, COLOR_TEXT_BLACK);
    init_pair(PAIR_DIM, COLOR_TEXT_GRAY, COLOR_TEXT_BLACK);
    init_pair(PAIR_GOOD, COLOR_GOOD, COLOR_TEXT_BLACK);
    init_pair(PAIR_WARNING, COLOR_WARNING, COLOR_TEXT_BLACK);
    init_pair(PAIR_DANGER, COLOR_DANGER, COLOR_TEXT_BLACK);
    init_pair(PAIR_CODE, COLOR_TEXT_WHITE, COLOR_CODE_BACK);
    init_pair(PAIR_SEPARATOR, COLOR_SEPARATOR, COLOR_TEXT_BLACK);
    init_pair(PAIR_LINK, COLOR_LINK, COLOR_TEXT_BLACK);
    init_pair(PAIR_LINK_MARKED, COLOR_TEXT_BLACK, COLOR_LINK);
    return nullptr;
}


void render_close(void)
{
    endwin();
}


/*
    The speed keys 1, 2 and 3 are also taken from the keypad and from what the Czech and
    Slovak layouts put on those keys (+, e caron or l caron, s caron), in Latin-2 or UTF-8: a
    terminal sends characters, not key positions.
*/
int render_key(int timeout_ms)
{
    timeout(timeout_ms < 0 ? 0 : timeout_ms);
    int ch = getch();
    switch (ch) {
        case ERR:               return RKEY_NONE;
        case 3:                 return RKEY_INTERRUPT;
        case 19:                return RKEY_SAVE;
        case 27:                return RKEY_ESC;
        case KEY_UP:            return RKEY_UP;
        case KEY_DOWN:          return RKEY_DOWN;
        case KEY_LEFT:          return RKEY_LEFT;
        case KEY_RIGHT:         return RKEY_RIGHT;
        case KEY_RESIZE:        return RKEY_RESIZE;
        case KEY_PPAGE:         return RKEY_PAGE_UP;
        case '\n': case '\r':
        case KEY_ENTER:         return RKEY_ENTER;
        case 8: case 127:
        case KEY_BACKSPACE:     return RKEY_BACKSPACE;
        case KEY_BTAB:          return RKEY_BACKTAB;
        case KEY_NPAGE:         return RKEY_PAGE_DOWN;
        case KEY_HOME:          return RKEY_HOME;
        case KEY_END:           return RKEY_END;
        case '+':               return '1';
        case 0xEC: case 0xB5:   return '2';     // Latin-2: e caron, l caron
        case 0xB9:              return '3';     // Latin-2: s caron
        case 0xC4: case 0xC5: {                 // UTF-8: the lead byte, then the next one
            timeout(0);
            int next = getch();
            if (ch == 0xC4 && (next == 0x9B || next == 0xBE)) return '2';
            if (ch == 0xC5 && next == 0xA1) return '3';
            return RKEY_OTHER;
        }
        case KEY_MOUSE: {
            MEVENT event;
            if (getmouse(&event) != OK) return RKEY_NONE;
#if defined(BUTTON4_PRESSED) && defined(BUTTON5_PRESSED)
            if (event.bstate & BUTTON4_PRESSED) return RKEY_WHEEL_UP;
            if (event.bstate & BUTTON5_PRESSED) return RKEY_WHEEL_DOWN;
#endif
            return RKEY_NONE;
        }
        default:
            return ch >= 0 && ch < 256 ? ch : RKEY_OTHER;
    }
}


// ---------------------------------------------------------------------------------------------
// the camera

/*
    The camera works in unwrapped coordinates: the player's position is followed by the step it
    took since the last frame (its wrapped difference, read as a small signed number), so the
    camera moves smoothly across the world's seam, however small the world. The corner it
    reads from is the unwrapped corner, wrapped again by the world when it is read.
*/
static struct {
    bool ready;             ///< it has a position (false: centre at the next frame)
    int rows, cols;         ///< the view it was set up for, in cells
    int64_t x, y;           ///< the top left cell of the view, unwrapped
    int64_t px, py;         ///< the player, unwrapped
    pos_t last;             ///< the player's wrapped position at the last frame
} camera;


void render_recenter(void)
{
    camera.ready = false;
}


// a wrapped difference as a signed number, in a world 2^side_bits wide
static int64_t signed_step(coord_t from, coord_t to, uint8_t side_bits)
{
    uint64_t side = (uint64_t)1 << side_bits, d = ((uint64_t)to - from) & (side - 1);
    return d >= side / 2 ? (int64_t)d - (int64_t)side : (int64_t)d;
}


/*
    The player stays within the middle half of the view (a quarter of it on each side is the
    margin): the camera moves only as much as it must to keep it there. A view too small for
    a margin keeps the player in its middle.
*/
static void follow(const frame_t *frame, int rows, int cols)
{
    if (!camera.ready || rows != camera.rows || cols != camera.cols) {
        camera.ready = true;
        camera.rows = rows;
        camera.cols = cols;
        camera.px = frame->player.x;
        camera.py = frame->player.y;
        camera.x = camera.px - cols / 2;
        camera.y = camera.py - rows / 2;
        camera.last = frame->player;
        return;
    }
    camera.px += signed_step(camera.last.x, frame->player.x, frame->side_bits);
    camera.py += signed_step(camera.last.y, frame->player.y, frame->side_bits);
    camera.last = frame->player;

    int min_c = cols / 4, max_c = cols - 1 - cols / 4, min_r = rows / 4, max_r = rows - 1 - rows / 4;
    int64_t sx = camera.px - camera.x, sy = camera.py - camera.y;
    if (sx < min_c) camera.x -= min_c - sx;
    else if (sx > max_c) camera.x += sx - max_c;
    if (sy < min_r) camera.y -= min_r - sy;
    else if (sy > max_r) camera.y += sy - max_r;
}


// ---------------------------------------------------------------------------------------------
// drawing

/*
    A tile as a cell of the world: a solid block of its colour, or in the label view its letter
    on its colour (outside the label view, the border is drawn by draw_border()). The tile the
    player holds is drawn in the player's own colours, black on white: it reads as joined to
    the player, and its letter is as readable on every tile (a tile's colours swapped would put
    some letters on black and some on white).
*/
static void draw_cell(int y, int x, tile_t t, bool labels, bool held)
{
    if (!labels) {
        attron(COLOR_PAIR(PAIR_TILE + t));
        mvaddstr(y, x, "  ");
        attroff(COLOR_PAIR(PAIR_TILE + t));
        return;
    }
    attr_t a = COLOR_PAIR(PAIR_LABEL + (held ? T_PLAYER : t)) | A_BOLD;
    char cell[3] = { tile_letter(t), ' ', '\0' };
    attron(a);
    mvaddstr(y, x, cell);
    attroff(a);
}


// the directions a line leaves a character in, to pick its line-drawing character
enum { LINE_UP = 1, LINE_DOWN = 2, LINE_LEFT = 4, LINE_RIGHT = 8 };

static chtype line_char(unsigned lines)
{
    switch (lines) {
        case 0: return ' ';
        case LINE_RIGHT | LINE_DOWN: return ACS_ULCORNER;
        case LINE_LEFT | LINE_DOWN: return ACS_URCORNER;
        case LINE_RIGHT | LINE_UP: return ACS_LLCORNER;
        case LINE_LEFT | LINE_UP: return ACS_LRCORNER;
        case LINE_LEFT | LINE_RIGHT | LINE_DOWN: return ACS_TTEE;
        case LINE_LEFT | LINE_RIGHT | LINE_UP: return ACS_BTEE;
        case LINE_UP | LINE_DOWN | LINE_RIGHT: return ACS_LTEE;
        case LINE_UP | LINE_DOWN | LINE_LEFT: return ACS_RTEE;
        case LINE_UP | LINE_DOWN | LINE_LEFT | LINE_RIGHT: return ACS_PLUS;
        default: return lines & (LINE_UP | LINE_DOWN) ? ACS_VLINE : ACS_HLINE;     // a straight line, or one end of one
    }
}


/*
    A border cell, outside the label view. The border is no tile the player plays with, so it
    has no colour: like the menus' frames, it is outlined with dim lines along its edges with
    the rest of the world, and left black inside. Each cell decides its two characters from its
    eight neighbours alone (`open`: which of them are not border), so a border of any shape is
    outlined, its corners, the corners on its inside and the world's seam included (a hidden
    cell counts as border: the outline only faces what is shown):
    - an open side above or below runs a line through the cell's middle row, an open side to
      the left down its left character, one to the right down its right character (so the
      line lies half a character inside the border, where a line-drawing character can draw it);
    - two of those meeting make a corner (an open side above and one to the left: the left
      character turns from the line along the top down into the one along the left);
    - an open diagonal neighbour whose two sides are border is an inside corner: the lines of
      the two cells beside it meet here, in the character on its side (an open neighbour down
      and to the right: the right character turns from the line coming from the right down
      into the one going down).
    A border one cell thick has its line through the middle once across, but twice up and down
    (both characters); tiles never need it so thin anyway.
*/
enum { OPEN_N = 1, OPEN_S = 2, OPEN_W = 4, OPEN_E = 8, OPEN_NW = 16, OPEN_NE = 32, OPEN_SW = 64, OPEN_SE = 128 };

static void draw_border(int y, int x, unsigned open)
{
    unsigned left = 0, right = 0;
    bool across = open & (OPEN_N | OPEN_S);
    if (across) {
        left |= LINE_RIGHT | (open & OPEN_W ? 0 : LINE_LEFT);
        right |= LINE_LEFT | (open & OPEN_E ? 0 : LINE_RIGHT);
    }
    if (open & OPEN_W) left |= !across ? LINE_UP | LINE_DOWN : (open & OPEN_N ? LINE_DOWN : 0) | (open & OPEN_S ? LINE_UP : 0);
    if (open & OPEN_E) right |= !across ? LINE_UP | LINE_DOWN : (open & OPEN_N ? LINE_DOWN : 0) | (open & OPEN_S ? LINE_UP : 0);
    if ((open & (OPEN_NW | OPEN_N | OPEN_W)) == OPEN_NW) left |= LINE_UP | LINE_LEFT;
    if ((open & (OPEN_SW | OPEN_S | OPEN_W)) == OPEN_SW) left |= LINE_DOWN | LINE_LEFT;
    if ((open & (OPEN_NE | OPEN_N | OPEN_E)) == OPEN_NE) right |= LINE_UP | LINE_RIGHT;
    if ((open & (OPEN_SE | OPEN_S | OPEN_E)) == OPEN_SE) right |= LINE_DOWN | LINE_RIGHT;
    if (left == 0 && right == 0) return;
    attron(COLOR_PAIR(PAIR_DIM));
    mvaddch(y, x, line_char(left));
    addch(line_char(right));
    attroff(COLOR_PAIR(PAIR_DIM));
}


// whether a neighbour closes a border cell's side (no line faces it): more border, or nothing shown
static bool shut(tile_t t)
{
    return t == T_BORDER || t == TILE_HIDDEN;
}


/*
    The world on the screen, one cell per two columns. The cells are read with a margin of one
    all around, so the border cells at the screen's edge still see all their neighbours
    (draw_border()).
*/
static void draw_world(const frame_t *frame, int rows, int cols)
{
    size_t wide = (size_t)cols + 2, high = (size_t)rows + 2;
    tile_t *tiles = malloc(wide * high * sizeof *tiles);
    if (tiles == nullptr) return;       // the frame stays black; the next one may have memory
    pos_t corner = { (coord_t)camera.x, (coord_t)camera.y };
    frame->read(frame->source, (pos_t){ corner.x - 1, corner.y - 1 }, wide, high, tiles);
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < cols; x++) {
            const tile_t *cell = &tiles[(size_t)(y + 1) * wide + (size_t)(x + 1)];
            tile_t t = *cell;
            if (t == T_EMPTY || t >= T_COUNT) continue;
            if (t == T_BORDER && !frame->labels) {
                unsigned open = (shut(cell[-(ptrdiff_t)wide]) ? 0 : OPEN_N) | (shut(cell[wide]) ? 0 : OPEN_S)
                                | (shut(cell[-1]) ? 0 : OPEN_W) | (shut(cell[1]) ? 0 : OPEN_E)
                                | (shut(cell[-(ptrdiff_t)wide - 1]) ? 0 : OPEN_NW) | (shut(cell[-(ptrdiff_t)wide + 1]) ? 0 : OPEN_NE)
                                | (shut(cell[wide - 1]) ? 0 : OPEN_SW) | (shut(cell[wide + 1]) ? 0 : OPEN_SE);
                draw_border(y, 2 * x, open);
                continue;
            }
            bool held = false;
            if (frame->labels && frame->grabbing) {
                // the cell's world position, wrapped as the world wraps
                coord_t mask = (coord_t)(((uint64_t)1 << frame->side_bits) - 1);
                held = ((corner.x + (coord_t)x) & mask) == (frame->grab.x & mask)
                       && ((corner.y + (coord_t)y) & mask) == (frame->grab.y & mask);
            }
            draw_cell(y, 2 * x, t, frame->labels, held);
        }
    }
    free(tiles);
}


// how a text segment looks
static attr_t style_attr(style_t style)
{
    switch (style) {
        case STYLE_BOLD: return COLOR_PAIR(PAIR_TEXT) | A_BOLD;
        case STYLE_DIM:  return COLOR_PAIR(PAIR_DIM);
        case STYLE_GOOD: return COLOR_PAIR(PAIR_GOOD) | A_BOLD;
        case STYLE_WARNING: return COLOR_PAIR(PAIR_WARNING) | A_BOLD;
        case STYLE_DANGER: return COLOR_PAIR(PAIR_DANGER) | A_BOLD;
        case STYLE_CODE: return COLOR_PAIR(PAIR_CODE);
        case STYLE_RULE: return COLOR_PAIR(PAIR_DIM);
        case STYLE_SEPARATOR: return COLOR_PAIR(PAIR_SEPARATOR);
        default:         return COLOR_PAIR(PAIR_TEXT);
    }
}


// how a text segment looks, its attributes on top of its style
static attr_t segment_attr(const segment_t *seg, uint16_t marked)
{
    attr_t a = style_attr(seg->style);
    if ((seg->attrs & ATTR_DIM) && seg->style == STYLE_TEXT) a = COLOR_PAIR(PAIR_DIM);
    if (seg->link != 0 && seg->style == STYLE_TEXT) a = COLOR_PAIR(seg->link == marked ? PAIR_LINK_MARKED : PAIR_LINK);
    if (seg->attrs & ATTR_BOLD) a |= A_BOLD;
    if (seg->attrs & ATTR_ITALIC) a |= A_ITALIC;
    if (seg->attrs & ATTR_UNDERLINE) a |= A_UNDERLINE;
    return a;
}


// a tile as a segment: its letter on its colour, with a column of its colour on each side
static void draw_tile_segment(int y, int x, int room, tile_t t)
{
    char cell[4] = { ' ', tile_letter(t), ' ', '\0' };
    attr_t a = COLOR_PAIR(PAIR_LABEL + t) | (t == T_EMPTY ? 0 : A_BOLD);
    attron(a);
    mvaddnstr(y, x, cell, room);
    attroff(a);
}


// the status lines: each row cleared across the whole width, then its segments from column 1
static void draw_status(const frame_t *frame, int screen_cols, int screen_rows)
{
    for (size_t i = 0; i < frame->line_count && (int)i < screen_rows; i++) {
        attron(COLOR_PAIR(PAIR_TEXT));
        mvhline((int)i, 0, ' ', screen_cols);
        attroff(COLOR_PAIR(PAIR_TEXT));
        int col = 1;
        const status_line_t *line = &frame->lines[i];
        for (size_t k = 0; k < line->count && col < screen_cols; k++) {
            const segment_t *seg = &line->segments[k];
            if (seg->style == STYLE_TILE) {
                draw_tile_segment((int)i, col, screen_cols - col, seg->tile);
                col += 3;
                continue;
            }
            if (seg->style == STYLE_RULE) {
                attron(style_attr(STYLE_RULE));
                mvhline((int)i, col, ACS_HLINE, screen_cols - col);
                attroff(style_attr(STYLE_RULE));
                break;
            }
            if (seg->style == STYLE_SEPARATOR) {
                int len = (int)strlen(seg->text) < screen_cols - col ? (int)strlen(seg->text) : screen_cols - col;
                attron(style_attr(STYLE_SEPARATOR));
                mvhline((int)i, col, ACS_HLINE, len);
                attroff(style_attr(STYLE_SEPARATOR));
                col += len;
                continue;
            }
            attron(segment_attr(seg, 0));
            mvaddnstr((int)i, col, seg->text, screen_cols - col);
            attroff(segment_attr(seg, 0));
            col += (int)strlen(seg->text);
        }
    }
}


// ---------------------------------------------------------------------------------------------
// windows

// a box of the text colour: cleared inside, a line around it, its title in its top edge
static void draw_box(int top, int x, int height, int width, const char *title)
{
    attron(COLOR_PAIR(PAIR_TEXT));
    for (int r = 0; r < height; r++) mvhline(top + r, x, ' ', width);
    mvaddch(top, x, ACS_ULCORNER);
    mvaddch(top, x + width - 1, ACS_URCORNER);
    mvaddch(top + height - 1, x, ACS_LLCORNER);
    mvaddch(top + height - 1, x + width - 1, ACS_LRCORNER);
    mvhline(top, x + 1, ACS_HLINE, width - 2);
    mvhline(top + height - 1, x + 1, ACS_HLINE, width - 2);
    mvvline(top + 1, x, ACS_VLINE, height - 2);
    mvvline(top + 1, x + width - 1, ACS_VLINE, height - 2);
    attroff(COLOR_PAIR(PAIR_TEXT));
    char text[96];
    snprintf(text, sizeof text, " %s ", title);
    attron(COLOR_PAIR(PAIR_TEXT) | A_BOLD);
    mvaddnstr(top, x + 2, text, width - 4);
    attroff(COLOR_PAIR(PAIR_TEXT) | A_BOLD);
}


/**
    Where the lines of a window are drawn: they are laid out twice, once to count the rows
    (nothing drawn) and once to draw the rows that show.
*/
typedef struct {
    int width;          ///< the room for a row
    int y, x;           ///< where row `first` is drawn
    size_t first;       ///< the first row shown
    size_t shown;       ///< how many rows show
    bool draw;          ///< draw (or only count)
    size_t row;         ///< the row being laid out
    int col;            ///< the column in it
    int hang;           ///< the column the line's wrapped rows begin at
    uint16_t marked;    ///< the marked link (0: none)
    size_t jump_line;   ///< a line whose first row is noted (SIZE_MAX: none)
    size_t jump_row;    ///< that row
    menu_links_t links; ///< the links that show, of the rows from `first` on
} layout_t;


// a link's piece on the layout's row: which links show
static void note_link(layout_t *l, uint16_t link)
{
    if (l->row < l->first || l->row >= l->first + l->shown) return;
    if (l->links.first_shown == 0) l->links.first_shown = link;
    l->links.last_shown = link;
}

// `len` characters of a segment's text (or its tile, or its rule) at the layout's place, if that row shows
static void piece(layout_t *l, const segment_t *seg, const char *text, int len)
{
    if (seg->link != 0) note_link(l, seg->link);
    if (!l->draw || l->row < l->first || l->row >= l->first + l->shown) return;
    int y = l->y + (int)(l->row - l->first), x = l->x + l->col;
    if (seg->style == STYLE_TILE) {
        draw_tile_segment(y, x, l->width - l->col, seg->tile);
        return;
    }
    if (seg->style == STYLE_RULE || seg->style == STYLE_SEPARATOR) {
        attron(style_attr(seg->style));
        mvhline(y, x, ACS_HLINE, seg->style == STYLE_RULE ? l->width - l->col : len);
        attroff(style_attr(seg->style));
        return;
    }
    attron(segment_attr(seg, l->marked));
    mvaddnstr(y, x, text, len < l->width - l->col ? len : l->width - l->col);
    attroff(segment_attr(seg, l->marked));
}


// a line's width on one row: its text, its tiles (three columns each)
static int line_width(const status_line_t *line)
{
    int w = 0;
    for (size_t k = 0; k < line->count; k++) {
        const segment_t *seg = &line->segments[k];
        w += seg->style == STYLE_TILE ? 3 : seg->style == STYLE_RULE ? 0 : (int)strlen(seg->text);
    }
    return w;
}

// a new row, its text at the line's hang
static void wrap(layout_t *l)
{
    l->row++;
    l->col = l->hang;
}

/*
    One line: its segments left to right, wrapped at spaces where they would pass the width
    (a tile is never split; a word longer than a whole row is cut). A centered line that fits
    on one row starts at the middle; a rule takes the rest of its row.
*/
static void lay_out_line(layout_t *l, const status_line_t *line)
{
    l->col = 0;
    l->hang = line->hang > 0 && line->hang - 1 < l->width / 2 ? line->hang - 1 : 1;   // see status_line_t
    if (line->centered) {
        int w = line_width(line);
        if (w < l->width) l->col = (l->width - w) / 2;
    }
    for (size_t k = 0; k < line->count; k++) {
        const segment_t *seg = &line->segments[k];
        if (seg->style == STYLE_TILE) {
            if (l->col > 1 && l->col + 3 > l->width) wrap(l);
            piece(l, seg, nullptr, 3);
            l->col += 3;
            continue;
        }
        if (seg->style == STYLE_RULE) {
            piece(l, seg, nullptr, 0);
            l->col = l->width;
            continue;
        }
        if (seg->style == STYLE_SEPARATOR) {
            int len = (int)strlen(seg->text) < l->width - l->col ? (int)strlen(seg->text) : l->width - l->col;
            piece(l, seg, nullptr, len);
            l->col += len;
            continue;
        }
        for (const char *p = seg->text; *p != '\0';) {
            int space = *p == ' ', len = space;
            while (p[len] != '\0' && p[len] != ' ') len++;
            if (l->col + len > l->width && l->col > 1) {
                wrap(l);
                if (space) {        // a space is not carried over to a new row
                    p++;
                    len--;
                }
            }
            piece(l, seg, p, len);
            l->col += len;
            p += len;
        }
    }
    l->row++;
}

static size_t lay_out(layout_t *l, const window_t *w)
{
    l->row = 0;
    l->links = (menu_links_t){ 0 };
    for (size_t i = 0; i < w->line_count; i++) {
        if (i == l->jump_line) l->jump_row = l->row;
        lay_out_line(l, &w->lines[i]);
    }
    return l->row;
}


/*
    The widest a window may be: within the camera's margin, which the player never enters (the
    margin is a quarter of the cells, each two columns, from the edge), and under a quarter of
    the screen, with a column between it and the edge.
*/
static int window_room(int screen_cols)
{
    int room = 2 * ((screen_cols / 2) / 4) - 1;
    return room < (screen_cols - 1) / 4 ? room : (screen_cols - 1) / 4;
}


/*
    A box of the text colour (cleared inside, a line around it, the title in its top edge),
    its lines inside with a column of space on each side and an empty row above and below.
*/
static void draw_window(const window_t *w, int top, int screen_rows, int screen_cols)
{
    int width = w->width < window_room(screen_cols) ? w->width : window_room(screen_cols);
    if (width < 15) return;
    layout_t l = { .width = width - 4, .jump_line = SIZE_MAX };
    size_t rows = lay_out(&l, w);
    int height = (int)rows + 4 < screen_rows - top - 1 ? (int)rows + 4 : screen_rows - top - 1;
    if (height < 5) return;
    size_t shown = (size_t)height - 4, last = rows > shown ? rows - shown : 0;
    size_t first = w->scroll != nullptr ? *w->scroll : 0;
    if (first > last) first = last;
    if (w->scroll != nullptr) *w->scroll = first;
    int x = w->side == SIDE_RIGHT ? screen_cols - width - 1 : 1;

    draw_box(top, x, height, width, w->title);

    l = (layout_t){ .width = width - 4, .y = top + 2, .x = x + 2, .first = first, .shown = shown, .draw = true, .jump_line = SIZE_MAX };
    lay_out(&l, w);
    if (last > 0) {
        char where[32];
        int len = snprintf(where, sizeof where, "%zu/%zu", first + 1, last + 1);
        attron(COLOR_PAIR(PAIR_DIM));
        mvaddstr(top + height - 1, x + width - 3 - len, where);
        attroff(COLOR_PAIR(PAIR_DIM));
    }
}


// ---------------------------------------------------------------------------------------------
// menus

/// how far a menu row's description is indented, past the row's marker
constexpr int MENU_DETAIL_INDENT = 4;


/*
    One row: "> label" when selected, the input after the label (bold, with a cursor while
    selected: a bold "|" in the cell after it, unless `cursor` is off for this frame), the
    value at the right end; or, centered, only "> label" in the middle. A selected row is
    reversed across the whole box, its input too, so the cursor is black on white.
*/
static void draw_menu_row(const menu_row_t *row, bool selected, bool cursor, int y, int x, int width)
{
    char line[256];
    int room = width < (int)sizeof line - 1 ? width : (int)sizeof line - 1;
    int len = snprintf(line, sizeof line, "%s %s%s", selected ? ">" : " ", row->text, row->input ? ": " : "");
    if (len < 0) return;
    if (len > room) len = room;
    int label = len, input_at = len;
    if (row->centered) {        // the label moved to the middle (its marker counted, so it stays put when selected)
        int shift = (room - len) / 2;
        memmove(line + shift, line, (size_t)len);
        memset(line, ' ', (size_t)shift);
        len += shift;
    }
    if (selected || row->right != nullptr) {
        while (len < room) line[len++] = ' ';
    }
    line[len] = '\0';
    if (row->right != nullptr && !row->centered) {
        int right = (int)strlen(row->right);
        if (room - right > label) memcpy(line + room - right, row->right, (size_t)right);
    }
    attr_t a = COLOR_PAIR(PAIR_TEXT) | (selected ? A_REVERSE : 0);
    attron(a);
    mvaddnstr(y, x, line, room);
    attroff(a);
    if (row->input == nullptr || row->centered) return;
    int col = input_at;
    attron(a | A_BOLD);
    mvaddnstr(y, x + col, row->input, room - col);
    attroff(a | A_BOLD);
    col += (int)strlen(row->input);
    if (selected && cursor && col < room) {
        attron(a | A_BOLD);
        mvaddch(y, x + col, '|');
        attroff(a | A_BOLD);
    }
}


/*
    One line of a row's description, the `n` characters at `p`: wrapped at spaces to the width
    (a word longer than the width is cut), drawn dimmed from row y on, but never at or past row
    `limit`. Returns the rows it takes, drawn or not; an empty line still takes one.
*/
static int menu_detail_line(const char *p, int n, int y, int x, int width, int limit, bool draw)
{
    int rows = 0, at = 0;
    while (at < n && p[at] == ' ') at++;
    if (at == n) return 1;
    while (at < n) {
        int fit = 0;                    // the longest run of whole words within the width
        while (at + fit < n) {
            int end = fit;
            while (at + end < n && p[at + end] == ' ') end++;
            while (at + end < n && p[at + end] != ' ') end++;
            if (end > width) break;
            fit = end;
        }
        if (fit == 0) {                 // a word longer than the width: cut at the width
            while (fit < width && at + fit < n) fit++;
        }
        if (draw && y + rows < limit) {
            attron(COLOR_PAIR(PAIR_DIM));
            mvaddnstr(y + rows, x, p + at, fit);
            attroff(COLOR_PAIR(PAIR_DIM));
        }
        rows++;
        at += fit;
        while (at < n && p[at] == ' ') at++;
    }
    return rows;
}


/*
    A row's description: plain text, where '\n' breaks a line and each line is wrapped to the
    width (see menu_detail_line()). Returns the rows it takes, drawn or not.
*/
static int menu_detail(const char *text, int y, int x, int width, int limit, bool draw)
{
    if (width < 1) return 0;
    int rows = 0;
    const char *p = text;
    while (*p != '\0') {
        int n = (int)strcspn(p, "\n");
        rows += menu_detail_line(p, n, y + rows, x, width, limit, draw);
        p += n;
        if (*p == '\n') p++;
    }
    return rows;
}


/*
    The rows of the box a menu row takes: itself, its description (or the room for the tallest
    of the descriptions it can show), and an empty row after that unless it is the last.
*/
static int menu_row_height(const menu_view_t *m, size_t r, int inner)
{
    const menu_row_t *row = &m->rows[r];
    if (row->detail == nullptr && row->details == nullptr) return 1;
    int width = inner - MENU_DETAIL_INDENT;
    int detail = row->detail != nullptr ? menu_detail(row->detail, 0, 0, width, 0, false) : 0;
    for (size_t i = 0; row->details != nullptr && i < row->detail_count; i++) {
        int other = menu_detail(row->details[i], 0, 0, width, 0, false);
        if (other > detail) detail = other;
    }
    return 1 + detail + (r + 1 < m->count);
}


// the rows of the box the menu rows from `first` to `last` take, both included
static int menu_rows_height(const menu_view_t *m, size_t first, size_t last, int inner)
{
    int h = 0;
    for (size_t r = first; r <= last && r < m->count; r++) h += menu_row_height(m, r, inner);
    return h;
}


/*
    Which menu rows show, in `room` rows of the box: from `*top` on, moved so the selected row
    shows (with its description if it fits), and back up while the rows from there to the end
    fit, so no room is left empty that earlier rows could fill. Returns the rows of the box
    they take (at most `room`).
*/
static int menu_rows_shown(const menu_view_t *m, size_t *top, int room, int inner)
{
    size_t first = *top < m->count ? *top : 0, selected = m->selected < m->count ? m->selected : 0;
    if (selected < first) first = selected;
    while (first < selected && menu_rows_height(m, first, selected, inner) > room) first++;
    while (first > 0 && menu_rows_height(m, first - 1, m->count - 1, inner) <= room) first--;
    *top = first;
    int used = 0;
    for (size_t r = first; r < m->count && used < room; r++) used += menu_row_height(m, r, inner);
    return used < room ? used : room;
}


/*
    The box: the title in its edge, the subtitle on its first row, an empty row, the rows (or
    lines), an empty row, the footer, the bottom edge. As many rows show as the screen allows.
*/
static void draw_menu(const menu_view_t *m, int screen_rows, int screen_cols)
{
    if (screen_rows < 8 || screen_cols < 30) {
        attron(COLOR_PAIR(PAIR_TEXT));
        mvaddstr(0, 0, "the terminal is too small");
        attroff(COLOR_PAIR(PAIR_TEXT));
        return;
    }
    int width = m->width < screen_cols - 2 ? m->width : screen_cols - 2, inner = width - 4, room = screen_rows - 8;
    size_t top = m->top != nullptr ? *m->top : 0, total = 0;
    int shown;
    layout_t l = { .width = inner, .marked = m->link, .jump_line = m->jump ? m->jump_line : SIZE_MAX };
    if (m->count > 0) {
        shown = menu_rows_shown(m, &top, room, inner);
    } else {
        total = lay_out(&l, &(window_t){ .lines = m->lines, .line_count = m->line_count });
        shown = total < (size_t)room ? (int)total : room;
        if (m->jump && m->jump_line < m->line_count) top = l.jump_row;
        if (top + (size_t)shown > total) top = total > (size_t)shown ? total - (size_t)shown : 0;
    }
    if (shown < 1) shown = 1;
    if (m->top != nullptr) *m->top = top;

    int height = shown + 6, x = (screen_cols - width) / 2, y = (screen_rows - height) / 2;
    draw_box(y, x, height, width, m->title);
    // where in a long text the box is: its first and last row shown, of all, at the right of the subtitle's row
    char position[48] = "";
    if (m->position && m->count == 0 && total > (size_t)shown) {
        snprintf(position, sizeof position, "%zu-%zu/%zu", top + 1, top + (size_t)shown, total);
    }
    int position_len = (int)strlen(position);
    attron(COLOR_PAIR(PAIR_DIM));
    if (m->subtitle != nullptr) mvaddnstr(y + 1, x + 2, m->subtitle, position_len > 0 ? inner - position_len - 1 : inner);
    if (position_len > 0 && position_len < inner) mvaddstr(y + 1, x + 2 + inner - position_len, position);
    attroff(COLOR_PAIR(PAIR_DIM));
    if (m->count > 0) {
        int row_y = y + 3, limit = y + 3 + shown;
        for (size_t r = top; r < m->count && row_y < limit; r++) {
            draw_menu_row(&m->rows[r], r == m->selected, !m->cursor_hidden, row_y, x + 2, inner);
            if (m->rows[r].detail != nullptr) {
                menu_detail(m->rows[r].detail, row_y + 1, x + 2 + MENU_DETAIL_INDENT, inner - MENU_DETAIL_INDENT, limit, true);
            }
            row_y += menu_row_height(m, r, inner);
        }
    } else {
        l = (layout_t){ .width = inner, .y = y + 3, .x = x + 2, .first = top, .shown = (size_t)shown, .draw = true,
                        .marked = m->link, .jump_line = SIZE_MAX };
        lay_out(&l, &(window_t){ .lines = m->lines, .line_count = m->line_count });
        if (m->links != nullptr) *m->links = l.links;
    }
    if (m->footer != nullptr) {
        attr_t a = m->footer_bold ? (COLOR_PAIR(PAIR_TEXT) | A_BOLD) : COLOR_PAIR(PAIR_DIM);
        attron(a);
        mvaddnstr(y + height - 2, x + 2, m->footer, inner);
        attroff(a);
    }
}


void render_frame(const frame_t *frame)
{
    int screen_rows, screen_cols;
    getmaxyx(stdscr, screen_rows, screen_cols);
    int rows = screen_rows > 0 ? screen_rows : 1, cols = screen_cols / 2 > 0 ? screen_cols / 2 : 1;
    follow(frame, rows, cols);

    erase();
    attron(COLOR_PAIR(PAIR_TILE + T_EMPTY));
    for (int y = 0; y < screen_rows; y++) mvhline(y, 0, ' ', screen_cols);
    attroff(COLOR_PAIR(PAIR_TILE + T_EMPTY));
    draw_world(frame, rows, cols);
    // windows start a row below the status lines, so the two stay apart
    int top = (int)frame->line_count + 1;
    for (size_t i = 0; i < frame->window_count; i++) draw_window(&frame->windows[i], top, screen_rows, screen_cols);
    draw_status(frame, screen_cols, screen_rows);
    if (frame->menu != nullptr) draw_menu(frame->menu, screen_rows, screen_cols);
    refresh();
}
