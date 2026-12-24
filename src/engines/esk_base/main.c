/*
    esk_base: the base game. One world file, played in the terminal.

        esk_base [WORLD]

    WORLD is a world save (.esk; a missing one is a new world with the default settings, saved
    there on the first save) or a text world (.txt, in the standard notation: played as
    creative, in a large borderless world, and saved back into the same text file). Without
    WORLD the game starts in the menu, with no world loaded. The menu offers the world saves
    and text worlds of the current directory, and saves new worlds there.

    Keys: w a s d or the arrows move (step, push, pull), f fast-forward, 1 2 3 the speed (slow,
    normal, fast; also the mouse wheel), Tab cycles the status lines (the game line, the game
    line with statistics, none), L cycles the legend (recipes, blocks, both, none; PgUp and
    PgDn scroll it), i switches the label view (every tile's letter, the held tile marked),
    c centres the view, Esc opens the menu (the world stands still while it is open, see
    menu.h), Ctrl+S saves, Ctrl+C quits without saving.

    The loop runs in slots of SLOT_MS (see game.h): it waits out each slot reading keys, then
    gives the game the slot's input and draws the frame. The time played counts the slots run,
    by the clock (so the time in the menu, or in a world that could not go on, does not count). At most one move waits for the next
    slot; keys beyond it are dropped, so holding a key never queues up moves. A slot that ends
    late (a slow tick, a slow terminal) is not made up for: the next one starts from now.

    TODO: a new world is always freeplay; the choice of mode comes with the new world menu
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "engines/common/clock.h"
#include "engines/common/game.h"
#include "engines/common/save.h"
#include "engines/common/text.h"
#include "engines/esk_base/menu.h"
#include "engines/esk_base/stats.h"
#include "render/legend.h"
#include "render/render.h"
#include "render/status.h"

/// a world started from the command line, when its file is missing
// TODO: the small looping test world, as the menu's new world; the game's default size is 2^16
static const new_world_t DEFAULT_WORLD = { .mode = MODE_FREEPLAY, .side_bits = 7, .border = false, .background = T_EMPTY };

/// the longest file name of a world
constexpr size_t FILE_MAX = 256;

/// the most rows a menu shows at once
constexpr size_t MENU_ROWS = 64;

/// how long a note (saved, an error) stays on screen, in milliseconds
constexpr int64_t NOTE_MS = 3000;

/// how far PgUp and PgDn scroll the legend, in lines
constexpr int LEGEND_PAGE = 6;

/**
    Everything the loop keeps besides the game.
*/
typedef struct {
    game_t game;            ///< the world, if one is loaded
    bool loaded;
    bool text_world;        ///< it is a text world: saved as text
    char file[FILE_MAX];    ///< its file
    stats_t stats;
    view_t view;            ///< which status lines are shown
    legend_t legend;
    bool labels;            ///< the label view
    menu_t menu;            ///< the menu; the world stands still while it is open
    bool broken;            ///< a step failed even after rebuilding the world: nothing more runs
    bool running;
    input_t pending;        ///< the input waiting for the next slot
    char note[FILE_MAX + 200];  ///< a message for a while
    int64_t note_until;
} session_t;


static void note(session_t *s, const char *text)
{
    snprintf(s->note, sizeof s->note, "%s", text);
    s->note_until = clock_ms() + NOTE_MS;
}


// tells how something went: in the menu if it is open, otherwise as a note
static void tell(session_t *s, const char *text)
{
    if (s->menu.screen != MENU_CLOSED) menu_message(&s->menu, text);
    else note(s, text);
}


static bool menu_open_now(const session_t *s)
{
    return s->menu.screen != MENU_CLOSED;
}


/*
    Saves the world (a text world as text, into its file), and tells how it went. Without a
    world there is nothing to save, which counts as saved.
*/
static bool save(session_t *s)
{
    if (!s->loaded) return true;
    if (s->broken) {
        tell(s, "not saved: the world could not be calculated (quit, and load it again)");
        return false;
    }
    const char *error = s->text_world ? game_save_text(&s->game, s->file) : game_save(&s->game, s->file);
    char text[FILE_MAX + 200];
    if (error) snprintf(text, sizeof text, "not saved: %s", error);
    else snprintf(text, sizeof text, "saved %s", s->file);
    tell(s, text);
    return error == nullptr;
}


/*
    Before leaving the world for another one: saves it. A world that could not be calculated
    cannot be saved, and is left as it is (its file keeps the last save).
*/
static bool save_before_leaving(session_t *s)
{
    return s->broken || save(s);
}


/*
    Puts a game in place of the current world (which is released), and starts its statistics
    afresh.
*/
static void switch_to(session_t *s, game_t *game, const char *file, bool text_world)
{
    if (s->loaded) game_free(&s->game);
    s->game = *game;
    s->loaded = true;
    s->text_world = text_world;
    s->broken = false;
    s->pending = INPUT_NONE;
    snprintf(s->file, sizeof s->file, "%s", file);
    s->stats = (stats_t){ 0 };
    game_set_phase_hook(&s->game, stats_phase, &s->stats);
    render_recenter();
}


// loads a file into a game: a text world by its extension, otherwise a world save
static const char *load_file(game_t *game, const char *file, bool *text_world)
{
    *text_world = worlds_has_extension(file, TEXT_EXTENSION);
    return *text_world ? game_load_text(game, file) : game_load(game, file);
}


/*
    The menu's choices. Leaving the world (for a new one, another one, or quitting) saves it
    first, and does not leave it if that fails; a world that fails to load or to be made
    leaves the current one as it was.
*/
static void act(session_t *s, menu_action_t action)
{
    char text[FILE_MAX + 200];
    game_t game;
    switch (action) {
        case ACTION_RESUME:
            s->menu.screen = MENU_CLOSED;
            break;
        case ACTION_QUIT:
            if (save_before_leaving(s)) s->running = false;
            break;
        case ACTION_NEW: {
            char file[FILE_MAX];
            snprintf(file, sizeof file, "%s%s", s->menu.name, WORLD_EXTENSION);
            if (!save_before_leaving(s)) break;
            if (!game_new(&game, &s->menu.settings)) {
                tell(s, "not enough memory for the new world");
                break;
            }
            const char *error = game_save(&game, file);
            if (error) {
                game_free(&game);
                snprintf(text, sizeof text, "the new world could not be saved: %s", error);
                tell(s, text);
                break;
            }
            switch_to(s, &game, file, false);
            s->menu.screen = MENU_CLOSED;
            snprintf(text, sizeof text, "new world %s", file);
            note(s, text);
            break;
        }
        case ACTION_LOAD: {
            char file[FILE_MAX];
            snprintf(file, sizeof file, "%s", menu_chosen_file(&s->menu));
            if (s->loaded && strcmp(file, s->file) == 0) {      // the world already loaded: back to it
                s->menu.screen = MENU_CLOSED;
                break;
            }
            if (!save_before_leaving(s)) break;
            bool text_world;
            const char *error = load_file(&game, file, &text_world);
            if (error) {
                snprintf(text, sizeof text, "%s: %s", file, error);
                tell(s, text);
                break;
            }
            switch_to(s, &game, file, text_world);
            s->menu.screen = MENU_CLOSED;
            snprintf(text, sizeof text, "loaded %s", file);
            note(s, text);
            break;
        }
        case ACTION_EXPORT: {
            char file[FILE_MAX + 8];
            size_t stem = strlen(s->file);
            if (worlds_has_extension(s->file, WORLD_EXTENSION)) stem -= strlen(WORLD_EXTENSION);
            snprintf(file, sizeof file, "%.*s%s", (int)stem, s->file, TEXT_EXTENSION);
            const char *error = worlds_exists(file) ? "the file exists already (it is not overwritten)"
                                                    : game_save_text(&s->game, file);
            if (error) snprintf(text, sizeof text, "not exported: %s: %s", file, error);
            else snprintf(text, sizeof text, "exported as %s (only the tiles: no size, border or background)", file);
            tell(s, text);
            break;
        }
        default: break;
    }
}


/*
    A key: moves and fast-forward wait for the next slot (one at most), everything else acts
    at once. While the menu is open the keys are the menu's, except quitting and saving.
*/
static void key(session_t *s, int k)
{
    input_t input = INPUT_NONE;
    if (k == RKEY_INTERRUPT) {
        s->running = false;
        return;
    }
    if (k == RKEY_SAVE) {
        (void)save(s);
        return;
    }
    if (k == RKEY_RESIZE) return;
    if (menu_open_now(s)) {
        menu_session_t session = { .loaded = s->loaded, .text_world = s->text_world, .file = s->file, .game = &s->game };
        act(s, menu_key(&s->menu, k, &session));
        return;
    }
    switch (k) {
        case RKEY_ESC: menu_open(&s->menu); s->pending = INPUT_NONE; return;
        case '\t': s->view = (s->view + 1) % VIEW_COUNT; return;
        case 'c': case 'C': render_recenter(); return;
        case 'l': case 'L': legend_cycle(&s->legend); return;
        case 'i': case 'I': s->labels = !s->labels; return;
        case RKEY_PAGE_UP: legend_scroll(&s->legend, -LEGEND_PAGE); return;
        case RKEY_PAGE_DOWN: legend_scroll(&s->legend, LEGEND_PAGE); return;
        default: break;
    }
    if (s->broken) return;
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


// no world: nothing but empty cells
static void read_nothing(const void *, pos_t, size_t w, size_t h, tile_t *out)
{
    for (size_t i = 0; i < w * h; i++) out[i] = T_EMPTY;
}


/*
    A frame: the world (or nothing, without one) under its status lines and windows, and the
    menu over everything while it is open.
*/
static void draw(session_t *s)
{
    status_t lines;
    status_clear(&lines);
    if (s->loaded) stats_status(&s->stats, &s->game, s->view, &lines);
    if (s->note_until > clock_ms()) {
        status_line(&lines);
        status_add(&lines, STYLE_TEXT, "%s", s->note);
    }
    window_t windows[2];
    frame_t frame = {
        .windows = windows,
        .window_count = legend_windows(&s->legend, windows),
        .labels = s->labels,
        .read = read_nothing,
        .side_bits = DEFAULT_WORLD.side_bits,
        .lines = lines.lines,
        .line_count = lines.count,
    };
    if (s->loaded) {
        frame.grabbing = automata_grab(s->game.automata, &frame.grab);
        frame.read = read_world;
        frame.source = s->game.automata;
        frame.side_bits = automata_setup(s->game.automata).side_bits;
        frame.player = automata_player(s->game.automata);
    }
    static menu_row_t rows[MENU_ROWS];
    static status_t menu_text;
    menu_view_t menu;
    if (menu_open_now(s)) {
        menu_session_t session = { .loaded = s->loaded, .text_world = s->text_world, .file = s->file, .game = &s->game };
        menu_view(&s->menu, &session, &menu, rows, MENU_ROWS, &menu_text);
        frame.menu = &menu;
    }
    render_frame(&frame);
}


/*
    The world named on the command line. An existing file is loaded, and a file that cannot be
    loaded stops the game before the terminal is taken (so the message can be read, and the
    file is never overwritten). A missing world save is a new world with the default settings,
    saved there on the first save; a missing text world is an error (there is nothing to play).
*/
static bool open_world(session_t *s, const char *file)
{
    if (strlen(file) >= FILE_MAX) {
        fprintf(stderr, "esk_base: %s: the name is too long\n", file);
        return false;
    }
    game_t game;
    bool text_world = worlds_has_extension(file, TEXT_EXTENSION);
    const char *error = nullptr;
    if (!worlds_exists(file) && !text_world) {
        if (!game_new(&game, &DEFAULT_WORLD)) error = "not enough memory for a new world";
    } else {
        error = load_file(&game, file, &text_world);
    }
    if (error) {
        fprintf(stderr, "esk_base: %s: %s\n", file, error);
        return false;
    }
    switch_to(s, &game, file, text_world);
    return true;
}


int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: esk_base [WORLD]\n");
        return EXIT_FAILURE;
    }
    static session_t s;
    s.view = VIEW_GAME;
    s.running = true;
    legend_init(&s.legend);
    if (argc == 2 && !open_world(&s, argv[1])) return EXIT_FAILURE;
    if (!s.loaded) menu_open(&s.menu);
    const char *error = render_open();
    if (error != nullptr) {
        fprintf(stderr, "esk_base: %s\n", error);
        if (s.loaded) game_free(&s.game);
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
        if (s.loaded && !menu_open_now(&s) && !s.broken) {
            slot(&s);
            s.game.played_ms += (uint64_t)(clock_ms() - counted);
        }
        counted = clock_ms();
        draw(&s);
    }

    render_close();
    if (s.loaded) game_free(&s.game);
    menu_free(&s.menu);
    return EXIT_SUCCESS;
}
