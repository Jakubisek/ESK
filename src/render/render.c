#include "render/render.h"

#include <ncurses.h>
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
    [T_BORDER] = 16,    // the edge of the world looks empty
    [T_PLAYER] = 231,   // white
};

enum { COLOR_TEXT_WHITE = 231, COLOR_TEXT_GRAY = 244, COLOR_TEXT_BLACK = 16 };

// the colour pairs: one per tile (a solid block), then the text styles
enum { PAIR_TILE = 1, PAIR_TEXT = PAIR_TILE + T_COUNT, PAIR_DIM, PAIR_COUNT };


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
        return "this terminal does not show 256 colours (try TERM=xterm-256color)";
    }
    for (tile_t t = 0; t < T_COUNT; t++) init_pair((short)(PAIR_TILE + t), PALETTE[t], PALETTE[t]);
    init_pair(PAIR_TEXT, COLOR_TEXT_WHITE, COLOR_TEXT_BLACK);
    init_pair(PAIR_DIM, COLOR_TEXT_GRAY, COLOR_TEXT_BLACK);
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

static void draw_world(const frame_t *frame, int rows, int cols)
{
    size_t count = (size_t)rows * (size_t)cols;
    tile_t *tiles = malloc(count * sizeof *tiles);
    if (tiles == nullptr) return;       // the frame stays black; the next one may have memory
    pos_t corner = { (coord_t)camera.x, (coord_t)camera.y };
    frame->read(frame->source, corner, (size_t)cols, (size_t)rows, tiles);
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < cols; x++) {
            tile_t t = tiles[(size_t)y * (size_t)cols + (size_t)x];
            if (t == T_EMPTY || t >= T_COUNT) continue;
            attron(COLOR_PAIR(PAIR_TILE + t));
            mvaddstr(y, 2 * x, "  ");
            attroff(COLOR_PAIR(PAIR_TILE + t));
        }
    }
    free(tiles);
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
            attr_t a = seg->style == STYLE_DIM ? COLOR_PAIR(PAIR_DIM)
                     : seg->style == STYLE_BOLD ? (COLOR_PAIR(PAIR_TEXT) | A_BOLD) : COLOR_PAIR(PAIR_TEXT);
            attron(a);
            mvaddnstr((int)i, col, seg->text, screen_cols - col);
            attroff(a);
            col += (int)strlen(seg->text);
        }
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
    draw_status(frame, screen_cols, screen_rows);
    refresh();
}
