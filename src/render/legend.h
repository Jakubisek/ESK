#ifndef LEGEND_H
#define LEGEND_H

#include "render/render.h"
#include "render/status.h"

/**
    @file
    The legend: two windows the player can open (L cycles them: recipes, blocks, both, none).
    The recipes of fusion stand at the right edge, one per line ("W + N = B", each tile on its
    colour); the blocks at the left edge, each with its name, its weight and its tags. Both can
    be scrolled when they do not fit.
*/

/**
    Which windows of the legend are open.
*/
typedef enum : uint8_t {
    LEGEND_NONE = 0,
    LEGEND_RECIPES = 1,
    LEGEND_BLOCKS = 2,
    LEGEND_BOTH = LEGEND_RECIPES | LEGEND_BLOCKS,
} legend_shown_t;

/**
    The legend: what it shows, where each window is scrolled to, and its contents.
*/
typedef struct {
    legend_shown_t shown;
    size_t scroll_recipes;
    size_t scroll_blocks;
    status_t recipes;           ///< the recipe window's lines
    status_t blocks;            ///< the block window's lines
} legend_t;


/**
 * Fills a legend with its contents, closed.
 *
 * @param legend the legend
 */
void legend_init(legend_t *legend);


/**
 * Opens the next windows: recipes, blocks, both, none.
 *
 * @param legend the legend
 */
void legend_cycle(legend_t *legend);


/**
 * Scrolls the open windows by some lines (up when negative); a window does not scroll past
 * its ends.
 *
 * @param legend the legend
 * @param lines how far
 */
void legend_scroll(legend_t *legend, int lines);


/**
 * The open windows, for a frame.
 *
 * @param legend the legend
 * @param out receives them (room for two)
 * @return how many there are
 */
size_t legend_windows(legend_t *legend, window_t out[2]);

#endif // LEGEND_H
