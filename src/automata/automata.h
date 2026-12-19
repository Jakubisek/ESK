#ifndef AUTOMATA_H
#define AUTOMATA_H

#include <stddef.h>
#include <stdint.h>

typedef struct automata automata_t;  // opaque
typedef uint32_t coord_t;

typedef struct { coord_t x, y; } pos_t;

typedef enum tile : uint8_t {
    T_EMPTY,
    T_POS,      // P  positive force
    T_NEG,      // N  negative force
    T_MATTER,   // M  matter        
    T_FUSION,   // F  fusion        
    T_WARP,     // W  warp          
    T_BOND,     // B  bonding       
    T_GEN,      // G  generator     
    T_SCORE,    // S  score         
    T_CORR,     // C  corrosion     
    T_BORDER,   // #  border        
    T_PLAYER,   // @  player        
    T_COUNT
} tile_t;

typedef enum { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT } dir_t;
typedef enum { RULES_NORMAL, RULES_CREATIVE } rules_t;

typedef struct {
    pos_t origin;        // the position in the world shown as 0,0
    coord_t border;      // 0: none; otherwise max(|x|,|y|) >= border is border
    uint8_t side_bits;   // 3..32: the torus is 2^side_bits on each side
    tile_t background;   // what an untouched cell holds

} setup_t;

typedef struct {
    uint64_t created[T_COUNT];
    uint64_t destroyed[T_COUNT];
    bool player_moved;   // step_action only
} events_t;

/**
 * Asked once per step that wants generator spawns: all of them happen, or none.
 * @param ctx the engine's own pointer, passed through unchanged
 * @param spawns how many blocks the step would spawn
 * @return true if they may happen
 */
typedef bool (*afford_t)(void *ctx, uint64_t spawns);

/**
 * Creates a world and places the start configuration with its corner at setup origin.
 * @param start w*h tiles, row by row; T_EMPTY is written too (it carves a matter world)
 * @return the world, or NULL if the result doesn't hold exactly one player
 *         or a tile lies past the border
 */
automata_t *automata_create(setup_t setup, size_t w, size_t h, const tile_t *start);
void automata_free(automata_t *a);


events_t automata_step_action(automata_t *a, dir_t d, rules_t rules, afford_t afford, void *ctx);
events_t automata_step_world(automata_t *a, afford_t afford, void *ctx);

tile_t automata_get(const automata_t *a, pos_t p);
void automata_read_rect(const automata_t *a, pos_t origin, size_t w, size_t h, tile_t *out);
pos_t automata_player(const automata_t *a);
bool automata_grab(const automata_t *a, pos_t *at);
uint64_t automata_count(const automata_t *a, tile_t t);
uint64_t automata_hash(const automata_t *a);

bool automata_encode(const automata_t *a, uint8_t **out, size_t *len);
automata_t *automata_decode(const uint8_t *in, size_t len);   // NULL if invalid

#endif // AUTOMATA_H