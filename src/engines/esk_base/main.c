/*
    esk_base: the base game. One world file, played in the terminal.

        esk_base [WORLD]        WORLD defaults to world.esk; a missing file is a new world

    Keys: w a s d or the arrows move (step, push, pull), f fast-forward, 1 2 3 the speed (slow,
    normal, fast; also the mouse wheel), Tab cycles the status lines (the game line, the game
    line with statistics, none), L cycles the legend (recipes, blocks, both, none; PgUp and
    PgDn scroll it), i switches the label view (every tile's letter, the held tile marked),
    c centres the view, Esc pauses (and resumes), q while paused saves and quits, Ctrl+S saves,
    Ctrl+C quits without saving.

    The loop runs in slots of SLOT_MS (see game.h): it waits out each slot reading keys, then
    gives the game the slot's input and draws the frame. The time played counts the slots run,
    by the clock (so a paused game, or one that could not go on, does not count). At most one move waits for the next
    slot; keys beyond it are dropped, so holding a key never queues up moves. A slot that ends
    late (a slow tick, a slow terminal) is not made up for: the next one starts from now.

    TODO: a new world is the small borderless 128 x 128 test world, in freeplay; the game's
          default size and the choice of mode come with the menu
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "engines/common/clock.h"
#include "engines/common/game.h"
#include "engines/common/save.h"
#include "engines/esk_base/stats.h"
#include "render/legend.h"
#include "render/render.h"
#include "render/status.h"

/// a new world: the small borderless test world
static const new_world_t NEW_WORLD = { .mode = MODE_FREEPLAY, .side_bits = 7, .border = false, .background = T_EMPTY };

/// how long a note (saved, an error) stays on screen, in milliseconds
constexpr int64_t NOTE_MS = 3000;

/// how far PgUp and PgDn scroll the legend, in lines
constexpr int LEGEND_PAGE = 6;

/**
    Everything the loop keeps besides the game.
*/
typedef struct {
    game_t game;
    const char *path;       ///< the world file
    stats_t stats;
    view_t view;            ///< which status lines are shown
    legend_t legend;
    bool labels;            ///< the label view
    bool paused;
    bool broken;            ///< a step failed even after rebuilding the world: nothing more runs
    bool running;
    input_t pending;        ///< the input waiting for the next slot
    char note[160];         ///< a message for a while
    int64_t note_until;
} session_t;


static void note(session_t *s, const char *text)
{
    snprintf(s->note, sizeof s->note, "%s", text);
    s->note_until = clock_ms() + NOTE_MS;
}


// saves the world, with a note saying how it went
static bool save(session_t *s)
{
    if (s->broken) {
        note(s, "not saved: the world could not be calculated (quit, and load it again)");
        return false;
    }
    const char *error = game_save(&s->game, s->path);
    note(s, error ? error : "saved");
    return error == nullptr;
}


/*
    A key: moves and fast-forward wait for the next slot (one at most), everything else acts
    at once. While paused only resuming, quitting, saving and the status lines respond.
*/
static void key(session_t *s, int k)
{
    input_t input = INPUT_NONE;
    switch (k) {
        case RKEY_INTERRUPT: s->running = false; return;
        case RKEY_SAVE: (void)save(s); return;
        case RKEY_ESC: s->paused = !s->paused; return;
        case '\t': s->view = (s->view + 1) % VIEW_COUNT; return;
        case 'c': case 'C': render_recenter(); return;
        case 'l': case 'L': legend_cycle(&s->legend); return;
        case 'i': case 'I': s->labels = !s->labels; return;
        case RKEY_PAGE_UP: legend_scroll(&s->legend, -LEGEND_PAGE); return;
        case RKEY_PAGE_DOWN: legend_scroll(&s->legend, LEGEND_PAGE); return;
        case 'q': case 'Q':     // a world that cannot be saved quits anyway
            if (s->paused && (save(s) || s->broken)) s->running = false;
            return;
        default: break;
    }
    if (s->paused || s->broken) return;
    switch (k) {
        case 'w': case 'W': case RKEY_UP: input = INPUT_UP; break;
        case 's': case 'S': case RKEY_DOWN: input = INPUT_DOWN; break;
        case 'a': case 'A': case RKEY_LEFT: input = INPUT_LEFT; break;
        case 'd': case 'D': case RKEY_RIGHT: input = INPUT_RIGHT; break;
        case 'f': case 'F': input = INPUT_FORWARD; break;
        case '1': s->game.speed = SPEED_SLOW; break;
        case '2': s->game.speed = SPEED_NORMAL; break;
        case '3': s->game.speed = SPEED_FAST; break;
        case RKEY_WHEEL_UP: if (s->game.speed > SPEED_SLOW) s->game.speed--; break;     // slower
        case RKEY_WHEEL_DOWN: if (s->game.speed < SPEED_FAST) s->game.speed++; break;   // faster
        default: break;
    }
    if (input != INPUT_NONE && s->pending == INPUT_NONE) s->pending = input;
}


// one slot of the game, timed when it ticks
static void slot(session_t *s)
{
    input_t input = s->pending;
    s->pending = INPUT_NONE;
    slot_result_t result;
    int64_t start = clock_ns();
    step_status_t status = game_slot(&s->game, input, &result);
    int64_t spent = clock_ns() - start;
    if (status != STEP_OK) {
        s->broken = true;
        note(s, "out of memory: the world could not be calculated (quit, and load it again)");
        s->note_until = INT64_MAX;
        return;
    }
    if (result.ticked) {
        automata_stats_t a;
        automata_stats(s->game.automata, &a);
        stats_tick(&s->stats, (uint64_t)spent, &a, &result.tick, s->game.mode);
    }
}


static void read_world(const void *source, pos_t corner, size_t w, size_t h, tile_t *out)
{
    automata_read_rect(source, corner, w, h, out);
}


static void draw(session_t *s)
{
    status_t lines;
    status_clear(&lines);
    if (s->paused) {
        status_line(&lines);
        status_add(&lines, STYLE_BOLD, "PAUSED");
    }
    stats_status(&s->stats, &s->game, s->view, &lines);
    if (s->note_until > clock_ms()) {
        status_line(&lines);
        status_add(&lines, STYLE_TEXT, "%s", s->note);
    }
    window_t windows[2];
    pos_t grab = { 0 };
    bool grabbing = automata_grab(s->game.automata, &grab);
    frame_t frame = {
        .windows = windows,
        .window_count = legend_windows(&s->legend, windows),
        .labels = s->labels,
        .grabbing = grabbing,
        .grab = grab,
        .read = read_world,
        .source = s->game.automata,
        .side_bits = automata_setup(s->game.automata).side_bits,
        .player = automata_player(s->game.automata),
        .lines = lines.lines,
        .line_count = lines.count,
    };
    render_frame(&frame);
}


/*
    An existing file is loaded, and a file that cannot be loaded stops the game before the
    terminal is taken (so the message can be read, and the file is never overwritten). A
    missing file is a new world, saved there on the first save.
*/
static bool open_world(session_t *s)
{
    FILE *f = fopen(s->path, "rb");
    if (f == nullptr) {
        if (game_new(&s->game, &NEW_WORLD)) return true;
        fprintf(stderr, "esk_base: not enough memory for a new world\n");
        return false;
    }
    fclose(f);
    const char *error = game_load(&s->game, s->path);
    if (error == nullptr) return true;
    fprintf(stderr, "esk_base: %s: %s\n", s->path, error);
    return false;
}


int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: esk_base [WORLD]\n");
        return EXIT_FAILURE;
    }
    static session_t s;
    s.path = argc == 2 ? argv[1] : "world.esk";
    s.view = VIEW_GAME;
    s.running = true;
    legend_init(&s.legend);
    if (!open_world(&s)) return EXIT_FAILURE;
    game_set_phase_hook(&s.game, stats_phase, &s.stats);
    const char *error = render_open();
    if (error != nullptr) {
        fprintf(stderr, "esk_base: %s\n", error);
        game_free(&s.game);
        return EXIT_FAILURE;
    }

    int64_t slot_end = clock_ms() + SLOT_MS, counted = clock_ms();
    while (s.running) {
        for (int64_t left = slot_end - clock_ms(); left > 0 && s.running; left = slot_end - clock_ms()) {
            int k = render_key((int)left);
            if (k != RKEY_NONE) key(&s, k);
        }
        if (!s.running) break;
        int64_t now = clock_ms();
        slot_end = slot_end + SLOT_MS > now ? slot_end + SLOT_MS : now + SLOT_MS;
        if (!s.paused && !s.broken) {
            slot(&s);
            s.game.played_ms += (uint64_t)(clock_ms() - counted);
        }
        counted = clock_ms();
        draw(&s);
    }

    render_close();
    game_free(&s.game);
    return EXIT_SUCCESS;
}
