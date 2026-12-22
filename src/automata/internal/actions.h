#ifndef ACTIONS_H
#define ACTIONS_H

#include "automata/automata.h"

/**
    @file
    The player's actions. An action is instant: it happens between ticks, and never runs one.

    The grab is cleared at the start of every action; only the action itself can grab again
    (a repeated failed push grabs the same tile again, so the grab lasts).

    Step or push: the player looks at its next cell along the line, jumping a warp corridor if
    there is one (it is warpable). An empty cell is a step. Any other tile is pushed, exactly
    one tile, ignoring its bonds and its weight: it moves to its own next cell along the line
    (through warp space only if it is warpable), which must be empty, and the player takes its
    place. Score and border tiles can be pushed this way; the border band always has more border
    behind it, so a push into the band always fails. A fusion block can also be pushed onto a
    fusible tile, and fuses exactly as in a tick (see moving.h).

    A failed push grabs the tile, as long as it is directly next to the player (not across warp
    space) and is not immovable.

    Pull: with a grab, an action in any direction but the one of the failed push moves the
    player and the grabbed tile together, one real cell, ignoring bonds and weight. Both cells
    must be empty, except that the tile may take the player's old cell, so a pull never pushes
    anything. If the player's own next cell is across warp space, the pull breaks and the player
    steps alone. A generator pulled directly away from matter spawns matter, as in a tick, if
    the budget allows it.

    The creative rules change one thing: a generator the player pulls directly away from any
    regular tile (anything but empty, the player and the border) leaves a copy of that tile,
    under the same conditions, but as a copy rather than a spawn, so without a budget. Every other
    creative feature belongs to the engine, or to tools outside the game.

    Everything an action reads lies on a few cells around the player, or along one line through
    a warp corridor, so an action costs next to nothing compared with a tick.
*/


/**
 * Carries out one action of the player.
 *
 * @param a the automata
 * @param dir the direction the player moves in
 * @param rules the rules the action follows
 * @param max_spawns the most spawns the action may have; with more, none happen
 * @param events the action's events, to which everything it changes is added
 * @return true on success, false if memory ran out (the world may then be half changed)
 */
bool player_action(automata_t *a, dir_t dir, rules_t rules, uint64_t max_spawns, events_t *events);

#endif // ACTIONS_H
