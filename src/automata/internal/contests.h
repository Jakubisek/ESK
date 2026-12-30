#ifndef CONTESTS_H
#define CONTESTS_H

#include "automata/automata.h"
#include "automata/internal/hmap.h"

/**
    @file
    The fifth phase of a tick: deciding which wishes come true (see "Claims", "Rigid rows",
    "One motion" and "Contests" in docs/rules.md). The claims on a tile and on a landing cell
    are kept apart: one wish leaving a cell that another one lands on is no contest.

    TODO: optimize situations where every pair of wishes claiming one cell is compared,
    which is O(n^3) on a long row such as `SP.PPP...PPP.PS`
    (n wishes, each moving about n tiles, each claimed by about n wishes)
*/

/**
    What became of one wish.
*/
typedef enum {
    OUTCOME_WON,            ///< it comes true
    OUTCOME_ROW_BLOCKED,    ///< it would carry a mover that wishes a different direction
    OUTCOME_LOST,           ///< a conflicting wish costs as much or more
} outcome_t;

/**
    One claim of a wish on a cell, in that cell's list of claims.
*/
typedef struct {
    size_t wish;    ///< the claiming wish's number
    size_t next;    ///< the next claim on the same cell, or SIZE_MAX at the end of the list
} claim_t;

/**
    One wish carrying another wish's mover in the same direction (they are one motion).
*/
typedef struct {
    size_t carrier;     ///< the carrying wish's number
    size_t carried;     ///< the carried wish's number
} carry_t;

/**
    The contests of one tick: the outcome of every wish, and the working memory they were
    decided with. Everything is emptied, not freed, at the start of every tick.
*/
typedef struct {
    outcome_t *outcomes;    ///< one per wish, in the order of the wishes
    size_t outcomes_cap;
    hmap_t owner;           ///< scratch: a wish's own tile -> the wish's number
    carry_t *carries;       ///< scratch: every carry, sorted once collected
    size_t carries_count;
    size_t carries_cap;
    hmap_t tile_claims;     ///< scratch: a moving tile -> its first claim
    hmap_t landing_claims;  ///< scratch: a landing cell -> its first claim
    claim_t *claims;        ///< scratch: every claim, linked into lists per cell
    size_t claims_count;
    size_t claims_cap;
} contests_t;

/**
 * Holds the contests of this tick: decides the outcome of every wish.
 *
 * @param a the automata, with this tick's wishes decided (decide_wishes())
 * @return true on success, false if memory ran out (the outcomes are then incomplete)
 */
bool hold_contests(automata_t *a);


/**
 * Releases the memory of the contests, which are left empty.
 *
 * @param contests the contests
 */
void contests_free(contests_t *contests);

#endif // CONTESTS_H
