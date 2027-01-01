#ifndef ECONOMY_H
#define ECONOMY_H

#include "engines/common/game.h"

/**
    @file
    The economy of the modes that keep a score (freeplay and survival). None of it changes the
    world's rules: it only decides how much score things give and cost, and whether generators
    can pay. The player's version is "Game modes and score" in docs/controls.md; this one has
    the exact numbers.

    - The score starts at ECONOMY_START_SCORE. Every score block destroyed gives its reward:
      SCORE_PER_BLOCK, and ECONOMY_REWARD_STEP more per level of the reward upgrades (the
      player's for its own actions, the machines' for the ticks).
    - Every matter a generator makes costs score, by how much the world holds: every block
      counts (anything but empty cells, the player and the border; a matter background too):
          cost = 1 + (blocks - 1) / capacity,  capacity = ECONOMY_CAPACITY + ECONOMY_CAPACITY_STEP per level
      All the matter of one step is paid together, or none is made: the step's budget, the
      score divided by the cost, both as they are before the step, is the most spawns the
      automata may make (all or nothing, see automata_step_world()).
    - In survival every move that moves the player costs 1 (grabs and failed pushes are free),
      and a pull keeps that 1 back from what its generator may spend. A score of 0, reached any
      way, loses the world.
    - Reaching ECONOMY_GOAL marks the goal reached; nothing else changes.

    Upgrades: every level costs more than the last: the first price, multiplied by the
    upgrade's growth (in tenths) and rounded down once per level, saturating instead of
    overflowing. The prices and growths come from the prototype (block capacity 2000 and x1.5,
    the player's reward 2000 and x1.3, the machines' reward 3000 and x1.6): the player's own
    reward is the cheap one, worth buying while score blocks are made by hand; once machines
    make them, theirs takes over. The prototype's fourth upgrade, the world's size, has no
    place here: a world's size never changes.

    The budget is set before the tick (the automata decides the spawns inside it), so a tick's
    own score pays for the next tick's matter, and the cost is counted from the blocks before
    the tick.
*/

/// the score of a new game with an economy
constexpr uint64_t ECONOMY_START_SCORE = 1000;

/// the score that reaches the goal
constexpr uint64_t ECONOMY_GOAL = 1000000;

/// the reward of a score block grows by this per level of its upgrade
constexpr uint64_t ECONOMY_REWARD_STEP = 100;

/// the blocks a world may hold before matter costs 2, and how many more per capacity level
constexpr uint64_t ECONOMY_CAPACITY = 50;
constexpr uint64_t ECONOMY_CAPACITY_STEP = 20;

/// the highest level of an upgrade
constexpr uint32_t UPGRADE_MAX_LEVEL = 100000;


/**
 * Whether a mode keeps a score (and so has an economy: prices, upgrades).
 *
 * @param mode the mode
 * @return true for freeplay and survival
 */
bool economy_on(game_mode_t mode);


/**
 * The state of play a game starts with.
 *
 * @param mode the mode
 * @return ECONOMY_START_SCORE with an economy, otherwise nothing
 */
play_state_t economy_start(game_mode_t mode);


/**
 * The reward of a score block (the upgrades counted whatever the mode, so creative, which
 * buys none, gets the base: the statistics measure with it).
 *
 * @param state the state of play
 * @param player destroyed by the player's own action (otherwise by a tick)
 * @return the score it gives
 */
uint64_t economy_reward(const play_state_t *state, bool player);


/**
 * The blocks the world may hold before matter gets dearer by one.
 *
 * @param state the state of play
 * @return the capacity
 */
uint64_t economy_capacity(const play_state_t *state);


/**
 * The blocks in a world: every cell but the empty ones, the player and the border.
 *
 * @param a the world
 * @return their number
 */
uint64_t economy_blocks(const automata_t *a);


/**
 * What one matter costs.
 *
 * @param state the state of play
 * @param blocks the blocks in the world
 * @return its cost, 1 at least
 */
uint64_t economy_matter_cost(const play_state_t *state, uint64_t blocks);


/**
 * How many more blocks the world can gain before matter costs one more: always small (at
 * most the capacity, one more for an empty world), however many blocks the world holds.
 *
 * @param state the state of play
 * @param blocks the blocks in the world
 * @return the blocks to gain until the cost rises by one
 */
uint64_t economy_blocks_to_dearer(const play_state_t *state, uint64_t blocks);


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
