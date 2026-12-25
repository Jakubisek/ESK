#include "automata/internal/contests.h"
#include "automata/internal/cost.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/util.h"
#include "automata/internal/wishes.h"

#include <stdint.h>
#include <stdlib.h>

// the step a wish would take
static const step_t *step_of_wish(const automata_t *a, size_t wish)
{
    return &a->steps.built.items[a->wishes.items[wish].step];
}


// orders carries by carrier, then by carried, for the binary search in carries()
static int compare_carries(const void *pa, const void *pb)
{
    const carry_t *a = pa, *b = pb;
    if (a->carrier != b->carrier) return a->carrier < b->carrier ? -1 : 1;
    if (a->carried != b->carried) return a->carried < b->carried ? -1 : 1;
    return 0;
}


// whether the wish `carrier` carries the mover of the wish `carried` (the carries are sorted)
static bool carries(const contests_t *c, size_t carrier, size_t carried)
{
    if (c->carries_count == 0) return false;   // the array may not even exist
    carry_t key = { carrier, carried };
    return bsearch(&key, c->carries, c->carries_count, sizeof key, compare_carries) != nullptr;
}


/*
    Two wishes are one motion, and never conflict, when they go the same way and one of them
    carries the other's mover. A carrier pushing a row moves everything ahead of it, so a mover
    further along the row is carried directly, not only through the movers between them.
*/
static bool one_motion(const automata_t *a, size_t w, size_t v)
{
    if (a->wishes.items[w].dir != a->wishes.items[v].dir) return false;
    return carries(&a->contests, w, v) || carries(&a->contests, v, w);
}


/*
    Pass 1, the rigid rows. The owner map knows, for every tile some wish's mover consists of,
    which wish that is. Then every tile a step carries (its moves after the own ones) is looked
    up: a carried tile owned by a wish in a different direction blocks the row, and one owned
    by a wish in the same direction makes the two one motion, which is noted as a carry.
*/
static bool find_rows(automata_t *a)
{
    contests_t *c = &a->contests;
    for (size_t w = 0; w < a->wishes.count; w++) {
        const step_t *s = step_of_wish(a, w);
        const move_t *moves = steps_moves(&a->steps.built, a->wishes.items[w].step);
        for (size_t m = 0; m < s->own; m++) {
            if (!hmap_put(&c->owner, pos_key(moves[m].from), w)) return false;
        }
    }

    for (size_t w = 0; w < a->wishes.count; w++) {
        const step_t *s = step_of_wish(a, w);
        const move_t *moves = steps_moves(&a->steps.built, a->wishes.items[w].step);
        for (size_t m = s->own; m < s->count; m++) {
            uint64_t owner;
            if (!hmap_get(&c->owner, pos_key(moves[m].from), &owner)) continue;
            if (a->wishes.items[owner].dir != a->wishes.items[w].dir) {
                c->outcomes[w] = OUTCOME_ROW_BLOCKED;
                break;
            }
            carry_t *grown = reserve(c->carries, &c->carries_cap, c->carries_count + 1, sizeof *grown);
            if (grown == nullptr) return false;
            c->carries = grown;
            c->carries[c->carries_count++] = (carry_t){ .carrier = w, .carried = (size_t)owner };
        }
    }
    if (c->carries_count > 0) qsort(c->carries, c->carries_count, sizeof *c->carries, compare_carries);
    return true;
}


// adds a claim of a wish on a cell to the front of that cell's list
static bool add_claim(contests_t *c, hmap_t *lists, pos_t cell, size_t wish)
{
    claim_t *grown = reserve(c->claims, &c->claims_cap, c->claims_count + 1, sizeof *grown);
    if (grown == nullptr) return false;
    c->claims = grown;

    uint64_t key = pos_key(cell), first;
    size_t next = hmap_get(lists, key, &first) ? (size_t)first : SIZE_MAX;
    if (!hmap_put(lists, key, c->claims_count)) return false;
    c->claims[c->claims_count++] = (claim_t){ .wish = wish, .next = next };
    return true;
}


/*
    Pass 2, the claims: every wish that is not row blocked claims each tile it moves and each
    cell they land on, in two separate maps, since a tile leaving a cell does not conflict with
    another tile landing there.
*/
static bool add_claims(automata_t *a)
{
    contests_t *c = &a->contests;
    for (size_t w = 0; w < a->wishes.count; w++) {
        if (c->outcomes[w] == OUTCOME_ROW_BLOCKED) continue;
        const step_t *s = step_of_wish(a, w);
        const move_t *moves = steps_moves(&a->steps.built, a->wishes.items[w].step);
        for (size_t m = 0; m < s->count; m++) {
            if (!add_claim(c, &c->tile_claims, moves[m].from, w)) return false;
            if (!add_claim(c, &c->landing_claims, moves[m].to, w)) return false;
        }
    }
    return true;
}


/*
    Whether some wish in a cell's list of claims beats the wish `w`: a rival that is not one
    motion with it and costs as much or more. Rivals are judged by their cost alone, whatever
    their own outcome, which keeps every decision on the same snapshot.
*/
static bool beaten_on(const automata_t *a, const hmap_t *lists, pos_t cell, size_t w)
{
    const contests_t *c = &a->contests;
    cost_t mine = step_of_wish(a, w)->cost;
    uint64_t first = SIZE_MAX;      // set below: the start only quiets the compiler, which cannot see that
    hmap_get(lists, pos_key(cell), &first);     // w claimed the cell itself, so the list exists
    for (size_t k = (size_t)first; k != SIZE_MAX; k = c->claims[k].next) {
        size_t v = c->claims[k].wish;
        if (v == w || one_motion(a, w, v)) continue;
        if (cost_compare(step_of_wish(a, v)->cost, mine) >= 0) return true;
    }
    return false;
}


/*
    The phase in three passes: the rigid rows, the claims, and then every wish that is not row
    blocked looks through the lists of all cells it claimed, and loses if any rival there
    beats it.
*/
bool hold_contests(automata_t *a)
{
    contests_t *c = &a->contests;
    hmap_clear(&c->owner);
    hmap_clear(&c->tile_claims);
    hmap_clear(&c->landing_claims);
    c->carries_count = 0;
    c->claims_count = 0;
    if (a->wishes.count == 0) return true;

    outcome_t *grown = reserve(c->outcomes, &c->outcomes_cap, a->wishes.count, sizeof *grown);
    if (grown == nullptr) return false;
    c->outcomes = grown;
    for (size_t w = 0; w < a->wishes.count; w++) c->outcomes[w] = OUTCOME_WON;

    if (!find_rows(a) || !add_claims(a)) return false;

    for (size_t w = 0; w < a->wishes.count; w++) {
        if (c->outcomes[w] == OUTCOME_ROW_BLOCKED) continue;
        const step_t *s = step_of_wish(a, w);
        const move_t *moves = steps_moves(&a->steps.built, a->wishes.items[w].step);
        for (size_t m = 0; m < s->count; m++) {
            if (beaten_on(a, &c->tile_claims, moves[m].from, w) || beaten_on(a, &c->landing_claims, moves[m].to, w)) {
                c->outcomes[w] = OUTCOME_LOST;
                break;
            }
        }
    }
    return true;
}


void contests_free(contests_t *contests)
{
    free(contests->outcomes);
    hmap_free(&contests->owner);
    free(contests->carries);
    hmap_free(&contests->tile_claims);
    hmap_free(&contests->landing_claims);
    free(contests->claims);
    *contests = (contests_t){ 0 };
}
