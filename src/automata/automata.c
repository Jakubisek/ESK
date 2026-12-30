#include "automata/automata.h"
#include "automata/internal/actions.h"
#include "automata/internal/bodies.h"
#include "automata/internal/cache/cache.h"
#include "automata/internal/contests.h"
#include "automata/internal/corrosion.h"
#include "automata/internal/interact.h"
#include "automata/internal/mix.h"
#include "automata/internal/moving.h"
#include "automata/internal/snapshot.h"
#include "automata/internal/spawning.h"
#include "automata/internal/state.h"
#include "automata/internal/steps.h"
#include "automata/internal/util.h"
#include "automata/internal/wishes.h"
#include "automata/internal/world.h"

#include <assert.h>
#include <stdlib.h>


static bool check_start(const world_t *world, size_t w, size_t h, const tile_t *start, size_t *player)
{
    uint64_t side = (uint64_t)world->mask + 1; // 2^32 does not fit a 32-bit size_t
    if (w == 0 || h == 0 || (uint64_t)w > side || (uint64_t)h > side) return false;
    if (w > SIZE_MAX / h) return false;

    // overwriting the world border is considered valid

    size_t players = 0;
    for (size_t i = 0; i < w * h; i++) {
        // reject invalid tile or duplicate player tile
        if (start[i] >= T_COUNT || players > 1) return false;
        if (start[i] == T_PLAYER) {
            players++;
            *player = i;
        }
    }
    // at most one player, and *player is left untouched if there is none
    return players <= 1;
}


/*
    The start configuration is placed so that its player lands on the origin: the corner of
    the start is the origin minus the player's place within the start (unsigned arithmetic
    wraps around, so a corner "before" 0 is simply near the far edge).

    A start without a player has its corner at the origin, and the player is added after the
    start is placed, at (border, border): the first cell outside the band, as far from the
    origin as the setup allows when the origin is the usual middle of the world. If the start
    has already put a tile there, the player has no place and the world is refused, so a
    created world always holds exactly one player.
*/
automata_t *automata_create(setup_t setup, cache_setup_t cache, size_t w, size_t h, const tile_t *start)
{
    automata_t *a = malloc(sizeof *a);
    if (a == nullptr) return nullptr;
    *a = (automata_t){ .cache_setup = cache };

    size_t player = SIZE_MAX;
    if (!world_init(&a->world, setup) || !check_start(&a->world, w, h, start, &player)) {
        automata_free(a);
        return nullptr;
    }

    bool has_player = player != SIZE_MAX;
    pos_t corner = setup.origin;
    if (has_player) corner = (pos_t){ corner.x - (coord_t)(player % w), corner.y - (coord_t)(player / w) };
    for (size_t y = 0; y < h; y++) {
        for (size_t x = 0; x < w; x++) {
            tile_t tile = start[y * w + x];
            if (tile == setup.background) continue;
            pos_t pos = { corner.x + (coord_t)x, corner.y + (coord_t)y };
            if (!world_set(&a->world, pos, tile)) {   // in the band, or out of memory
                automata_free(a);
                return nullptr;
            }
        }
    }

    if (!has_player) {
        pos_t pos = { setup.border, setup.border };
        if (world_get(&a->world, pos) != setup.background || !world_set(&a->world, pos, T_PLAYER)) {
            automata_free(a);
            return nullptr;
        }
    }
    return a;
}


void automata_free(automata_t *a)
{
    if (a == nullptr) return;
    world_free(&a->world);
    bodies_free(&a->bodies);
    interactions_free(&a->interactions);
    step_cache_free(&a->steps);
    wishes_free(&a->wishes);
    contests_free(&a->contests);
    moving_free(&a->moving);
    spawning_free(&a->spawning);
    corrosion_free(&a->corrosion);
    event_log_free(&a->event_log);
    cache_free(&a->cache);
    free(a);
}


/*
    One tick, phase after phase. Every phase but the last three only reads the world and builds
    its working memory from the phases before it; moving, spawning and corrosion change the
    world. Spawning needs the world before moving, so its candidates are found first.

    The cache replays the periodic regions it confirmed: their tiles are hidden from the phases
    (cache_hide(), right after the bodies), and replayed after corrosion (cache_replay()). If
    the spawn budget might not hold both the replayed spawns and the phases' own, the replayed
    regions that spawn are given back to the phases, which then run again from the start (at
    most once: no replayed region spawns any more).

    The grab ends when its tile moved or changed during the tick, so a grabbed tile pushed away,
    fused or corroded is no longer held. It also ends when the player moved (was carried): the
    tile is then no longer next to the player, and a pull would move it from afar. The cache
    observes the finished tick, grab included.
*/
// tells the hook (if any) that a phase begins, or with PHASE_COUNT that the tick has ended
static void phase(const automata_t *a, phase_t next)
{
    if (a->phase_hook != nullptr) a->phase_hook(a->hook_context, next);
}


static bool tick(automata_t *a, uint64_t max_spawns, events_t *events)
{
    tile_t grabbed = a->grabbing ? world_get(&a->world, a->grab) : T_EMPTY;
    pos_t player = a->world.player;

    bool again = true;
    while (again) {
        phase(a, PHASE_BODIES);
        if (!find_bodies(a) || !cache_hide(a)) return false;
        phase(a, PHASE_INTERACTIONS);
        if (!find_interactions(a)) return false;
        phase(a, PHASE_WISHES);
        step_cache_reset(&a->steps);
        if (!decide_wishes(a)) return false;
        phase(a, PHASE_CONTESTS);
        if (!hold_contests(a)) return false;
        phase(a, PHASE_SPAWNS);
        if (!find_spawns(a) || !cache_budget(a, max_spawns, &again)) return false;
    }
    phase(a, PHASE_MOVING);
    if (!move_tiles(a, events)) return false;
    phase(a, PHASE_SPAWNING);
    if (!spawn(a, max_spawns, events)) return false;
    phase(a, PHASE_CORROSION);
    if (!corrode(a, events)) return false;
    phase(a, PHASE_REPLAY);
    if (!cache_replay(a, events)) return false;

    phase(a, PHASE_CACHE);
    if (a->grabbing && (hmap_get(&a->spawning.moved, pos_key(a->grab), nullptr)
                        || world_get(&a->world, a->grab) != grabbed
                        || !pos_equal(a->world.player, player))) a->grabbing = false;
    if (!cache_observe(a, true)) return false;
    phase(a, PHASE_COUNT);
    assert(world_total(&a->world, T_PLAYER) == 1);
    return true;
}


/*
    A failed tick may leave a half calculated world behind, so after one the automata refuses
    every further step: the engine rebuilds it from its last snapshot instead.
*/
step_status_t automata_step_world(automata_t *a, uint64_t max_spawns, events_t *events)
{
    *events = (events_t){ 0 };
    a->event_log.count = 0;
    if (a->failed) return STEP_INVALID_STATE;
    if (!tick(a, max_spawns, events)) {
        a->failed = true;
        return STEP_OUT_OF_MEMORY;
    }
    return STEP_OK;
}


/*
    Like a tick, a failed action may leave a half changed world behind, so the automata refuses
    every further step after one.
*/
step_status_t automata_step_action(automata_t *a, dir_t d, rules_t rules, uint64_t max_spawns, events_t *events)
{
    *events = (events_t){ 0 };
    a->event_log.count = 0;
    if (a->failed) return STEP_INVALID_STATE;
    if (!player_action(a, d, rules, max_spawns, events) || !cache_observe(a, false)) {
        a->failed = true;
        return STEP_OUT_OF_MEMORY;
    }
    assert(world_total(&a->world, T_PLAYER) == 1);
    return STEP_OK;
}


// a failed step may have left a half calculated world, which must never be saved
bool automata_encode(const automata_t *a, uint8_t **out, size_t *len)
{
    if (a->failed) return false;
    return snapshot_encode(a, out, len);
}


automata_t *automata_decode(const uint8_t *in, size_t len, cache_setup_t cache)
{
    automata_t *a = snapshot_decode(in, len);
    if (a != nullptr) a->cache_setup = cache;
    return a;
}


tile_t automata_get(const automata_t *a, pos_t p)
{
    return world_get(&a->world, p);
}


void automata_read_rect(const automata_t *a, pos_t corner, size_t w, size_t h, tile_t *out)
{
    for (size_t y = 0; y < h; y++) {
        for (size_t x = 0; x < w; x++) {
            pos_t pos = { corner.x + (coord_t)x, corner.y + (coord_t)y };
            out[y * w + x] = world_get(&a->world, pos);
        }
    }
}


pos_t automata_player(const automata_t *a)
{
    return a->world.player;
}


bool automata_grab(const automata_t *a, pos_t *at)
{
    if (a->grabbing && at != nullptr) *at = a->grab;
    return a->grabbing;
}


uint64_t automata_count(const automata_t *a, tile_t t)
{
    return world_total(&a->world, t);
}


/*
    The world's hash covers the cells; the grab is part of the state too (it decides what
    the player's next action does), so while the player grabs, a number for the grabbed
    position is mixed in as well. The constant keeps it unrelated to any cell's number.
*/
uint64_t automata_hash(const automata_t *a)
{
    uint64_t hash = a->world.hash;
    if (a->grabbing) {
        hash ^= mix(pos_key(a->grab) ^ 0x5eed0f6ab1234567);
    }
    return hash;
}


setup_t automata_setup(const automata_t *a)
{
    return a->world.setup;
}


// a wrapped difference as a signed number, in a world 2^side_bits wide
static int64_t signed_offset(coord_t from, coord_t to, uint8_t side_bits)
{
    uint64_t side = (uint64_t)1 << side_bits, d = ((uint64_t)to - from) & (side - 1);
    return d >= side / 2 ? (int64_t)d - (int64_t)side : (int64_t)d;
}


void automata_bounds(const automata_t *a, pos_t *corner, size_t *w, size_t *h)
{
    const world_t *world = &a->world;
    pos_t player = world->player;
    int64_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    world_cursor_t cursor = { 0 };
    pos_t pos;
    tile_t tile;
    while (world_next(world, &cursor, &pos, &tile)) {
        int64_t dx = signed_offset(player.x, pos.x, world->setup.side_bits);
        int64_t dy = signed_offset(player.y, pos.y, world->setup.side_bits);
        if (dx < x0) x0 = dx;
        if (dx > x1) x1 = dx;
        if (dy < y0) y0 = dy;
        if (dy > y1) y1 = dy;
    }
    *corner = world_wrap(world, (pos_t){ player.x + (coord_t)x0, player.y + (coord_t)y0 });
    *w = (size_t)(x1 - x0 + 1);
    *h = (size_t)(y1 - y0 + 1);
}


void automata_stats(const automata_t *a, automata_stats_t *stats)
{
    *stats = (automata_stats_t){ .memory = automata_memory(a) };
    for (tile_t t = T_EMPTY + 1; t < T_COUNT; t++) {
        if (t != T_BORDER && t != T_PLAYER) stats->tiles += world_total(&a->world, t);
    }
    cache_stats(&a->cache, stats);
}


void automata_set_phase_hook(automata_t *a, phase_hook_t hook, void *context)
{
    a->phase_hook = hook;
    a->hook_context = context;
}


const char *automata_phase_name(phase_t phase)
{
    static const char *const NAMES[PHASE_COUNT] = {
        [PHASE_BODIES] = "bodies", [PHASE_INTERACTIONS] = "interactions", [PHASE_WISHES] = "wishes",
        [PHASE_CONTESTS] = "contests", [PHASE_SPAWNS] = "spawns", [PHASE_MOVING] = "moving",
        [PHASE_SPAWNING] = "spawning", [PHASE_CORROSION] = "corrosion", [PHASE_REPLAY] = "replay",
        [PHASE_CACHE] = "cache",
    };
    return phase < PHASE_COUNT ? NAMES[phase] : "?";
}
