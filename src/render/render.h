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
    large screen. Status lines, made of styled segments, cover the top rows.

    The world is read through a function the frame names (read_tiles_t), so a frame can show
    any world: a game's automata, a snapshot decoded for seeking back, a tutorial's level.
    Frames will grow further layers (menus, help windows, dialogs) as the engines need them.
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
    RKEY_OTHER,             ///< anything else
};

/**
    How a segment of a status line looks.
*/
typedef enum : uint8_t {
    STYLE_TEXT,
    STYLE_BOLD,
    STYLE_DIM,
} style_t;

/**
    A piece of a status line.
*/
typedef struct {
    style_t style;
    const char *text;
} segment_t;

/**
    One status line: its segments, left to right.
*/
typedef struct {
    const segment_t *segments;
    size_t count;
} status_line_t;

/**
    Reads a rectangle of tiles, row by row, as automata_read_rect() does (which fits as it is,
    with the automata as the source).
*/
typedef void (*read_tiles_t)(const void *source, pos_t corner, size_t w, size_t h, tile_t *out);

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
