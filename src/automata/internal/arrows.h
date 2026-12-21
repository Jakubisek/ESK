#ifndef ARROWS_H
#define ARROWS_H

#include "automata/automata.h"
#include "automata/internal/cost.h"

/**
    @file
    Arrows: how strongly the interactions of one tick pull a mover (a body, or a loose tile) in
    each direction, and the one direction they add up to, its wish.

    Every interaction that a mover keeps (see gating in wishes) gives it an arrow: a direction,
    and a weight equal to the cost of the partner's step, or immovable when the partner cannot
    step at all. A mover only needs the sum of the weights in each direction, so the arrows
    themselves are never stored, only four totals.

    To find the wish, each axis nets its two directions: the heavier side is left with the
    difference. An immovable weight absorbs any finite weight in its direction, and immovable
    weights on both sides of an axis cancel. The axis with the larger net wins; when both nets
    are equal (including both zero) there is no wish. Like costs, weights and nets compare
    heavy tiles first: a net of one heavy tile minus a thousand light ones still points to the
    side with the heavy tile.

    The totals are 128-bit numbers, so a sum is always exact: a weight is below 2^64 in each
    field, and a mover gets fewer than 2^61 arrows (each comes from an interaction record of
    more than 8 bytes, and there are fewer than 2^64 bytes of memory), so every total and every
    difference of two totals stays below 2^125.
*/

/// an exact sum of weights, for one field (heavy or light) of one direction
typedef unsigned _BitInt(128) arrow_sum_t;

/**
    The weight of one arrow: the cost of the partner's step, or immovable when the partner's
    step is impossible.
*/
typedef struct {
    bool immovable;     ///< the partner cannot step; cost is then not used
    cost_t cost;        ///< the cost of the partner's step
} arrow_weight_t;

/**
    The sum of all arrows in one direction.
*/
typedef struct {
    bool immovable;     ///< at least one immovable arrow; heavy and light are then not used
    arrow_sum_t heavy;  ///< heavy tiles, summed over all finite arrows
    arrow_sum_t light;  ///< light tiles, summed over all finite arrows
} arrow_total_t;

/**
    The arrows of one mover, summed per direction. All zero means no arrows.
*/
typedef struct {
    arrow_total_t total[4];     ///< indexed by dir_t
} arrows_t;


/**
 * Adds one arrow to a mover's totals.
 *
 * @param arrows the mover's totals
 * @param dir the direction of the arrow
 * @param weight its weight
 */
void arrows_add(arrows_t *arrows, dir_t dir, arrow_weight_t weight);


/**
 * Finds the direction a mover's arrows add up to.
 *
 * @param arrows the mover's totals
 * @param[out] wish the direction, written only if there is one
 * @return false if there is no direction: no arrows, arrows that cancel, or two axes that
 *         pull exactly equally
 */
bool arrows_resolve(const arrows_t *arrows, dir_t *wish);

#endif // ARROWS_H
