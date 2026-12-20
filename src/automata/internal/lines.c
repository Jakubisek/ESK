#include "automata/internal/lines.h"


static bool same_pos(pos_t a, pos_t b)
{
    return a.x == b.x && a.y == b.y;
}


bool line_touches_warp(const world_t *world, pos_t pos)
{
    for (dir_t d = DIR_UP; d <= DIR_RIGHT; d++) {
        if (world_get(world, world_step(world, pos, d)) == T_WARP) return true;
    }
    return false;
}


bool line_pos_in_wspace(const world_t *world, pos_t pos)
{
    return world_get(world, pos) == T_EMPTY && line_touches_warp(world, pos);
}


// search keeps going through warp space until it reaches its end or the starting position
bool line_ahead(const world_t *world, pos_t from, dir_t dir, bool warpable, pos_t *next)
{
    from = world_wrap(world, from);
    pos_t pos = world_step(world, from, dir);
    if (warpable) {
        // pos is taken mod world size (or is stopped by the border)
        while (!same_pos(pos, from) && line_pos_in_wspace(world, pos)) {
            pos = world_step(world, pos, dir);
        }
    }
    if (same_pos(pos, from)) return false;
    *next = pos;
    return true;
}
