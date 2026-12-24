#ifndef STATE_H
#define STATE_H

#include "automata/automata.h"
#include "automata/internal/bodies.h"
#include "automata/internal/cache/cache.h"
#include "automata/internal/contests.h"
#include "automata/internal/corrosion.h"
#include "automata/internal/events.h"
#include "automata/internal/interact.h"
#include "automata/internal/moving.h"
#include "automata/internal/spawning.h"
#include "automata/internal/steps.h"
#include "automata/internal/wishes.h"
#include "automata/internal/world.h"

/**
    Everything an automata holds between two calls, shared by every file of the automata.
    The phases of a tick are separate functions in separate files, and each reads what the
    phases before it left here, so the struct is visible to all of them (but still private
    to the automata: automata.h only declares it).
    
    It has two kinds of fields, those which are saved (state) and those which are computed
    from the state (working memory) and never saved. Some working memory is rebuilt on every
    tick (the interactions of the tick, for example), some is carried from one tick to the
    next and kept up to date (the dirty set, later). The automata must always be able to
    rebuild all of it from a finalized state. Because of this, working memory should not be
    saved, since it only adds redundant information (first tick after a load will be slower).
*/
struct automata {
    // ---- the state ----
    world_t world;
    bool grabbing;      ///< the player holds a tile
    pos_t grab;         ///< where that tile is, undefined if grabbing is false
    dir_t grab_dir;     ///< the direction of the push that failed and grabbed it (a pull is any other)
    bool failed;        ///< a step failed, so the world may be half calculated (see step_status_t)
    cache_setup_t cache_setup;  ///< the engine's settings for caching periodic regions (fixed)

    // ---- working memory ----
    bodies_t bodies;                ///< find_bodies(): the bonded structures of this tick
    interactions_t interactions;    ///< find_interactions(): the force pairs of this tick
    step_cache_t steps;             ///< step_of(): the steps of this tick, by mover and direction
    wishes_t wishes;                ///< decide_wishes(): the wishes of this tick
    contests_t contests;            ///< hold_contests(): the outcome of every wish of this tick
    moving_t moving;                ///< move_tiles(): the stages and the lifted tiles
    spawning_t spawning;            ///< find_spawns(), spawn(): the generators of this tick
    corrosion_t corrosion;          ///< corrode(): the cells corrosion spreads into this tick
    event_log_t event_log;          ///< the events of the current step, with their places
    cache_t cache;                  ///< cache_observe(): the periodic regions, and the regions observed for them
    phase_hook_t phase_hook;        ///< told when each phase of a tick begins (see automata_set_phase_hook())
    void *hook_context;             ///< passed to the hook
};

#endif // STATE_H
