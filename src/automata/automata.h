#ifndef AUTOMATA_H
#define AUTOMATA_H

#include <stddef.h>
#include <stdint.h>

typedef struct automata automata_t;  ///< opaque

/// the version of the rules: goes up whenever the same steps could give a different world,
/// so a proof (an engine's log of steps) replays only under the version it was made with
constexpr uint32_t AUTOMATA_RULES = 4;     // 2: bonded tiles warp like loose ones; 3: generators see matter across warp space;
                                           // 4: the grab ends when the player is carried
/// the version of the snapshot format (FORMAT.md) automata_encode() writes, and the only one
/// automata_decode() reads; a snapshot's first byte is its version
constexpr uint8_t AUTOMATA_SNAPSHOT_VERSION = 2;
typedef uint32_t coord_t;

typedef struct { coord_t x, y; } pos_t;

/**
    The tiles, ordered by what they cost to make out of matter, the cheapest first; empty comes
    first and the player last, as in any automata of this project. Nothing may depend on these
    numbers outside a build: files keep tiles by their own fixed values (FORMAT.md).
*/
typedef enum tile : uint8_t {
    T_EMPTY,
    T_MATTER,   ///< M  matter
    T_NEG,      ///< N  negative force
    T_POS,      ///< P  positive force
    T_GEN,      ///< G  generator
    T_WARP,     ///< W  warp
    T_BOND,     ///< B  bonding
    T_FUSION,   ///< F  fusion
    T_SCORE,    ///< S  score
    T_CORR,     ///< C  corrosion
    T_BORDER,   ///< #  border
    T_PLAYER,   ///< @  player
    T_COUNT
} tile_t;

typedef enum { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT } dir_t;
typedef enum { RULES_NORMAL, RULES_CREATIVE } rules_t;

typedef struct {
    pos_t origin;        ///< the position in the world shown as 0,0
    coord_t border;      ///< width of the border from where coordinates overflow
    uint8_t side_bits;   ///< the torus is 2^side_bits on each side
    tile_t background;   ///< default value for tile initialization
} setup_t;

typedef struct {
    uint64_t created[T_COUNT];
    uint64_t destroyed[T_COUNT];
    uint64_t spawns;     ///< number of generator spawns
    bool player_moved;   ///< for step_action only
} events_t;

/**
 * Whether a step could be calculated, and if not, why. After any failure the automata is
 * unusable (it may hold a half calculated world): the only valid call is automata_free(), and
 * the engine rebuilds the world from its last snapshot and the actions since.
 */
typedef enum {
    STEP_OK,             ///< the step was calculated and its events are filled in
    STEP_OUT_OF_MEMORY,  ///< memory allocation failed
    STEP_INVALID_STATE,  ///< an earlier step failed, so this automata calculates nothing more
} step_status_t;

/**
 * How the automata may cache periodic regions of the world and replay them instead of
 * calculating them. These are the engine's settings for one run of the automata, not part of
 * the world: they are given when the automata is created or decoded, never change afterwards,
 * and are never saved in a snapshot. All zero (CACHE_OFF) turns caching off.
 */
typedef struct {
    uint32_t max_period;    ///< the longest period, in ticks, a region may have to be cached (at most 64 is used)
    size_t max_bytes;       ///< the most memory all cached regions may hold together
} cache_setup_t;

constexpr cache_setup_t CACHE_OFF = { 0 };

/**
 * Creates a world and places the start configuration so that the player is at setup origin.
 * A start without a player is placed with its top left corner at the origin, and the player
 * is put in the first cell past the border band (border, border), which is 0,0 of the world
 * itself when there is no border, usually far away from everything near the origin.
 * @param cache how periodic regions may be cached (see cache_setup_t), CACHE_OFF for none
 * @param start w*h tiles, row by row, tiles matching background make no change to the world
 * @return the world, or NULL if the start holds more than one player, or a start without one
 *         covers the cell the player would get, or a tile lies past the border, or the border
 *         is wider than half the world side
 */
automata_t *automata_create(setup_t setup, cache_setup_t cache, size_t w, size_t h, const tile_t *start);
void automata_free(automata_t *a);


/**
 * One action of the player.
 * @param events receives what happened, valid only when the result is STEP_OK
 * @return STEP_OK, or why the step could not be calculated (the automata is then unusable)
 */
step_status_t automata_step_action(automata_t *a, dir_t d, rules_t rules, uint64_t max_spawns, events_t *events);

/**
 * One tick of the world.
 * @param events receives what happened, valid only when the result is STEP_OK
 * @return STEP_OK, or why the step could not be calculated (the automata is then unusable)
 */
step_status_t automata_step_world(automata_t *a, uint64_t max_spawns, events_t *events);

tile_t automata_get(const automata_t *a, pos_t p);
void automata_read_rect(const automata_t *a, pos_t corner, size_t w, size_t h, tile_t *out);
pos_t automata_player(const automata_t *a);

/**
 * The smallest rectangle that holds every cell differing from the background (the player at
 * least), for writing the world out. It is measured around the player, as signed offsets
 * from it, so a world that wraps is not cut at its seam (as long as its tiles lie within half
 * the world's side of the player).
 *
 * @param a the automata
 * @param corner receives the rectangle's top left cell
 * @param w receives its width
 * @param h receives its height
 */
void automata_bounds(const automata_t *a, pos_t *corner, size_t *w, size_t *h);
bool automata_grab(const automata_t *a, pos_t *at);
uint64_t automata_count(const automata_t *a, tile_t t);
uint64_t automata_hash(const automata_t *a);

/**
 * How many bytes the automata holds allocated: the world and all its working memory, as
 * requested from malloc (the allocator's own overhead is not counted). Working memory is kept
 * from tick to tick, so after a busy tick this stays at its peak.
 */
size_t automata_memory(const automata_t *a);
setup_t automata_setup(const automata_t *a);

/**
 * The parts of a tick, as a phase hook is told about them (see automata_set_phase_hook()).
 */
typedef enum {
    PHASE_BODIES,           ///< the bodies (and hiding newly replayed regions)
    PHASE_INTERACTIONS,
    PHASE_WISHES,
    PHASE_CONTESTS,
    PHASE_SPAWNS,           ///< finding the spawn candidates (and checking the budget)
    PHASE_MOVING,
    PHASE_SPAWNING,
    PHASE_CORROSION,
    PHASE_REPLAY,           ///< replaying the cached regions
    PHASE_CACHE,            ///< observing the tick for the cache
    PHASE_COUNT
} phase_t;

/**
 * What an automata reports about itself, for the engines' statistics.
 */
typedef struct {
    size_t memory;                      ///< automata_memory()
    uint64_t tiles;                     ///< tiles in the world (the player and the border not counted)
    size_t replayed;                    ///< regions replayed instead of calculated
    size_t recording;                   ///< regions being recorded
    size_t entries;                     ///< cache entries (identical regions share one)
    uint64_t replayed_tiles;            ///< tiles in replayed regions
    uint64_t dropped;                   ///< cached regions dropped so far
    size_t cache_memory;                ///< what the cache holds, included in `memory`
} automata_stats_t;

/**
 * Fills in what an automata reports about itself.
 */
void automata_stats(const automata_t *a, automata_stats_t *stats);

/**
 * Told when each phase of a tick begins, and (with PHASE_COUNT) when the tick has ended, so
 * whoever keeps time can time the phases: a phase lasts from its call to the next one. A tick
 * that gives replayed regions back to the phases runs the phases from PHASE_BODIES to
 * PHASE_SPAWNS twice. The automata itself keeps no time.
 */
typedef void (*phase_hook_t)(void *context, phase_t next);

/**
 * Sets (or with nullptr, removes) the phase hook of an automata. It is not part of the world:
 * an automata decoded from a snapshot has none.
 */
void automata_set_phase_hook(automata_t *a, phase_hook_t hook, void *context);

/**
 * A phase's name, for showing it ("bodies", "moving", ...).
 */
const char *automata_phase_name(phase_t phase);

/**
 * Encodes the world as a snapshot, in the format described in src/automata/FORMAT.md.
 * @param out receives the snapshot, allocated here; the caller frees it with free()
 * @param len receives its length in bytes
 * @return false after a failed step, or if memory ran out (nothing is then allocated)
 */
bool automata_encode(const automata_t *a, uint8_t **out, size_t *len);
/**
 * Creates a world from a snapshot of any format version described in src/automata/FORMAT.md.
 * @param cache how periodic regions may be cached (see cache_setup_t), CACHE_OFF for none
 * @return the world, or NULL if the snapshot is invalid (it is never trusted) or memory ran out
 */
automata_t *automata_decode(const uint8_t *in, size_t len, cache_setup_t cache);

#endif // AUTOMATA_H