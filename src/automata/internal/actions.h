#ifndef ACTIONS_H
#define ACTIONS_H

#include "automata/automata.h"

/**
    @file
    The player's actions (see "The player" in docs/rules.md). An action happens between ticks,
    and never runs one.

    The grab is cleared at the start of every action; only the action itself can grab again
    (a repeated failed push grabs the same tile again, so the grab lasts).

    Of the creative rules, only the generator's copy belongs here; every other creative feature
    belongs to the engine, or to tools outside the game.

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
