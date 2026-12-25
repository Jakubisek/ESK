#include "engines/common/log.h"

#include <stdlib.h>
#include <string.h>

// makes room for one more token
static bool grow(step_log_t *log)
{
    if (log->count < log->cap) return true;
    size_t cap = log->cap ? 2 * log->cap : 64;
    uint64_t *tokens = realloc(log->tokens, cap * sizeof *tokens);
    if (tokens == nullptr) return false;
    log->tokens = tokens;
    log->cap = cap;
    return true;
}


bool log_reserve(step_log_t *log)
{
    return grow(log);
}


bool log_action(step_log_t *log, dir_t dir)
{
    if (!grow(log)) return false;
    log->tokens[log->count++] = (uint64_t)dir;
    log->actions++;
    return true;
}


bool log_purchase(step_log_t *log, uint8_t upgrade)
{
    if (!grow(log)) return false;
    log->tokens[log->count++] = LOG_PURCHASE + upgrade;
    log->purchases++;
    return true;
}


bool log_step(step_log_t *log, step_t step)
{
    switch (step.kind) {
        case KIND_ACTION: return log_action(log, step.dir);
        case KIND_TICK: return log_tick(log);
        case KIND_PURCHASE: return log_purchase(log, step.upgrade);
        default: return false;
    }
}


uint64_t log_steps(const step_log_t *log)
{
    return log->ticks + log->actions + log->purchases;
}


bool log_tick(step_log_t *log)
{
    if (log->count > 0 && log->tokens[log->count - 1] >= LOG_RUN) {
        log->tokens[log->count - 1]++;
    } else {
        if (!grow(log)) return false;
        log->tokens[log->count++] = LOG_RUN;
    }
    log->ticks++;
    return true;
}


/*
    An action or purchase token is one step; a run token is as many steps as it has ticks,
    handed out one by one (the cursor counts them in `into`).
*/
bool log_next(const step_log_t *log, log_cursor_t *cursor, step_t *step)
{
    if (cursor->token >= log->count) return false;
    uint64_t token = log->tokens[cursor->token];
    if (token < LOG_RUN) {
        if (token < LOG_PURCHASE) *step = (step_t){ .kind = KIND_ACTION, .dir = (dir_t)token };
        else *step = (step_t){ .kind = KIND_PURCHASE, .upgrade = (uint8_t)(token - LOG_PURCHASE) };
        cursor->token++;
        return true;
    }
    *step = (step_t){ .kind = KIND_TICK };
    if (++cursor->into == token - LOG_RUN + 1) {
        cursor->token++;
        cursor->into = 0;
    }
    return true;
}


// whole tokens are passed at once; a run is entered part of the way when the steps end in it
log_cursor_t log_seek(const step_log_t *log, uint64_t steps)
{
    log_cursor_t cursor = { 0 };
    while (steps > 0 && cursor.token < log->count) {
        uint64_t token = log->tokens[cursor.token];
        uint64_t length = token < LOG_RUN ? 1 : token - LOG_RUN + 1;
        if (steps < length) {
            cursor.into = steps;
            break;
        }
        steps -= length;
        cursor.token++;
    }
    return cursor;
}


/*
    Whole tokens are copied while the steps last; a run the steps end inside is cut to the
    ticks that fit. The copy is in the one form a log has, as the original is.
*/
bool log_copy(step_log_t *out, const step_log_t *log, uint64_t steps)
{
    *out = (step_log_t){ 0 };
    for (size_t i = 0; i < log->count && steps > 0; i++) {
        uint64_t token = log->tokens[i];
        uint64_t length = token < LOG_RUN ? 1 : token - LOG_RUN + 1;
        if (length > steps) {           // only a run is longer than one step
            token = LOG_RUN + steps - 1;
            length = steps;
        }
        if (!grow(out)) {
            log_free(out);
            return false;
        }
        out->tokens[out->count++] = token;
        if (token >= LOG_RUN) out->ticks += length;
        else if (token >= LOG_PURCHASE) out->purchases++;
        else out->actions++;
        steps -= length;
    }
    return true;
}


bool log_from_tokens(step_log_t *log, const uint64_t *tokens, size_t count)
{
    *log = (step_log_t){ 0 };
    for (size_t i = 0; i < count; i++) {
        uint64_t token = tokens[i];
        bool run = token >= LOG_RUN;
        bool after_run = i > 0 && tokens[i - 1] >= LOG_RUN;
        if ((run && after_run) || !grow(log)) {
            log_free(log);
            return false;
        }
        log->tokens[log->count++] = token;
        if (run) log->ticks += token - LOG_RUN + 1;
        else if (token >= LOG_PURCHASE) log->purchases++;
        else log->actions++;
    }
    return true;
}


void log_free(step_log_t *log)
{
    free(log->tokens);
    *log = (step_log_t){ 0 };
}
