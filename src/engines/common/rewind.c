#include "engines/common/rewind.h"
#include "engines/common/clock.h"
#include "engines/common/economy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------
// the ladder

// a snapshot of a world, held once; nullptr if memory ran out
static rewind_bytes_t *snapshot_of(const automata_t *a)
{
    rewind_bytes_t *s = malloc(sizeof *s);
    if (s == nullptr) return nullptr;
    if (!automata_encode(a, &s->bytes, &s->len)) {
        free(s);
        return nullptr;
    }
    s->refs = 1;
    return s;
}


static void snapshot_drop(rewind_bytes_t *s)
{
    if (s == nullptr || --s->refs > 0) return;
    free(s->bytes);
    free(s);
}


/*
    Every other snapshot is dropped, the first (the start) and the last kept, and the spacing
    doubles, until the snapshots fit their budget again (or only those two are left).
*/
static void trim(rewind_t *r)
{
    while (r->bytes > r->max_bytes && r->count > 2) {
        size_t kept = 1;
        for (size_t i = 1; i < r->count; i++) {
            if (i % 2 == 0 || i == r->count - 1) {
                r->points[kept++] = r->points[i];
            } else {
                r->bytes -= r->points[i].snapshot->len;
                snapshot_drop(r->points[i].snapshot);
            }
        }
        r->count = kept;
        r->spacing_ns *= 2;
    }
}


/*
    Puts a snapshot of a world into the ladder, in the order of steps. Nothing is added where
    a snapshot of the same state is already, or if memory runs out (a missing snapshot only
    makes seeking slower).
*/
static void add_point(rewind_t *r, const automata_t *a, uint64_t steps, uint64_t ticks, const play_state_t *state)
{
    size_t at = r->count;
    while (at > 0 && r->points[at - 1].steps > steps) at--;
    if (at > 0 && r->points[at - 1].steps == steps) return;
    if (r->count == r->cap) {
        size_t cap = r->cap ? 2 * r->cap : 64;
        rewind_point_t *grown = realloc(r->points, cap * sizeof *grown);
        if (grown == nullptr) return;
        r->points = grown;
        r->cap = cap;
    }
    rewind_bytes_t *snapshot = snapshot_of(a);
    if (snapshot == nullptr) return;
    memmove(r->points + at + 1, r->points + at, (r->count - at) * sizeof *r->points);
    r->points[at] = (rewind_point_t){ .steps = steps, .ticks = ticks, .state = *state, .snapshot = snapshot };
    r->count++;
    r->bytes += snapshot->len;
    trim(r);
}


/*
    The start's snapshot is the game's own start, copied: its steps and ticks are 0, and its
    state of play is the start's.
*/
bool rewind_init(rewind_t *r, const game_t *game, size_t max_bytes)
{
    *r = (rewind_t){ .max_bytes = max_bytes, .spacing_ns = REWIND_SPACING_NS };
    rewind_bytes_t *start = malloc(sizeof *start);
    r->points = malloc(64 * sizeof *r->points);
    if (start == nullptr || r->points == nullptr || (start->bytes = malloc(game->start_len)) == nullptr) {
        free(start);
        rewind_free(r);
        return false;
    }
    memcpy(start->bytes, game->start, game->start_len);
    start->len = game->start_len;
    start->refs = 1;
    r->cap = 64;
    r->points[r->count++] = (rewind_point_t){ .state = economy_start(game->mode), .snapshot = start };
    r->bytes = start->len;
    return true;
}


void rewind_note(rewind_t *r, const game_t *game, uint64_t ns)
{
    r->since_ns += ns;
    if (r->since_ns < r->spacing_ns) return;
    r->since_ns = 0;
    add_point(r, game->automata, rewind_steps(game), game->log.ticks, &game->state);
}


bool rewind_branch(rewind_t *out, const rewind_t *r, uint64_t steps)
{
    *out = (rewind_t){ .max_bytes = r->max_bytes, .spacing_ns = r->spacing_ns, .cap = r->count };
    out->points = malloc(r->count * sizeof *out->points);
    if (out->points == nullptr) {
        *out = (rewind_t){ 0 };
        return false;
    }
    for (size_t i = 0; i < r->count && r->points[i].steps <= steps; i++) {
        out->points[out->count++] = r->points[i];
        r->points[i].snapshot->refs++;
        out->bytes += r->points[i].snapshot->len;
    }
    return true;
}


void rewind_free(rewind_t *r)
{
    for (size_t i = 0; i < r->count; i++) snapshot_drop(r->points[i].snapshot);
    free(r->points);
    *r = (rewind_t){ 0 };
}


uint64_t rewind_steps(const game_t *game)
{
    return log_steps(&game->log);
}


// ---------------------------------------------------------------------------------------------
// seeking

void seek_start(seek_t *s, const game_t *game)
{
    uint64_t end = rewind_steps(game);
    *s = (seek_t){ .target = end, .at = end, .at_ticks = game->log.ticks, .at_state = game->state };
}


void seek_move(seek_t *s, const game_t *game, int64_t by)
{
    uint64_t end = rewind_steps(game);
    if (by < 0) s->target = (uint64_t)-by >= s->target ? 0 : s->target - (uint64_t)-by;
    else s->target = (uint64_t)by >= end - s->target ? end : s->target + (uint64_t)by;
}


// the last snapshot at or before some steps (the start is always one)
static const rewind_point_t *point_before(const rewind_t *r, uint64_t steps)
{
    size_t i = r->count;
    while (i > 1 && r->points[i - 1].steps > steps) i--;
    return &r->points[i - 1];
}


/*
    The replay starts again from a snapshot when there is no replay yet, when the replay has
    passed the target (the target moved back), or when a snapshot lies between the replay and
    the target (decoding it is quicker than replaying up to it). The game's present needs no
    replay: its own world is shown.
*/
bool seek_run(seek_t *s, const game_t *game, rewind_t *r, uint64_t budget_ns)
{
    if (s->target == rewind_steps(game)) {
        automata_free(s->shown);
        automata_free(s->work);
        seek_start(s, game);
        return true;
    }
    if (s->work == nullptr && s->shown != nullptr && s->at == s->target) return true;

    const rewind_point_t *p = point_before(r, s->target > 0 ? s->target - 1 : 0);   // before: the last step is replayed
    if (s->work == nullptr || s->work_at > s->target || p->steps > s->work_at) {
        automata_free(s->work);
        s->work = automata_decode(p->snapshot->bytes, p->snapshot->len, GAME_CACHE);
        if (s->work == nullptr) return false;
        s->work_at = p->steps;
        s->work_ticks = p->ticks;
        s->work_state = p->state;
        s->cursor = log_seek(&game->log, p->steps);
        s->since_ns = 0;
        s->work_has_last = false;
    }

    int64_t start = clock_ns(), last = start;
    step_t step;
    events_t events;
    while (s->work_at < s->target && log_next(&game->log, &s->cursor, &step)) {
        pos_t held;
        bool final = s->work_at + 1 == s->target, grab_before = final && automata_grab(s->work, &held);
        if (game_apply(s->work, game->mode, step, &events, &s->work_state) != STEP_OK) {
            automata_free(s->work);     // an unusable world: replayed again from a snapshot next time
            s->work = nullptr;
            return false;
        }
        s->work_at++;
        s->work_ticks += step.kind == KIND_TICK;
        if (final) {
            s->work_has_last = true;
            s->work_last = step;
            s->work_moved = step.kind == KIND_ACTION && events.player_moved;
            s->work_grab_before = grab_before;
            s->work_grab_after = automata_grab(s->work, &held);
        }
        int64_t now = clock_ns();
        s->since_ns += (uint64_t)(now - last);
        last = now;
        if (s->since_ns >= r->spacing_ns) {
            s->since_ns = 0;
            add_point(r, s->work, s->work_at, s->work_ticks, &s->work_state);
        }
        if ((uint64_t)(now - start) >= budget_ns) break;
    }
    if (s->work_at < s->target) return false;

    automata_free(s->shown);
    s->shown = s->work;
    s->at = s->work_at;
    s->at_ticks = s->work_ticks;
    s->at_state = s->work_state;
    s->has_last = s->work_has_last;
    s->last = s->work_last;
    s->last_moved = s->work_moved;
    s->last_grab_before = s->work_grab_before;
    s->last_grab_after = s->work_grab_after;
    s->work = nullptr;
    return true;
}


/*
    An action is told apart by what the replay saw: a tile taken hold of (grab), the player
    moving away from a tile it held (pull), the player not moving at all (blocked).
*/
void rewind_describe(const seek_t *s, const game_t *game, char *out, size_t size)
{
    static const char *const DIRS[] = { [DIR_UP] = "up", [DIR_DOWN] = "down", [DIR_LEFT] = "left", [DIR_RIGHT] = "right" };
    if (s->at == 0) {
        snprintf(out, size, "the start");
        return;
    }
    step_t step = s->last;
    bool seen = s->has_last && s->shown != nullptr;
    if (!seen) {                // the present: its step from the log alone
        log_cursor_t cursor = log_seek(&game->log, s->at - 1);
        if (!log_next(&game->log, &cursor, &step)) {
            snprintf(out, size, "?");
            return;
        }
    }
    switch (step.kind) {
        case KIND_TICK: snprintf(out, size, "world update"); return;
        case KIND_PURCHASE: snprintf(out, size, "bought %s", economy_upgrade_name((upgrade_t)step.upgrade)); return;
        default: break;
    }
    const char *dir = DIRS[step.dir];
    if (!seen) snprintf(out, size, "move %s", dir);
    else if (s->last_moved && s->last_grab_before) snprintf(out, size, "pull %s", dir);
    else if (s->last_moved) snprintf(out, size, "move %s", dir);
    else if (s->last_grab_after && !s->last_grab_before) snprintf(out, size, "grab %s", dir);
    else snprintf(out, size, "move %s (blocked)", dir);
}


const automata_t *seek_world(const seek_t *s, const game_t *game)
{
    return s->shown != nullptr ? s->shown : game->automata;
}


/*
    The world shown goes to the new game (game_branch() takes it over, and frees it if memory
    runs out), so on failure the seek falls back to the game's present.
*/
bool seek_resume(seek_t *s, const game_t *game, const rewind_t *r, game_t *out, rewind_t *out_r)
{
    if (s->shown == nullptr) return false;
    if (!rewind_branch(out_r, r, s->at)) return false;
    automata_t *world = s->shown;
    s->shown = nullptr;
    bool ok = game_branch(out, game, s->at, world, &s->at_state);
    automata_free(s->work);
    if (!ok) {
        rewind_free(out_r);
        seek_start(s, game);
        return false;
    }
    seek_start(s, out);
    return true;
}


void seek_free(seek_t *s)
{
    automata_free(s->shown);
    automata_free(s->work);
    *s = (seek_t){ 0 };
}
