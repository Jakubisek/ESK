#include "automata/internal/actions.h"
#include "automata/internal/events.h"
#include "automata/internal/lines.h"
#include "automata/internal/moving.h"
#include "automata/internal/state.h"
#include "automata/internal/util.h"
#include "automata/internal/world.h"
#include "automata/tiles.h"

// moves the player from where it stands to `to`, which is empty by now
static bool move_player(automata_t *a, pos_t to, events_t *events)
{
    pos_t from = a->world.player;
    if (!world_set(&a->world, from, T_EMPTY) || !world_set(&a->world, to, T_PLAYER)) return false;
    events->player_moved = true;
    return true;
}


/*
    Pushes the tile ahead of the player one cell along its own line, if that cell is empty.
    The tile is written to its new cell first and then overwritten by the player, so no cell is
    ever empty in between.

    A fusion block (never warpable, so its next cell is the real one) can also be pushed onto a
    fusible tile: it then fuses as in a tick, through the same code (move_fusion_block()).
*/
static bool try_push(automata_t *a, pos_t at, dir_t dir, bool *pushed, events_t *events)
{
    world_t *world = &a->world;
    tile_t tile = world_get(world, at);
    pos_t to;
    *pushed = false;
    if (!line_ahead(world, at, dir, tile_is(tile, TAG_WARPABLE), &to)) return true;
    tile_t ahead = world_get(world, to);

    if (tile == T_FUSION && ahead != T_EMPTY && tile_is(ahead, TAG_FUSIBLE)) {
        if (!move_fusion_block(a, at, to, dir, events)) return false;
    } else if (ahead == T_EMPTY) {
        if (!world_set(world, to, tile)) return false;
    } else {
        return true;
    }
    if (!move_player(a, at, events)) return false;
    *pushed = true;
    return true;
}


/*
    Step or push, and the grab after a failed push. A corridor that leads back to the player
    itself gives it nowhere to go, so nothing happens.
*/
static bool step_or_push(automata_t *a, dir_t dir, events_t *events)
{
    world_t *world = &a->world;
    pos_t pos = world->player, ahead;
    if (!line_ahead(world, pos, dir, true, &ahead)) return true;
    tile_t tile = world_get(world, ahead);
    if (tile == T_EMPTY) return move_player(a, ahead, events);

    bool pushed;
    if (!try_push(a, ahead, dir, &pushed, events)) return false;
    if (pushed) return true;

    bool next_to = pos_equal(ahead, world_step(world, pos, dir));
    if (next_to && tile_is(tile, TAG_MOVABLE)) {
        a->grabbing = true;
        a->grab = ahead;
        a->grab_dir = dir;
    }
    return true;
}


/*
    A pull: the player and the grabbed tile both move one real cell, rigidly. Both cells they
    move to must be empty, except that the tile may move into the cell the player leaves, so a
    pull never pushes anything. Bonds and weight do not matter. If the player's own next cell is
    across warp space, the pull breaks and the action is an ordinary step or push instead.

    A generator pulled directly away from matter leaves matter behind, by the generator rule of
    a tick: the conditions are judged before the pull, and the spawn must fit the budget.

    Under the creative rules the player's generator copies whatever regular tile it is pulled
    away from (anything but empty, the player and the border), matter included, with the same
    conditions but no budget: it is a copy, not a spawn, so it is counted only as created.
*/
static bool pull(automata_t *a, pos_t cell, dir_t dir, rules_t rules, uint64_t max_spawns, events_t *events)
{
    world_t *world = &a->world;
    pos_t pos = world->player, next;
    if (!line_ahead(world, pos, dir, true, &next) || !pos_equal(next, world_step(world, pos, dir))) {
        return step_or_push(a, dir, events);
    }
    pos_t to = world_step(world, cell, dir);
    if (world_get(world, next) != T_EMPTY) return true;
    if (world_get(world, to) != T_EMPTY && !pos_equal(to, pos)) return true;

    // a generator's neighbour behind it is the one it sees, across warp space too (see spawning.c)
    tile_t tile = world_get(world, cell);
    pos_t seen;
    tile_t behind = line_ahead(world, cell, dir_opposite(dir), true, &seen) ? world_get(world, seen) : T_EMPTY;
    bool generates = tile == T_GEN && !line_touches_warp(world, cell);
    bool copies = generates && rules == RULES_CREATIVE
                  && behind != T_EMPTY && behind != T_PLAYER && behind != T_BORDER;
    bool spawns = generates && rules == RULES_NORMAL && behind == T_MATTER;

    // the tile is written last: it may land on the player's old cell
    if (!world_set(world, cell, T_EMPTY) || !world_set(world, pos, T_EMPTY)) return false;
    if (!world_set(world, next, T_PLAYER) || !world_set(world, to, tile)) return false;
    events->player_moved = true;

    if (copies) {
        return event_add(&a->event_log, events, cell, EVENT_CREATED, behind) && world_set(world, cell, behind);
    }
    if (!spawns || max_spawns < 1) return true;
    if (!world_set(world, cell, T_MATTER)) return false;
    if (!event_add(&a->event_log, events, cell, EVENT_CREATED, T_MATTER)) return false;
    if (!event_add(&a->event_log, events, cell, EVENT_SPAWN, T_MATTER)) return false;
    return true;
}


/*
    The grab is cleared first, whatever the action; a grabbed cell that is empty by now holds
    nothing to pull. With a grab, any direction but the one of the failed push is a pull.
*/
bool player_action(automata_t *a, dir_t dir, rules_t rules, uint64_t max_spawns, events_t *events)
{
    bool grabbed = a->grabbing && world_get(&a->world, a->grab) != T_EMPTY;
    a->grabbing = false;
    if (grabbed && dir != a->grab_dir) return pull(a, a->grab, dir, rules, max_spawns, events);
    return step_or_push(a, dir, events);
}
