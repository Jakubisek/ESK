#ifndef RENDER_H
#define RENDER_H

#include "automata/automata.h"

/**
    @file
    Everything on screen, and the keyboard: the only part of ESK that uses curses. The engines
    describe what to show, frame by frame, and read keys as plain codes; nothing of curses
    reaches them.

    A frame shows a world through a camera that follows the player: every cell is two columns
    wide (a square on most terminals), each tile a solid block of its colour, empty cells
    black. The camera keeps the player in the middle half of the screen, moving only when the
    player would leave it, and centres on the player at the first frame and after the terminal
    is resized. A world that wraps around is shown wrapping: a small world repeats across a
    large screen. Status lines, made of styled segments, cover the top rows. Windows (boxes
    with a title and lines) stand at the left and right edges, an empty row below them: always narrower than
    the margin the camera keeps around the player, so they never hide the player.

    The label view writes each tile's letter on its colour (the colours are not the only way
    to tell tiles apart), and marks the tile the player holds.

    The world is read through a function the frame names (read_tiles_t), so a frame can show
    any world: a game's automata, a snapshot decoded for seeking back, a tutorial's level.
    A menu stands in the middle of the screen, over everything: a box with a title, a dimmed
    subtitle, either selectable rows or lines of text, and a footer (the keys, or a message).
*/

/**
    Key codes: a character (a byte) is its own code, the rest are these.
*/
enum {
    RKEY_NONE = -1,         ///< no key within the time asked for
    RKEY_UP = 0x100,
    RKEY_DOWN,
    RKEY_LEFT,
    RKEY_RIGHT,
    RKEY_ESC,
    RKEY_SAVE,              ///< Ctrl+S
    RKEY_INTERRUPT,         ///< Ctrl+C (the terminal sends it as a key, it stops nothing)
    RKEY_RESIZE,            ///< the terminal changed size
    RKEY_WHEEL_UP,          ///< the mouse wheel
    RKEY_WHEEL_DOWN,
    RKEY_PAGE_UP,
    RKEY_PAGE_DOWN,
    RKEY_HOME,
    RKEY_END,
    RKEY_ENTER,
    RKEY_BACKSPACE,
    RKEY_BACKTAB,           ///< Shift+Tab (Tab itself is '\t')
    RKEY_OTHER,             ///< anything else
};

/**
    How a segment of a status line looks.
*/
typedef enum : uint8_t {
    STYLE_TEXT,
    STYLE_BOLD,
    STYLE_DIM,
    STYLE_TILE,         ///< a tile: its letter on its colour, three columns wide (the text is not used)
    STYLE_GOOD,         ///< bold green: fine, for now
    STYLE_WARNING,      ///< bold orange: worth a look
    STYLE_DANGER,       ///< bold red: look now
    STYLE_CODE,         ///< white on dark gray: a key, a name, a command
    STYLE_RULE,         ///< a dim horizontal line across the rest of the row (the text is not used)
    STYLE_SEPARATOR,    ///< a dimmer horizontal line as wide as its text, cut at the row's end (never wrapped)
} style_t;

/**
    Attributes a text segment can have on top of its style, any of them together (a terminal
    without italics shows italic text upright).
*/
enum : uint8_t {
    ATTR_BOLD = 1,
    ATTR_ITALIC = 2,
    ATTR_UNDERLINE = 4,
    ATTR_DIM = 8,       ///< the dim colour instead of the text's (on STYLE_TEXT)
};

/**
    A piece of a line.
*/
typedef struct {
    style_t style;
    const char *text;
    tile_t tile;        ///< for STYLE_TILE
    uint8_t attrs;      ///< ATTR_* on top of the style
    uint16_t link;      ///< the link it is part of, numbered from 1 in its text (0: none; see menu_view_t)
} segment_t;

/**
    One status line: its segments, left to right.
*/
typedef struct {
    const segment_t *segments;
    size_t count;
    uint8_t hang;       ///< the column the rows it wraps onto begin at, plus one (0: the default, column 1)
    bool centered;      ///< in the middle of its room, if it fits on one row (in windows and menus)
} status_line_t;

/**
    The edge of the screen a window stands at.
*/
typedef enum : uint8_t {
    SIDE_LEFT,
    SIDE_RIGHT,
} side_t;

/**
    A window: a box with a title and lines, at the left or right edge, below the status lines.
    Lines too long for it are wrapped at spaces (the rest at the line's hang, see
    status_line_t), and if they do not all fit, it shows them from `*scroll` on (which it
    corrects if it is too far) and where it is ("3/7") at its bottom. A window that would be narrower than 15 columns is not
    shown at all.
*/
typedef struct {
    side_t side;
    const char *title;
    const status_line_t *lines;
    size_t line_count;
    int width;                      ///< the width it wants, its box included (it may get less)
    size_t *scroll;                 ///< the first line shown, or nullptr: from the first
} window_t;

/**
    One row of a menu.
*/
typedef struct {
    const char *text;               ///< its label
    const char *right;              ///< a value shown at the right end ("on", "matter"), or nullptr
    const char *input;              ///< text being typed, shown after the label with a cursor, or nullptr
    const char *detail;             ///< a dimmed description under the row, wrapped to the box ('\n' breaks a line), or nullptr
    const char *const *details;     ///< every description the row can show, detail among them, or nullptr: the row keeps
                                    ///< room for the tallest, so the rows below stay put when the description changes
    size_t detail_count;            ///< how many details there are
    bool centered;                  ///< in the middle of the box (a button rather than a setting)
} menu_row_t;

/**
    The links a menu's text shows, as its last frame drew it: the first and the last (both 0
    if none shows).
*/
typedef struct {
    uint16_t first_shown, last_shown;
} menu_links_t;

/**
    A menu: a box in the middle of the screen. It shows its rows (the selected one marked, each
    with its description under it, a long list from `*top` on, which it corrects to keep the
    selected row in view), or if it has none, its lines of text (wrapped like a window's, from
    `*top` on, and corrected likewise).

    The text may hold links (segment_t's link): they are drawn underlined in the link colour,
    the marked one (`link`) in reverse. Before drawing, the menu scrolls if it is asked to, to
    put line `jump_line` at the top (`jump`); after drawing, it tells which links show
    (`links`), so the caller can move the mark among them without knowing how the text wrapped.
*/
typedef struct {
    const char *title;
    const char *subtitle;           ///< dimmed, under the title, or nullptr
    const menu_row_t *rows;
    size_t count;
    size_t selected;
    const status_line_t *lines;     ///< the text, when there are no rows
    size_t line_count;
    const char *footer;             ///< the keys, or a message
    bool footer_bold;               ///< the footer is a message
    int width;                      ///< the width it wants, its box included (it may get less)
    bool cursor_hidden;             ///< the input's cursor is off in this frame (it blinks as the engine times it)
    size_t *top;                    ///< the first row or line shown, or nullptr: from the first
    uint16_t link;                  ///< the marked link of the text (0: none)
    bool jump;                      ///< scroll so `jump_line` is the first row shown
    size_t jump_line;               ///< a line of the text (see `jump`)
    menu_links_t *links;            ///< receives the links that show, or nullptr
    bool position;                  ///< text longer than the box tells which of its rows show ("12-35/456"), right of the subtitle
} menu_view_t;

/**
    Reads a rectangle of tiles, row by row, as automata_read_rect() does (which fits as it is,
    with the automata as the source). A cell may also be read as TILE_HIDDEN.
*/
typedef void (*read_tiles_t)(const void *source, pos_t corner, size_t w, size_t h, tile_t *out);

/**
    A cell the engine does not show (the far side of a closed world, say): drawn black, and to
    the border's outline it counts as border, the edge of what is shown, so no line faces it.
*/
constexpr tile_t TILE_HIDDEN = T_COUNT;

/**
    What one frame shows.
*/
typedef struct {
    read_tiles_t read;              ///< reads the world
    const void *source;             ///< what `read` reads from
    uint8_t side_bits;              ///< the world wraps every 2^side_bits cells
    pos_t player;                   ///< where the camera looks
    const status_line_t *lines;     ///< the status lines, over the top rows
    size_t line_count;
    const window_t *windows;        ///< the windows, over the world
    size_t window_count;
    bool labels;                    ///< the label view: every tile's letter, the held tile in the player's colours
    bool grabbing;                  ///< the player holds a tile
    pos_t grab;                     ///< where, if it does
    const menu_view_t *menu;        ///< a menu over everything, or nullptr
} frame_t;


/**
 * Takes over the terminal. Needs a terminal with 256 colours.
 *
 * @return nullptr on success, otherwise why it failed (the terminal is then left as it was)
 */
const char *render_open(void);


/**
 * Gives the terminal back.
 */
void render_close(void);


/**
 * The next key, waiting at most `timeout_ms` for it (0: only a key already waiting).
 *
 * @param timeout_ms the longest wait, in milliseconds
 * @return the key's code, or RKEY_NONE
 */
int render_key(int timeout_ms);


/**
 * Draws a frame and shows it.
 *
 * @param frame what to show
 */
void render_frame(const frame_t *frame);


/**
 * Centres the camera on the player at the next frame (as after a resize, or when another
 * world is shown).
 */
void render_recenter(void);

#endif // RENDER_H
