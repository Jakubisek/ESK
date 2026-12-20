#ifndef STATE_H
#define STATE_H

#include "automata/automata.h"
#include "automata/internal/world.h"

/*
    Everything an automata holds between two calls, shared by every file of the automata.
    The phases of a tick are separate functions in separate files, and each reads what the
    phases before it left here, so the struct is visible to all of them (but still private
    to the automata: automata.h only declares it).
    
    It has two kinds of fields, those which are save (state) and those which are computed
    from the state on every load and never saved. The automata must always be able to rebuild
    its working memory from a finalized state. Because of this, working memory should not be
    saved, since it only adds redundant information (first tick after a load will be slower).
*/
struct automata {
    // ---- the state ----
    world_t world;
    bool grabbing;      // the player holds a tile
    pos_t grab;         // where that tile is

    // ---- working memory ----
    // TODO
};

#endif // STATE_H
