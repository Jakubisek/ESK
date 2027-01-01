#include "engines/common/economy.h"

static const char *const UPGRADE_NAMES[UPGRADE_COUNT] = {
    [UPGRADE_CAPACITY] = "block capacity",
    [UPGRADE_REWARD_PLAYER] = "score block reward (you)",
    [UPGRADE_REWARD_MACHINES] = "score block reward (machines)",
};

// the first level's price, and each next level's growth in tenths
static const uint64_t UPGRADE_PRICE[UPGRADE_COUNT] = {
    [UPGRADE_CAPACITY] = 2000,
    [UPGRADE_REWARD_PLAYER] = 2000,
    [UPGRADE_REWARD_MACHINES] = 3000 
};
static const uint64_t UPGRADE_GROWTH[UPGRADE_COUNT] = { 
    [UPGRADE_CAPACITY] = 15,
    [UPGRADE_REWARD_PLAYER] = 13,
    [UPGRADE_REWARD_MACHINES] = 16
};


bool economy_on(game_mode_t mode)
{
    return mode == MODE_FREEPLAY || mode == MODE_SURVIVAL;
}


play_state_t economy_start(game_mode_t mode)
{
    return (play_state_t){ .score = economy_on(mode) ? ECONOMY_START_SCORE : 0 };
}


uint64_t economy_reward(const play_state_t *state, bool player)
{
    uint32_t level = state->levels[player ? UPGRADE_REWARD_PLAYER : UPGRADE_REWARD_MACHINES];
    return SCORE_PER_BLOCK + ECONOMY_REWARD_STEP * level;
}


uint64_t economy_capacity(const play_state_t *state)
{
    return ECONOMY_CAPACITY + ECONOMY_CAPACITY_STEP * state->levels[UPGRADE_CAPACITY];
}


uint64_t economy_blocks(const automata_t *a)
{
    uint64_t blocks = 0;
    for (tile_t t = T_EMPTY + 1; t < T_COUNT; t++) {
        if (t != T_PLAYER && t != T_BORDER) blocks += automata_count(a, t);
    }
    return blocks;
}


uint64_t economy_matter_cost(const play_state_t *state, uint64_t blocks)
{
    return 1 + (blocks > 0 ? blocks - 1 : 0) / economy_capacity(state);
}


/*
    The cost rises by one each time (blocks - 1) reaches a multiple of the capacity, so what is
    left is the capacity minus the remainder; an empty world rises at capacity + 1 blocks, like
    a world of one block at the capacity's end. Nothing here can overflow, however large the
    world.
*/
uint64_t economy_blocks_to_dearer(const play_state_t *state, uint64_t blocks)
{
    uint64_t capacity = economy_capacity(state);
    if (blocks == 0) return capacity + 1;
    return capacity - (blocks - 1) % capacity;
}


const char *economy_upgrade_name(upgrade_t upgrade)
{
    return upgrade < UPGRADE_COUNT ? UPGRADE_NAMES[upgrade] : "?";
}


// rounded down once per level, the prices stay the same integers
uint64_t economy_price(const play_state_t *state, upgrade_t upgrade)
{
    uint64_t price = UPGRADE_PRICE[upgrade];
    for (uint32_t i = 0; i < state->levels[upgrade]; i++) {
        if (price > UINT64_MAX / 16) return UINT64_MAX;
        price = price * UPGRADE_GROWTH[upgrade] / 10;
    }
    return price;
}


bool economy_buy(play_state_t *state, game_mode_t mode, uint8_t upgrade)
{
    if (!economy_on(mode) || upgrade >= UPGRADE_COUNT || state->levels[upgrade] >= UPGRADE_MAX_LEVEL) return false;
    uint64_t price = economy_price(state, (upgrade_t)upgrade);
    if (state->score < price) return false;
    state->score -= price;
    state->levels[upgrade]++;
    return true;
}
