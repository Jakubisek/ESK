#ifndef ECONOMY_H
#define ECONOMY_H

#include "engines/common/game.h"

/**
    @file
    The economy of the modes that keep a score (freeplay): what the upgrades cost and what they
    do. Upgrades never change the world's rules: they only change how much score things give
    and cost. Every level costs more than the last: the first price, multiplied by the upgrade's
    growth (in tenths) and rounded down once per level, saturating instead of overflowing.

    The prices and growths are v32's (block capacity 2000 and x1.5, the player's reward 2000
    and x1.3, the machines' reward 3000 and x1.6): the player's own reward is the cheap one,
    worth buying while score blocks are made by hand; once machines make them, theirs takes
    over. v32's fourth upgrade, the world's size, has no place here: a world's size never
    changes.

    TODO: the upgrades are bought and logged, but change nothing yet
*/

/// the highest level of an upgrade
constexpr uint32_t UPGRADE_MAX_LEVEL = 100000;


/**
 * Whether a mode keeps a score (and so has an economy: prices, upgrades).
 *
 * @param mode the mode
 * @return true for freeplay
 */
bool economy_on(game_mode_t mode);


/**
 * The upgrade's name, for the screen.
 *
 * @param upgrade the upgrade
 * @return its name ("block capacity", ...)
 */
const char *economy_upgrade_name(upgrade_t upgrade);


/**
 * The price of an upgrade's next level.
 *
 * @param state the state of play (its upgrades' levels)
 * @param upgrade the upgrade
 * @return the price, UINT64_MAX if it would not fit
 */
uint64_t economy_price(const play_state_t *state, upgrade_t upgrade);


/**
 * Buys an upgrade's next level, if the mode has an economy, the upgrade exists, is not at its
 * highest level and the score pays for it; otherwise nothing changes.
 *
 * @param state the state of play
 * @param mode the mode
 * @param upgrade the upgrade
 * @return true if it was bought
 */
bool economy_buy(play_state_t *state, game_mode_t mode, uint8_t upgrade);

#endif // ECONOMY_H
