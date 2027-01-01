#include "engines/esk_base/stats.h"
#include "engines/common/clock.h"
#include "engines/common/economy.h"
#include "engines/common/numbers.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

void stats_phase(void *context, phase_t next)
{
    stats_t *stats = context;
    int64_t now = clock_ns();
    if (!stats->in_tick) {
        for (phase_t p = 0; p < PHASE_COUNT; p++) stats->current[p] = 0;
        stats->in_tick = true;
    }
    else stats->current[stats->running] += (uint64_t)(now - stats->since);
    stats->running = next;
    stats->since = now;
    if (next == PHASE_COUNT) stats->in_tick = false;
}


/*
    The score is counted as the game would count it in a mode that keeps a score, even in
    creative, which keeps none: the statistics measure what is made, whatever the mode does
    with it. The rewards are the upgraded ones (see economy_reward()); what matter costs is
    not taken off.
*/
void stats_move(stats_t *stats, const events_t *events, uint64_t reward)
{
    stats->moves_gained += events->destroyed[T_SCORE] * reward;
}


void stats_tick(stats_t *stats, uint64_t ns, const automata_stats_t *report, const events_t *events, uint64_t reward)
{
    stats->tick_ns[stats->next] = ns;
    for (phase_t p = 0; p < PHASE_COUNT; p++) stats->phase_ns[stats->next][p] = stats->current[p];
    stats->made[stats->next] = events->destroyed[T_SCORE] * reward;
    stats->gained[stats->next] = stats->made[stats->next] + stats->moves_gained;
    stats->moves_gained = 0;
    stats->next = (stats->next + 1) % STATS_WINDOW;
    if (stats->count < STATS_WINDOW) stats->count++;
    stats->last = *report;
    if (report->memory > stats->peak_memory) stats->peak_memory = report->memory;
}


static int compare_u64(const void *pa, const void *pb)
{
    uint64_t a = *(const uint64_t *)pa, b = *(const uint64_t *)pb;
    return (a > b) - (a < b);
}


static style_t score_style(uint64_t score)
{
    if (score > SCORE_PER_BLOCK) return STYLE_BOLD;
    if (score * 2 >= SCORE_PER_BLOCK) return STYLE_GOOD;
    if (score * 5 >= SCORE_PER_BLOCK) return STYLE_WARNING;
    return STYLE_DANGER;
}


// a number of the game line: short (see numbers.h), or in full where there is room for it
static void number(uint64_t v, bool exact, char *out, size_t size)
{
    if (exact) snprintf(out, size, "%llu", (unsigned long long)v);
    else number_short(v, out, size);
}


static const char *const MODE_NAMES[MODE_COUNT] = { [MODE_FREEPLAY] = "FREEPLAY", [MODE_CREATIVE] = "CREATIVE",
                                                    [MODE_SURVIVAL] = "SURVIVAL" };
static const char *const SPEED_NAMES[SPEED_COUNT] = { [SPEED_SLOW] = "slow", [SPEED_NORMAL] = "normal", [SPEED_FAST] = "fast" };


/*
    The game line: the mode, the score (none in creative), the score the machines make per
    tick (when they make any), the tiles (with an economy, what matter costs and the count it
    gets dearer at), the speed, the player's place. Its counts are short (numbers.h) on the
    game line alone, and in full with the statistics (`exact`); the place is always in full.
*/
static void game_line(const stats_t *stats, const game_t *game, bool exact, status_t *status)
{
    char a[32], b[32], c[32];
    status_line(status);
    status_add(status, STYLE_BOLD, "%s", MODE_NAMES[game->mode]);
    if (game->mode != MODE_CREATIVE) {
        number(game->state.score, exact, a, sizeof a);
        status_add(status, STYLE_TEXT, "    score ");
        status_add(status, score_style(game->state.score), "%s", a);
    }
    uint64_t made = 0;
    for (size_t i = 0; i < stats->count; i++) made += stats->made[i];
    if (made > 0) {
        double per_tick = (double)made / (double)stats->count;
        number((uint64_t)per_tick, exact, a, sizeof a);
        if (exact || per_tick < 10000) status_add(status, STYLE_TEXT, "    +%.1f per tick", per_tick);
        else status_add(status, STYLE_TEXT, "    +%s per tick", a);
    }
    uint64_t tiles = 0;
    for (tile_t t = T_EMPTY + 1; t < T_COUNT; t++) tiles += t == T_BORDER || t == T_PLAYER ? 0 : automata_count(game->automata, t);
    number(tiles, exact, a, sizeof a);
    status_add(status, STYLE_TEXT, "    blocks %s", a);
    if (economy_on(game->mode)) {
        uint64_t cost = economy_matter_cost(&game->state, tiles);
        number(cost, exact, a, sizeof a);
        number(cost + 1, exact, b, sizeof b);
        number(economy_next_cost_at(&game->state, tiles), exact, c, sizeof c);
        status_add(status, STYLE_TEXT, "    matter %s", a);
        status_add(status, STYLE_DIM, " (%s from %s)", b, c);
    }
    status_add(status, STYLE_TEXT, "    %s", SPEED_NAMES[game->speed]);

    // the player's place, from the middle of the world (where a new world puts it)
    int64_t side = (int64_t)1 << automata_setup(game->automata).side_bits;
    pos_t p = automata_player(game->automata);
    status_add(status, STYLE_TEXT, "    X %lld Y %lld", (long long)((int64_t)p.x - side / 2), (long long)((int64_t)p.y - side / 2));
}


/*
    The statistics, three lines:
    - the ticks: mean, median, slowest and last time (each tick's whole slot, as measured),
      the ticks and moves so far, the time played, the score gained per tick (the moves'
      score included);
    - the split of the automata's time by phase, over the same ticks;
    - the cache (regions replayed, their entries, the share of the tiles they hold, regions
      being recorded, regions dropped so far) and the memory (now, the cache's part, the most).
*/
static void details(const stats_t *stats, const game_t *game, status_t *status)
{
    status_line(status);
    if (stats->count == 0) {
        status_add(status, STYLE_DIM, "statistics are only available after the first tick");
        return;
    }
    uint64_t sorted[STATS_WINDOW], total = 0, gained = 0, phases[PHASE_COUNT] = { 0 }, all_phases = 0;
    for (size_t i = 0; i < stats->count; i++) {
        sorted[i] = stats->tick_ns[i];
        total += stats->tick_ns[i];
        gained += stats->gained[i];
        for (phase_t p = 0; p < PHASE_COUNT; p++) {
            phases[p] += stats->phase_ns[i][p];
            all_phases += stats->phase_ns[i][p];
        }
    }
    qsort(sorted, stats->count, sizeof *sorted, compare_u64);
    uint64_t last = stats->tick_ns[(stats->next + STATS_WINDOW - 1) % STATS_WINDOW];
    status_add(status, STYLE_TEXT, "tick: mean %.3f ms, median %.3f, slowest %.3f, last %.3f",
               (double)total / (double)stats->count / 1e6, (double)sorted[(size_t)(stats->count / 2)] / 1e6,
               (double)sorted[stats->count - 1] / 1e6, (double)last / 1e6);
    status_add(status, STYLE_DIM, " (%zu ticks)", stats->count);
    status_add(status, STYLE_TEXT, "    ticks %llu, moves %llu", (unsigned long long)game->log.ticks,
               (unsigned long long)game->log.actions);
    uint64_t seconds = game->played_ms / 1000;
    status_add(status, STYLE_TEXT, "    time %llu:%02u:%02u", (unsigned long long)(seconds / 3600), (unsigned)(seconds / 60 % 60),
               (unsigned)(seconds % 60));
    status_add(status, STYLE_TEXT, "    score per tick %.1f", (double)gained / (double)stats->count);


    status_line(status);
    status_add(status, STYLE_TEXT, "split:");
    for (phase_t p = 0; p < PHASE_COUNT; p++) {
        double share = all_phases ? 100.0 * (double)phases[p] / (double)all_phases : 0.0;
        status_add(status, STYLE_TEXT, " %s %.0f%%%s", automata_phase_name(p), share, p + 1 < PHASE_COUNT ? "," : "");
    }

    const automata_stats_t *a = &stats->last;
    status_line(status);
    status_add(status, STYLE_TEXT, "cache: %zu regions replayed (%zu entries), %.0f%% of the blocks", a->replayed, a->entries,
               a->tiles ? 100.0 * (double)a->replayed_tiles / (double)(a->tiles + 1): 0.0);
    status_add(status, STYLE_DIM, ", %zu recording, %llu dropped", a->recording, (unsigned long long)a->dropped);
    status_add(status, STYLE_TEXT, "    memory %.2f MB (cache %.2f MB), at most %.2f MB", (double)a->memory / 1048576.0,
               (double)a->cache_memory / 1048576.0, (double)stats->peak_memory / 1048576.0);
}


void stats_status(const stats_t *stats, const game_t *game, view_t view, status_t *status)
{
    if (view == VIEW_NONE) return;
    game_line(stats, game, view == VIEW_DETAILS, status);
    if (view == VIEW_DETAILS) details(stats, game, status);
}
