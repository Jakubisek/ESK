#include "render/legend.h"
#include "automata/tiles.h"
#include "render/names.h"

/// the widths the windows want, their boxes included
enum { RECIPES_WIDTH = 19, BLOCKS_WIDTH = 30 };


/*
    The recipes, an empty line between two; the blocks (all but empty cells and the border),
    each its tile and name, then its weight and tags dimmed, an empty line between two.
*/
void legend_init(legend_t *legend)
{
    *legend = (legend_t){ .shown = LEGEND_NONE };
    status_clear(&legend->recipes);
    for (size_t i = 0; i < tile_recipe_count(); i++) {
        tile_t a, b, product;
        tile_recipe_at(i, &a, &b, &product);
        if (i > 0) status_line(&legend->recipes);
        status_line(&legend->recipes);
        status_add_tile(&legend->recipes, a);
        status_add(&legend->recipes, STYLE_DIM, " + ");
        status_add_tile(&legend->recipes, b);
        status_add(&legend->recipes, STYLE_DIM, " = ");
        status_add_tile(&legend->recipes, product);
    }

    status_clear(&legend->blocks);
    bool first = true;
    for (tile_t t = 0; t < T_COUNT; t++) {
        if (t == T_EMPTY || t == T_BORDER) continue;
        if (!first) status_line(&legend->blocks);
        first = false;
        status_line(&legend->blocks);
        status_add_tile(&legend->blocks, t);
        status_add(&legend->blocks, STYLE_BOLD, " %s", tile_name(t));
        status_line(&legend->blocks);
        status_add(&legend->blocks, STYLE_DIM, " %s", weight_name(tile_weight(t)));
        for (unsigned bit = 0; bit < 8; bit++) {
            tag_t tag = (tag_t)(1u << bit);
            if (tile_is(t, tag)) status_add(&legend->blocks, STYLE_DIM, " %s", tag_name(tag));
        }
    }
}


void legend_cycle(legend_t *legend)
{
    static const legend_shown_t NEXT[] = {
        [LEGEND_NONE] = LEGEND_RECIPES, [LEGEND_RECIPES] = LEGEND_BLOCKS,
        [LEGEND_BLOCKS] = LEGEND_BOTH, [LEGEND_BOTH] = LEGEND_NONE,
    };
    legend->shown = NEXT[legend->shown];
}


// a window corrects its own scroll when it is drawn, so only going below the top is stopped here
static void scroll_one(size_t *scroll, int lines)
{
    if (lines < 0 && (size_t)-lines > *scroll) *scroll = 0;
    else *scroll = (size_t)((int64_t)*scroll + lines);
}


void legend_scroll(legend_t *legend, int lines)
{
    if (legend->shown & LEGEND_RECIPES) scroll_one(&legend->scroll_recipes, lines);
    if (legend->shown & LEGEND_BLOCKS) scroll_one(&legend->scroll_blocks, lines);
}


size_t legend_windows(legend_t *legend, window_t out[2])
{
    size_t count = 0;
    if (legend->shown & LEGEND_RECIPES) {
        out[count++] = (window_t){ .side = SIDE_RIGHT, .title = "Recipes [L]", .lines = legend->recipes.lines,
                                   .line_count = legend->recipes.count, .width = RECIPES_WIDTH, .scroll = &legend->scroll_recipes };
    }
    if (legend->shown & LEGEND_BLOCKS) {
        out[count++] = (window_t){ .side = SIDE_LEFT, .title = "Blocks [L]", .lines = legend->blocks.lines,
                                   .line_count = legend->blocks.count, .width = BLOCKS_WIDTH, .scroll = &legend->scroll_blocks };
    }
    return count;
}
