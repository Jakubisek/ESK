/*
    esk_base: the base game. One world file, played in the terminal.

        esk_base [WORLD | PROOF]
        esk_base --verify PROOF
        esk_base --verify-full PROOF
        esk_base --version

    WORLD is a world save (.eskw; a missing one is a new world with the default settings, saved
    there on the first save) or a text world (.txt, in the standard notation: played as
    creative, in a normal borderless world). A text world is a template, never saved over: its
    first save makes a world save beside it (see save_as_world()), and the world goes on as
    that file; leaving a changed text world asks whether to save it so or discard it. The game's
    world files lie next to its executable (see worlds.h): the menu offers the world saves and
    text worlds there, and saves new worlds there. Without WORLD the game loads the default
    world, world.eskw there; while there is none, it starts at the new world screen, the name
    "world" offered.

    PROOF is a proof file (.eskp, exported from the menu, see save.h). It is replayed, then
    shown as a rewind that cannot be played on: only looked through, from its start to its
    end; Esc quits. --verify replays it without showing anything and prints its final score;
    --verify-full prints everything the replay tells (the steps, the state of play, the world).
    A proof that does not replay is refused, with the exit status 1. --version prints the build's
    version and every version number its files and rules must match (see version.h).

    Keys: w a s d or the arrows move (step, push, pull), f fast-forward, 1 2 3 the speed (slow,
    normal, fast; also the mouse wheel), Tab cycles the status lines (the game line, the game
    line with statistics, none), L cycles the legend (recipes, blocks, both, none; PgUp and
    PgDn scroll it), i switches the label view (every tile's letter, the held tile in the
    player's colours), c centres the view, Esc opens the menu (the world stands still while it
    is open, see menu.h), Space rewinds (see below), Ctrl+R jumps to the end of the proof
    rewound from, Ctrl+S saves, Ctrl+C saves and quits (see below).

    Rewinding (Space, or "rewind world" in the menu) stops the world and shows its past states,
    from its proof (see engines/common/rewind.h): left and right (or a and d) a step back and
    forth, up and down (or w and s) 100 steps, the mouse wheel 10 steps, Home the start and End
    the present; PgUp and PgDn still scroll the legend. Esc (or Space) goes back to the present;
    Enter plays on from the state shown, as a new branch of the world. The world rewound from is
    kept, at its present: Ctrl+R switches to it, after a confirmation (the branch is kept the
    same way, so Ctrl+R switches back). Only the last world rewound from is kept, and the file
    holds whichever was saved last.

    A save that would drop TRUNCATE_WARN_STEPS steps or more of the proof in the file (after
    rewinding further back than that and playing on) asks first, whatever it was saving for
    (Ctrl+S, quitting, another world).

    Ctrl+C saves the world and quits, as "save and quit" in the menu does: rewinding can undo
    anything, so nothing is ever quit without saving by accident (interrupt()). A world with
    nothing to save (none, a proof, a broken one) quits at once. Closing the terminal
    window, or ending the game from outside, saves it the same way, without asking anything
    (see catch_end_signals()).

    The loop runs in slots of SLOT_MS (see game.h): it waits out each slot reading keys, then
    gives the game the slot's input and draws the frame. The time played counts the slots run,
    by the clock (so the time in the menu, or in a world that could not go on, does not count).
    At most one move waits for the next slot; keys beyond it are dropped, so holding a key never
    queues up moves. A slot that ends late (a slow tick, a slow terminal) is not made up for:
    the next one starts from now.
*/
#define _POSIX_C_SOURCE 200809L     // sigaction()

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automata/automata.h"
#include "automata/tiles.h"
#include "engines/common/clock.h"
#include "engines/common/economy.h"
#include "engines/common/numbers.h"
#include "engines/common/game.h"
#include "engines/common/rewind.h"
#include "engines/common/save.h"
#include "engines/common/text.h"
#include "engines/common/version.h"
#include "engines/esk_base/menu.h"
#include "engines/esk_base/stats.h"
#include "render/legend.h"
#include "render/render.h"
#include "render/status.h"

/// a world started from the command line, when its file is missing: the new world screen's defaults
static const new_world_t DEFAULT_WORLD = { .mode = MODE_FREEPLAY, .side_bits = WORLD_BITS_NORMAL, .border = false,
                                           .background = T_EMPTY };

/// the longest file name of a world
constexpr size_t FILE_MAX = 256;

/// the most rows a menu shows at once
constexpr size_t MENU_ROWS = 64;

/// how long a note (saved, an error) stays on screen, in milliseconds
constexpr int64_t NOTE_MS = 3000;

/// how far PgUp and PgDn scroll the legend, in lines
constexpr int LEGEND_PAGE = 6;

/// how far up and down move a rewind, and a notch of the mouse wheel, in steps
constexpr int64_t REWIND_JUMP = 100;
constexpr int64_t REWIND_WHEEL = 10;

/// the time a rewind replays for before a frame is drawn (and keys are taken again)
constexpr uint64_t REWIND_BUDGET_NS = 40000000;

/// the cursor of a typed input is on, then off, for this long each (counted from the last key,
/// so it shows while typing)
constexpr int64_t CURSOR_BLINK_MS = 500;

/// Ctrl+R (the terminal sends it as the byte 18)
constexpr int KEY_CTRL_R = 'R' & 0x1f;

/// a save that would drop this many steps of the file's proof, or more, asks first
// a first guess: a few undone moves stay well below it, a minute or two of play goes over
constexpr uint64_t TRUNCATE_WARN_STEPS = 500;

/**
    A world with what belongs to its proof: the ladder of snapshots to rewind it with, and how
    much of the proof in the file it shares.
*/
typedef struct {
    game_t game;
    rewind_t ladder;
    uint64_t shared;        ///< the first steps of its proof that are the file's too
} timeline_t;

/**
    Everything the loop keeps besides the game.
*/
typedef struct {
    game_t game;            ///< the world, if one is loaded
    rewind_t ladder;        ///< its snapshots, for rewinding (empty if memory ran out: no rewinding then)
    bool loaded;
    bool proof_only;        ///< a proof file: only rewound through, never played on or saved
    bool seeking;           ///< rewinding: the world stands still, a past state is shown
    seek_t seek;
    uint32_t seek_levels[UPGRADE_COUNT];    ///< the upgrades of the state shown last (to tell when a purchase is passed)
    bool has_other;         ///< the world last rewound from (or the branch switched away from) is kept
    timeline_t other;       ///< it
    uint64_t branch_at;     ///< the steps the two have in common
    uint64_t saved_steps;   ///< the steps of the proof in the file
    uint64_t shared;        ///< the first steps of the current proof that are the file's too
    bool truncate_ok;       ///< the next save may drop much of the file's proof (confirmed)
    bool discard_ok;        ///< the world may be left unsaved (confirmed: a text world's changes discarded)
    bool save_as_ok;        ///< a text world may be left by saving it as a world save (confirmed)
    bool quitting;          ///< Ctrl+C failed to save, and no other key came since: another Ctrl+C quits unsaved
    menu_action_t after_save;   ///< what a save waiting for that confirmation was for
    char after_file[FILE_MAX];  ///< the file to load after it, for ACTION_LOAD
    char confirm_question[FILE_MAX + 100];  ///< the texts of the confirmation
    char confirm_details[FILE_MAX + 400];
    char confirm_yes[FILE_MAX + 40];
    char confirm_no[FILE_MAX + 40];
    bool text_world;        ///< it is a text world: never saved over (its first save makes a world save)
    char file[FILE_MAX];    ///< its file
    stats_t stats;
    view_t view;            ///< which status lines are shown
    legend_t legend;
    bool labels;            ///< the label view
    menu_t menu;            ///< the menu; the world stands still while it is open
    int64_t last_key_ms;    ///< when the last key came (the cursor's blinking starts from it)
    bool broken;            ///< a step failed even after rebuilding the world: nothing more runs
    bool running;
    input_t pending;        ///< the input waiting for the next slot
    char note[FILE_MAX + 200];  ///< a message for a while
    int64_t note_until;
} session_t;


static void note(session_t *s, const char *text)
{
    size_t len = strlen(text);
    if (len >= sizeof s->note) len = sizeof s->note - 1;     // a longer text is cut short
    memcpy(s->note, text, len);
    s->note[len] = '\0';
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
    Asks whether to save over much of the file's proof: the confirmation says how much would
    be dropped. Its yes saves and goes on with what the save was for (`after`).
*/
static void ask_truncate(session_t *s, menu_action_t after)
{
    s->after_save = after;
    snprintf(s->confirm_question, sizeof s->confirm_question, "this save drops %llu of the steps saved in %s",
             (unsigned long long)(s->saved_steps - s->shared), s->file);
    snprintf(s->confirm_details, sizeof s->confirm_details,
             "The file holds the world after %llu steps, and this world shares only the first %llu of them (you rewound "
             "and continued from there). The rest is lost once saved. If you rewound only to look back, Ctrl+R switches "
             "to the end of the proof you rewound from.%s",
             (unsigned long long)s->saved_steps, (unsigned long long)s->shared,
             after == ACTION_QUIT ? " Ctrl+C quits without saving (the file keeps its last save)." : "");
    confirm_t confirm = { .title = "Save", .question = s->confirm_question, .yes = "save anyway", .details = s->confirm_details,
                          .no = "do not save", .action = ACTION_SAVE_ANYWAY };
    menu_confirm(&s->menu, &confirm);
}


// the file beside a world's file with another extension (its own .eskw or .txt replaced)
static void sibling(const char *file, const char *extension, char *out, size_t size)
{
    size_t stem = strlen(file);
    if (worlds_has_extension(file, WORLD_EXTENSION)) stem -= strlen(WORLD_EXTENSION);
    else if (worlds_has_extension(file, TEXT_EXTENSION)) stem -= strlen(TEXT_EXTENSION);
    snprintf(out, size, "%.*s%s", (int)stem, file, extension);
}


/// the most names free_name() tries (NAME.eskw, then NAME-2.eskw up to this)
constexpr int SAVE_AS_TRIES = 999;

/*
    A name for a new file that overwrites nothing: STEM plus the extension, or the first of
    STEM-2, STEM-3, ... (plus the extension) that does not exist. False if every name is taken,
    or too long.
*/
static bool free_name(const char *stem, const char *extension, char *out, size_t size)
{
    int written = snprintf(out, size, "%s%s", stem, extension);
    for (int n = 2; n <= SAVE_AS_TRIES && written >= 0 && (size_t)written < size && worlds_exists(out); n++) {
        written = snprintf(out, size, "%s-%d%s", stem, n, extension);
    }
    return written >= 0 && (size_t)written < FILE_MAX && !worlds_exists(out);
}


/*
    The world save a text world is saved as: beside it, of the same name (machine.txt ->
    machine.eskw), or the first free one of machine-2.eskw, machine-3.eskw, ... (see
    free_name()).
*/
static bool save_as_name(const session_t *s, char *out, size_t size)
{
    char stem[FILE_MAX];
    sibling(s->file, "", stem, sizeof stem);
    return free_name(stem, WORLD_EXTENSION, out, size);
}


/*
    Saves a text world (asked or confirmed already). A text file is a template, not a world:
    it lacks the world's size, border, background and proof, and it is never saved over. So
    the save writes a world save of its own beside it (save_as_name()): the text as its start,
    in the normal borderless world it was loaded into, and every step since as its proof, so
    all of it can be rewound. From then on the world is that file (later saves go there); the
    text file stays as it was. The only way back to text is the menu's "export as text".
*/
static bool save_as_world(session_t *s)
{
    char file[FILE_MAX], text[3 * FILE_MAX + 100];
    if (!save_as_name(s, file, sizeof file)) {
        snprintf(text, sizeof text, "not saved: no free name for a world save beside %s (it is read-only)", s->file);
        tell(s, text);
        return false;
    }
    const char *error = game_save(&s->game, file);
    if (error) {
        snprintf(text, sizeof text, "not saved: %s: %s", file, error);
        tell(s, text);
        return false;
    }
    snprintf(text, sizeof text, "saved as %s (the text world %s is read-only: continuing with %s)", file,
             s->file, file);
    tell(s, text);
    snprintf(s->file, sizeof s->file, "%s", file);
    s->text_world = false;
    return true;
}


/*
    Saves the world, and tells how it went (a text world is saved as a world save of its own,
    see save_as_world()). Without a world there is nothing to save, which counts as saved. A
    save that would drop much of the file's proof waits for a confirmation instead (and counts
    as not saved, for now): `after` is what it was for, done once confirmed.
*/
static bool save_for(session_t *s, menu_action_t after)
{
    if (!s->loaded) return true;
    if (s->proof_only) {
        tell(s, "a proof is read-only: it is not saved");
        return false;
    }
    if (s->broken) {
        tell(s, "not saved: the world could not be calculated (quit, and load it again)");
        return false;
    }
    if (s->saved_steps - s->shared >= TRUNCATE_WARN_STEPS && !s->truncate_ok) {
        ask_truncate(s, after);
        return false;
    }
    s->truncate_ok = false;
    if (s->text_world) {
        if (!save_as_world(s)) return false;
    } else {
        const char *error = game_save(&s->game, s->file);
        char text[FILE_MAX + 200];
        if (error) snprintf(text, sizeof text, "not saved: %s", error);
        else snprintf(text, sizeof text, "saved %s", s->file);
        tell(s, text);
        if (error) return false;
    }
    // the file holds this proof now; the world kept besides it shares what the two have in common
    s->saved_steps = s->shared = rewind_steps(&s->game);
    if (s->has_other) s->other.shared = s->branch_at;
    return true;
}


static bool save(session_t *s)
{
    return save_for(s, ACTION_NONE);
}


/*
    Asks how to leave a changed text world (it is never saved over): saved as a world save of
    its own (ACTION_SAVE_AS), or its changes discarded (ACTION_DISCARD). Either goes on with
    what it was leaving for (`leaving`); Esc stays.
*/
static void ask_text_world(session_t *s, menu_action_t leaving)
{
    char file[FILE_MAX];
    if (!save_as_name(s, file, sizeof file)) snprintf(file, sizeof file, "a world save");
    s->after_save = leaving;
    snprintf(s->confirm_question, sizeof s->confirm_question, "%s is a text world: it is read-only", s->file);
    snprintf(s->confirm_yes, sizeof s->confirm_yes, "save as %s", file);
    snprintf(s->confirm_no, sizeof s->confirm_no, "discard the changes (%s is kept unchanged)", s->file);
    snprintf(s->confirm_details, sizeof s->confirm_details,
             "A text file is only a template. Saved, the world continues as %s: the text as its start, and everything "
             "done since as its proof, all of it rewindable.%s", file,
             leaving == ACTION_QUIT ? " Ctrl+C saves it so, and quits." : "");
    confirm_t confirm = { .title = "Text world", .question = s->confirm_question, .yes = s->confirm_yes,
                          .details = s->confirm_details, .no = s->confirm_no, .action = ACTION_SAVE_AS,
                          .no_action = ACTION_DISCARD };
    menu_confirm(&s->menu, &confirm);
}


/*
    Before leaving the world (for another one, or quitting): saves it. A world that could not
    be calculated is not saved, and is left as it is (its file keeps the last save). A lost
    world is saved like any other: its proof can rewind out of it, once it is loaded again
    too, so it is no dead end worth keeping out of the file (as it was in the prototype,
    which had no rewinding). A text world with changes asks first (ask_text_world()), and its answer comes back
    here as discard_ok or save_as_ok; one that has not taken a step yet is left as it is (the
    world ticks on its own, so that is only right after loading it).
*/
static bool save_before_leaving(session_t *s, menu_action_t leaving)
{
    if (s->broken) return true;
    if (s->text_world && s->discard_ok) {
        s->discard_ok = false;
        return true;
    }
    if (s->text_world && !s->save_as_ok) {
        if (rewind_steps(&s->game) == 0 && !s->has_other) return true;
        ask_text_world(s, leaving);
        return false;
    }
    s->save_as_ok = false;
    return save_for(s, leaving);
}


// the statistics start afresh, with the phase hook on the world
static void restart_stats(session_t *s)
{
    s->stats = (stats_t){ 0 };
    game_set_phase_hook(&s->game, stats_phase, &s->stats);
}


// releases the world kept besides the current one
static void drop_other(session_t *s)
{
    if (!s->has_other) return;
    game_free(&s->other.game);
    rewind_free(&s->other.ladder);
    s->has_other = false;
}


/*
    Puts a game in place of the current world (which is released, with the world kept besides
    it), and starts its statistics and its ladder afresh.
*/
static void switch_to(session_t *s, game_t *game, const char *file, bool text_world)
{
    if (s->loaded) {
        game_free(&s->game);
        rewind_free(&s->ladder);
    }
    drop_other(s);
    s->game = *game;
    if (!rewind_init(&s->ladder, &s->game, REWIND_MAX_BYTES)) s->ladder = (rewind_t){ 0 };
    s->saved_steps = s->shared = rewind_steps(&s->game);     // a text world's file holds none
    if (text_world) s->saved_steps = s->shared = 0;
    s->loaded = true;
    s->text_world = text_world;
    s->broken = false;
    s->pending = INPUT_NONE;
    snprintf(s->file, sizeof s->file, "%s", file);
    restart_stats(s);
    render_recenter();
}


/*
    The game ends with no one left to ask (see catch_end_signals()): the world is saved as
    Ctrl+C saves it, with each question answered the way that loses the least. A text world is
    saved as a world save of its own (it is never saved over). A save that drops much of the
    file's proof is done anyway: the proof dropped is the one the player rewound away from and
    played on without, while the world not saved would be everything played since. A world
    with nothing to save is left as it is.
*/
static void end_unasked(session_t *s)
{
    s->running = false;
    if (!s->loaded || s->proof_only) return;
    s->truncate_ok = true;
    s->save_as_ok = true;
    s->discard_ok = false;
    (void)save_before_leaving(s, ACTION_NONE);
}


// ---------------------------------------------------------------------------------------------
// rewinding

static void start_rewind(session_t *s)
{
    if (s->ladder.count == 0) {
        note(s, "not enough memory to rewind this world");
        return;
    }
    s->menu.screen = MENU_CLOSED;
    s->pending = INPUT_NONE;
    seek_start(&s->seek, &s->game);
    memcpy(s->seek_levels, s->game.state.levels, sizeof s->seek_levels);
    s->seeking = true;
}


/*
    One piece of a rewind's replay. When the state shown has other upgrades than the one shown
    before, the rewind passed a purchase (back or forth), which nothing on the world shows: a
    note says so.
*/
static void run_rewind(session_t *s)
{
    (void)seek_run(&s->seek, &s->game, &s->ladder, REWIND_BUDGET_NS);
    const uint32_t *now = s->seek.at_state.levels;
    char text[300] = "", piece[120];
    for (upgrade_t u = 0; u < UPGRADE_COUNT; u++) {
        if (now[u] == s->seek_levels[u]) continue;
        snprintf(piece, sizeof piece, "%s%s %s (level %u -> %u)", text[0] ? "; " : "",
                 now[u] < s->seek_levels[u] ? "rewound past buying" : "replayed buying", economy_upgrade_name(u),
                 s->seek_levels[u], now[u]);
        strncat(text, piece, sizeof text - strlen(text) - 1);
    }
    if (text[0]) note(s, text);
    memcpy(s->seek_levels, now, sizeof s->seek_levels);
}


static void stop_rewind(session_t *s)
{
    seek_free(&s->seek);
    s->seeking = false;
    render_recenter();
}


/*
    Plays on from the state shown: it becomes the current world, a branch with the proof up to
    there, and the world rewound from is kept besides it (in place of the one kept before).
    At the present there is nothing to branch: the rewind only ends.
*/
static void play_on(session_t *s)
{
    if (s->seek.target != s->seek.at || s->seek.work != nullptr) {
        note(s, "still replaying: please wait");
        return;
    }
    if (s->seek.at == rewind_steps(&s->game)) {
        stop_rewind(s);
        return;
    }
    timeline_t branch;
    uint64_t at = s->seek.at;
    if (!seek_resume(&s->seek, &s->game, &s->ladder, &branch.game, &branch.ladder)) {
        note(s, "not enough memory to continue from there");
        stop_rewind(s);
        return;
    }
    drop_other(s);
    s->other = (timeline_t){ .game = s->game, .ladder = s->ladder, .shared = s->shared };
    s->has_other = true;
    s->branch_at = at;
    if (at < s->shared) s->shared = at;
    s->game = branch.game;
    s->ladder = branch.ladder;
    s->broken = false;
    restart_stats(s);
    stop_rewind(s);
    char text[200];
    snprintf(text, sizeof text, "continuing from step %llu (Ctrl+R switches back to the proof rewound from)",
             (unsigned long long)at);
    note(s, text);
}


/*
    Switches the current world and the one kept besides it (confirmed already). The time played
    goes on from the current world's: it is the time spent in the world, whichever proof.
*/
static void switch_timelines(session_t *s)
{
    timeline_t current = { .game = s->game, .ladder = s->ladder, .shared = s->shared };
    s->other.game.played_ms = s->game.played_ms;
    s->game = s->other.game;
    s->ladder = s->other.ladder;
    s->shared = s->other.shared;
    s->other = current;
    s->broken = false;
    s->pending = INPUT_NONE;
    restart_stats(s);
    render_recenter();
    note(s, "switched to the other proof's end (Ctrl+R switches back)");
}


static const confirm_t SWITCH_CONFIRM = {
    .title = "Back to the old proof",
    .question = "switch to the end of the proof you rewound from?",
    .yes = "switch",
    .details = "This world is not lost: it is kept the same way, and Ctrl+R comes back to it. Only the two are kept, "
               "and the saved file holds only one of them.",
    .no = "cancel",
    .action = ACTION_SWITCH,
};


// a key while rewinding: moving through the proof, playing on, going back; the views work too
static void rewind_key(session_t *s, int k)
{
    if (s->proof_only && (k == RKEY_ESC || k == ' ')) {      // a proof has no world to go back to
        s->running = false;
        return;
    }
    if (s->proof_only && k == RKEY_ENTER) {
        note(s, "a proof is read-only: cannot continue into the world");
        return;
    }
    switch (k) {
        case RKEY_ESC: case ' ': stop_rewind(s); return;
        case RKEY_ENTER: play_on(s); return;
        case RKEY_LEFT: case 'a': case 'A': seek_move(&s->seek, &s->game, -1); return;
        case RKEY_RIGHT: case 'd': case 'D': seek_move(&s->seek, &s->game, 1); return;
        case RKEY_UP: case 'w': case 'W': seek_move(&s->seek, &s->game, -REWIND_JUMP); return;
        case RKEY_DOWN: case 's': case 'S': seek_move(&s->seek, &s->game, REWIND_JUMP); return;
        case RKEY_PAGE_UP: legend_scroll(&s->legend, -LEGEND_PAGE); return;
        case RKEY_PAGE_DOWN: legend_scroll(&s->legend, LEGEND_PAGE); return;
        case RKEY_WHEEL_UP: seek_move(&s->seek, &s->game, -REWIND_WHEEL); return;
        case RKEY_WHEEL_DOWN: seek_move(&s->seek, &s->game, REWIND_WHEEL); return;
        case RKEY_HOME: seek_move(&s->seek, &s->game, INT64_MIN / 2); return;
        case RKEY_END: seek_move(&s->seek, &s->game, INT64_MAX / 2); return;
        case '\t': s->view = (s->view + 1) % VIEW_COUNT; return;
        case 'c': case 'C': render_recenter(); return;
        case 'l': case 'L': legend_cycle(&s->legend); return;
        case 'i': case 'I': s->labels = !s->labels; return;
        default: return;
    }
}


/*
    The rewind's status lines: where the state shown lies in the proof (and the score then, in
    a mode that keeps one), the step into it in plain words, whether a replay is still on its
    way, and the keys.
*/
static void rewind_status(const session_t *s, status_t *lines)
{
    const seek_t *k = &s->seek;
    status_line(lines);
    status_add(lines, STYLE_BOLD, "%s", s->proof_only ? "PROOF" : "REWIND");
    status_add(lines, STYLE_TEXT, "    tick %llu of %llu    step %llu of %llu", (unsigned long long)k->at_ticks,
               (unsigned long long)s->game.log.ticks, (unsigned long long)k->at, (unsigned long long)rewind_steps(&s->game));
    if (s->game.mode != MODE_CREATIVE) status_add(lines, STYLE_TEXT, "    score %llu", (unsigned long long)k->at_state.score);
    char step[64];
    rewind_describe(k, &s->game, step, sizeof step);
    status_add(lines, STYLE_BOLD, "    %s", step);
    if (k->target != k->at || k->work != nullptr) {
        status_add(lines, STYLE_DIM, "    replaying to step %llu", (unsigned long long)k->target);
    }
    if (k->at == rewind_steps(&s->game)) status_add(lines, STYLE_DIM, s->proof_only ? "    (the end)" : "    (the present)");
    status_line(lines);
    if (s->proof_only) {
        status_add(lines, STYLE_DIM, "left/right: step 1   wheel: 10   up/down: 100   Home/End: start, end   Esc: quit");
    } else {
        status_add(lines, STYLE_DIM, "left/right: step 1   wheel: 10   up/down: 100   Home/End: start, present   "
                                     "Enter: continue from here   Esc: discard rewind");
    }
}


// loads a file into a game: a text world by its extension, otherwise a world save
static const char *load_file(game_t *game, const char *file, bool *text_world)
{
    *text_world = worlds_has_extension(file, TEXT_EXTENSION);
    return *text_world ? game_load_text(game, file) : game_load(game, file);
}


/*
    Loads a world in place of the current one, which is saved first (and stays if that fails,
    or waits if the save asks first). A world that fails to load leaves the current one as it
    was.
*/
static void load_world(session_t *s, const char *chosen)
{
    char file[FILE_MAX], text[FILE_MAX + 200];
    snprintf(file, sizeof file, "%s", chosen);
    if (s->loaded && strcmp(file, s->file) == 0) {      // the world already loaded: back to it
        s->menu.screen = MENU_CLOSED;
        return;
    }
    snprintf(s->after_file, sizeof s->after_file, "%s", file);
    if (!save_before_leaving(s, ACTION_LOAD)) return;
    game_t game;
    bool text_world;
    const char *error = load_file(&game, file, &text_world);
    if (error) {
        snprintf(text, sizeof text, "%s: %s", file, error);
        tell(s, text);
        return;
    }
    switch_to(s, &game, file, text_world);
    s->menu.screen = MENU_CLOSED;
    snprintf(text, sizeof text, "loaded %s", file);
    note(s, text);
}


static void act(session_t *s, menu_action_t action);

// after a confirmation about saving: goes on with what the save was for
static void go_on(session_t *s)
{
    if (s->after_save == ACTION_LOAD) load_world(s, s->after_file);
    else if (s->after_save != ACTION_NONE) act(s, s->after_save);
    else (void)save(s);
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
        case ACTION_REWIND:
            start_rewind(s);
            break;
        case ACTION_SWITCH:
            switch_timelines(s);
            break;
        case ACTION_BUY: {
            upgrade_t u = menu_chosen_upgrade(&s->menu);
            uint64_t price = economy_price(&s->game.state, u);
            bool bought = false;
            if (s->broken) {
                tell(s, "unrecoverable failure: cannot continue (please reload)");
                break;
            }
            if (game_lost(&s->game)) {
                // the player's score should be 0 anyway
                tell(s, "this world is lost: cannot purchase");
                break;
            }
            if (game_buy(&s->game, u, &bought) != STEP_OK) {
                s->broken = true;
                tell(s, "out of memory: cannot continue (please reload)");
                break;
            }
            if (bought) snprintf(text, sizeof text, "bought %s, level %u", economy_upgrade_name(u), s->game.state.levels[u]);
            else if (s->game.state.levels[u] >= UPGRADE_MAX_LEVEL) snprintf(text, sizeof text, "%s is at its highest level", economy_upgrade_name(u));
            else {
                char short_price[16];
                number_short(price, short_price, sizeof short_price);
                snprintf(text, sizeof text, "not enough score: %s costs %s", economy_upgrade_name(u), short_price);
            }
            tell(s, text);
            break;
        }
        case ACTION_SAVE_ANYWAY:
            s->truncate_ok = true;
            go_on(s);
            break;
        case ACTION_SAVE_AS:
            s->save_as_ok = true;
            go_on(s);
            break;
        case ACTION_DISCARD:
            s->discard_ok = true;
            go_on(s);
            break;
        case ACTION_QUIT:
            if (s->proof_only || save_before_leaving(s, ACTION_QUIT)) s->running = false;
            break;
        case ACTION_NEW: {
            char file[FILE_MAX];
            snprintf(file, sizeof file, "%s%s", s->menu.name, WORLD_EXTENSION);
            if (!save_before_leaving(s, ACTION_NEW)) break;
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
            snprintf(text, sizeof text, "successfully created a new world: %s", file);
            note(s, text);
            break;
        }
        case ACTION_LOAD:
            load_world(s, menu_chosen_file(&s->menu));
            break;
        case ACTION_EXPORT: {
            char file[FILE_MAX + 8];
            sibling(s->file, TEXT_EXTENSION, file, sizeof file);
            const char *error = worlds_exists(file) ? "a file with that name already exists (it was not overwritten)"
                                                    : game_save_text(&s->game, file);
            if (error) snprintf(text, sizeof text, "not exported: %s: %s", file, error);
            else snprintf(text, sizeof text, "exported as %s (border and background excluded)", file);
            tell(s, text);
            break;
        }
        case ACTION_EXPORT_PROOF: {
            char file[FILE_MAX + 8];
            sibling(s->file, PROOF_EXTENSION, file, sizeof file);
            const char *error = worlds_exists(file) ? "a proof with that name already exists (it was not overwritten)"
                                                    : game_save_proof(&s->game, file);
            if (error) snprintf(text, sizeof text, "not exported: %s: %s", file, error);
            else snprintf(text, sizeof text, "the proof exported as %s (%llu steps)", file,
                          (unsigned long long)rewind_steps(&s->game));
            tell(s, text);
            break;
        }
        default: break;
    }
}


/*
    Ctrl+C: saves and quits (ACTION_QUIT). Wherever it comes, a confirmation open then is left
    first. When the save asks first (a text world, or a save that drops much of the file's
    proof), the question says what another Ctrl+C does, and it does that: a text world is saved
    as a world save of its own, and the other save is not done (the file keeps its last save);
    either way the game quits. When the save fails, the game stays and says why: another Ctrl+C
    right after (no other key between) quits without saving. So two presses always get out,
    three when saving a text world fails too.
*/
static void interrupt(session_t *s)
{
    bool asking = s->menu.screen == MENU_CONFIRM && s->after_save == ACTION_QUIT;
    if (asking && s->menu.confirm.action == ACTION_SAVE_AS) {
        s->menu.screen = s->menu.confirm_from;
        act(s, ACTION_SAVE_AS);
    } else if (s->quitting || (asking && s->menu.confirm.action == ACTION_SAVE_ANYWAY)) {
        s->running = false;
        return;
    } else {
        if (s->menu.screen == MENU_CONFIRM) s->menu.screen = s->menu.confirm_from;
        act(s, ACTION_QUIT);
    }
    if (!s->running || s->menu.screen == MENU_CONFIRM) return;
    // the save failed: it said why
    char text[sizeof s->menu.message + 60];
    snprintf(text, sizeof text, "Ctrl+C again quits without saving; %s", menu_open_now(s) ? s->menu.message : s->note);
    tell(s, text);
    s->quitting = true;
}


/*
    A key: moves and fast-forward wait for the next slot (one at most), everything else acts
    at once. While the menu is open the keys are the menu's, except quitting and saving.
*/
static void key(session_t *s, int k)
{
    s->last_key_ms = clock_ms();
    input_t input = INPUT_NONE;
    if (k == RKEY_INTERRUPT) {
        interrupt(s);
        return;
    }
    if (k != RKEY_RESIZE) s->quitting = false;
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
    if (s->seeking) {
        rewind_key(s, k);
        return;
    }
    switch (k) {
        case RKEY_ESC: menu_open(&s->menu); s->pending = INPUT_NONE; return;
        case ' ': start_rewind(s); return;
        case KEY_CTRL_R:
            if (s->has_other) menu_confirm(&s->menu, &SWITCH_CONFIRM);
            else note(s, "Ctrl+R: nothing to switch to (no rewind has been played on yet)");
            s->pending = INPUT_NONE;
            return;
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


static const confirm_t LOST_CONFIRM = {
    .title = "Lost",
    .question = "your score reached 0: the world is lost",
    .yes = "rewind",
    .details = "You cannot continue playing in this world. You can still rewind to any point in the past to recover it, "
               "or start a new one from the menu (rewinding is still possible after you quit and load this world again).",
    .no = "view world",
    .action = ACTION_REWIND,
};


// the goal's summary: what it took to get there
/*
    The goal is reached: its proof is exported at once, as NAME-goal.eskp next to the game (or
    the first free NAME-goal-2.eskp, ...), and the goal screen tells where it went, or why it
    could not be written (it can still be exported from the menu).
*/
static void show_goal(session_t *s)
{
    char stem[FILE_MAX + 8], file[FILE_MAX + 16];
    sibling(s->file, "", stem, sizeof stem);
    strncat(stem, "-goal", sizeof stem - strlen(stem) - 1);
    const char *error = free_name(stem, PROOF_EXTENSION, file, sizeof file) ? game_save_proof(&s->game, file)
                                                                           : "no free name for it";
    char note[200];
    if (error) snprintf(note, sizeof note, "It could not be saved (%s): export it from the menu.", error);
    else snprintf(note, sizeof note, "The proof with the name shown above was saved next to game executable. "
            "I would love to see how you did it, especially in survival: please send it to jakubisek555@seznam.cz.");
    menu_goal(&s->menu, error ? "not saved" : file, note);
}


/*
    One slot of the game, timed when it ticks. Reaching the goal shows its summary, and losing
    the world says so (both stop the world while they are open, as the menu does).
*/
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
        note(s, "out of memory: cannot continue calculations (please reload)");
        s->note_until = INT64_MAX;
        return;
    }
    rewind_note(&s->ladder, &s->game, (uint64_t)spent);
    if (result.acted) stats_move(&s->stats, &result.action, economy_reward(&s->game.state, true));
    if (result.ticked) {
        automata_stats_t a;
        automata_stats(s->game.automata, &a);
        stats_tick(&s->stats, (uint64_t)spent, &a, &result.tick, economy_reward(&s->game.state, false));
    }
    if (result.goal) show_goal(s);
    if (game_lost(&s->game) && (result.acted || result.ticked)) menu_confirm(&s->menu, &LOST_CONFIRM);
}


// whether a coordinate, unwrapped (see read_world()), is in the world or its border band
static bool within_band(int64_t u, int64_t side, int64_t border)
{
    return u >= -border && u < side + border;
}


/*
    The world as the screen shows it. A world without a border shows everything, wrapping as it
    wraps. A world with one is a world the player chose to close, and across its border band
    lies only the world's opposite edge, which nothing can reach: that is hidden (TILE_HIDDEN,
    so the band shows one line, on the player's side). A cell is judged by where it lies seen
    from the player: its coordinates unwrapped around the player's (the corner is always up and
    to the left of the player, less than the screen away), it is shown while it lies in the
    world or in the band (the band straddles the seam: its cells on both sides are shown).
    Note: this is exact only while the screen is smaller than the world, which holds for every
    world the menu makes (the smallest is 1024 cells across); in a smaller one, part of it may be
    hidden or shown twice.
*/
static void read_world(const void *source, pos_t corner, size_t w, size_t h, tile_t *out)
{
    const automata_t *a = source;
    automata_read_rect(a, corner, w, h, out);
    setup_t setup = automata_setup(a);
    if (setup.border == 0) return;
    int64_t side = (int64_t)1 << setup.side_bits, border = setup.border;
    coord_t mask = (coord_t)(side - 1);
    pos_t p = automata_player(a);
    int64_t left = (int64_t)p.x - (int64_t)((coord_t)(p.x - corner.x) & mask);
    int64_t top = (int64_t)p.y - (int64_t)((coord_t)(p.y - corner.y) & mask);
    for (size_t y = 0; y < h; y++) {
        bool row_shown = within_band(top + (int64_t)y, side, border);
        for (size_t x = 0; x < w; x++) {
            if (!row_shown || !within_band(left + (int64_t)x, side, border)) out[y * w + x] = TILE_HIDDEN;
        }
    }
}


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
    if (s->seeking) rewind_status(s, &lines);
    else if (s->loaded) stats_status(&s->stats, &s->game, s->view, &lines);
    if (s->loaded && !s->seeking && game_lost(&s->game)) {
        status_line(&lines);
        status_add(&lines, STYLE_BOLD, "LOST");
        status_add(&lines, STYLE_DIM, "    the score reached 0: Space rewinds the world, Esc opens the menu");
    }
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
        const automata_t *world = s->seeking ? seek_world(&s->seek, &s->game) : s->game.automata;
        frame.grabbing = automata_grab(world, &frame.grab);
        frame.read = read_world;
        frame.source = world;
        frame.side_bits = automata_setup(world).side_bits;
        frame.player = automata_player(world);
    }
    static menu_row_t rows[MENU_ROWS];
    static status_t menu_text;
    menu_view_t menu;
    if (menu_open_now(s)) {
        menu_session_t session = { .loaded = s->loaded, .text_world = s->text_world, .file = s->file, .game = &s->game };
        menu_view(&s->menu, &session, &menu, rows, MENU_ROWS, &menu_text);
        menu.cursor_hidden = (clock_ms() - s->last_key_ms) / CURSOR_BLINK_MS % 2 == 1;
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
        fprintf(stderr, "esk_base: %s: the name is too long (at most %zu characters)\n", file, FILE_MAX - 1);
        return false;
    }
    game_t game;
    bool text_world = worlds_has_extension(file, TEXT_EXTENSION), proof = worlds_has_extension(file, PROOF_EXTENSION);
    const char *error = nullptr;
    if (proof) {
        fprintf(stderr, "esk_base: replaying %s\n", file);
        error = game_load_proof(&game, file);
        text_world = false;
    } else if (!worlds_exists(file) && !text_world) {
        if (!game_new(&game, &DEFAULT_WORLD)) error = "not enough memory for a new world";
    } else {
        error = load_file(&game, file, &text_world);
    }
    if (error) {
        fprintf(stderr, "esk_base: %s: %s\n", file, error);
        return false;
    }
    switch_to(s, &game, file, text_world);
    s->proof_only = proof;
    return true;
}


/*
    A proof replayed without the screen (--verify, --verify-full): its final score, or with
    `full` everything the replay tells. The file is named as on the command line (the game's
    directory plays no part here).
*/
static int verify(const char *file, bool full)
{
    game_t game;
    int64_t started = clock_ms();
    const char *error = game_load_proof(&game, file);
    if (error != nullptr) {
        fprintf(stderr, "esk_base: %s: %s\n", file, error);
        return EXIT_FAILURE;
    }
    if (!full) {
        printf("%llu\n", (unsigned long long)game.state.score);
        game_free(&game);
        return EXIT_SUCCESS;
    }
    static const char *const MODES[MODE_COUNT] = { [MODE_FREEPLAY] = "freeplay", [MODE_CREATIVE] = "creative",
                                                   [MODE_SURVIVAL] = "survival" };
    setup_t setup = automata_setup(game.automata);
    pos_t p = automata_player(game.automata);
    printf("proof        %s\n", file);
    printf("rules        game v%u, automata v%u\n", (unsigned)GAME_RULES, (unsigned)AUTOMATA_RULES);
    printf("mode         %s\n", MODES[game.mode]);
    printf("world        2^%u x 2^%u, border %u, background %s\n", (unsigned)setup.side_bits, (unsigned)setup.side_bits,
           (unsigned)setup.border, setup.background == T_MATTER ? "matter" : "empty");
    printf("steps        %llu: %llu ticks, %llu moves, %llu purchases\n", (unsigned long long)log_steps(&game.log),
           (unsigned long long)game.log.ticks, (unsigned long long)game.log.actions, (unsigned long long)game.log.purchases);
    printf("score        %llu%s\n", (unsigned long long)game.state.score, economy_on(game.mode) ? "" : " (the mode keeps none)");
    for (upgrade_t u = 0; u < UPGRADE_COUNT; u++) printf("upgrade      %s: level %u\n", economy_upgrade_name(u), game.state.levels[u]);
    printf("goal         %s\n", game.state.won ? "reached" : "not reached");
    printf("lost         %s\n", game_lost(&game) ? "yes" : "no");
    printf("blocks       ");
    for (tile_t t = T_EMPTY + 1; t < T_COUNT; t++) {
        if (t == T_PLAYER || t == T_BORDER) continue;
        printf("%s%c: %llu", t == T_EMPTY + 1 ? "" : ", ", tile_letter(t), (unsigned long long)automata_count(game.automata, t));
    }
    putchar('\n');
    printf("economy      %llu blocks\n", (unsigned long long)economy_blocks(game.automata));
    printf("player       %lld, %lld (from the middle of the world)\n",
           (long long)((int64_t)p.x - ((int64_t)1 << setup.side_bits) / 2), (long long)((int64_t)p.y - ((int64_t)1 << setup.side_bits) / 2));
    printf("world hash   %016llx\n", (unsigned long long)automata_hash(game.automata));
    printf("replayed in  %lld ms\n", (long long)(clock_ms() - started));
    game_free(&game);
    return EXIT_SUCCESS;
}


/// the signal that ends the game (see catch_end_signals()), 0 while none came
static volatile sig_atomic_t end_signal = 0;

static void on_end_signal(int signal)
{
    end_signal = signal;
}


/*
    Closing the terminal window sends the game SIGHUP, shutting the machine down or `kill`
    SIGTERM, and `kill -INT` SIGINT (the terminal's own Ctrl+C is a key here: it never sends
    one). Each only marks that the game is to end; the loop then saves the world and quits
    (end_unasked()), the screen no longer drawn. They are caught before the terminal is taken,
    so ncurses leaves them alone (it catches only signals still at their default).
*/
static void catch_end_signals(void)
{
    struct sigaction action = { .sa_handler = on_end_signal };
    sigemptyset(&action.sa_mask);
    sigaction(SIGHUP, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGINT, &action, nullptr);
}


int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        version_print(stdout, "esk_base");
        return EXIT_SUCCESS;
    }
    if (argc == 3 && (strcmp(argv[1], "--verify") == 0 || strcmp(argv[1], "--verify-full") == 0)) {
        return verify(argv[2], strcmp(argv[1], "--verify-full") == 0);
    }
    if (argc > 2 || (argc == 2 && argv[1][0] == '-')) {
        fprintf(stderr, "usage: esk_base [WORLD | PROOF]\n       esk_base --verify PROOF\n       esk_base --verify-full PROOF\n"
                        "       esk_base --version\n");
        return EXIT_FAILURE;
    }
    static session_t s;
    s.view = VIEW_GAME;
    s.running = true;
    legend_init(&s.legend);
    char file[FILE_MAX + 1];        // one more, so a name too long is still seen as one by open_world()
    const char *moved = worlds_enter(argv[0], argc == 2 ? argv[1] : nullptr, file, sizeof file);
    if (moved != nullptr) {
        fprintf(stderr, "esk_base: %s\n", moved);
        return EXIT_FAILURE;
    }
    if (argc < 2) snprintf(file, sizeof file, "%s%s", DEFAULT_WORLD_NAME, WORLD_EXTENSION);
    if ((argc == 2 || worlds_exists(file)) && !open_world(&s, file)) return EXIT_FAILURE;
    if (!s.loaded) menu_open_new(&s.menu);
    if (s.proof_only) start_rewind(&s);
    catch_end_signals();
    const char *error = render_open();
    if (error != nullptr) {
        fprintf(stderr, "esk_base: %s\n", error);
        if (s.loaded) game_free(&s.game);
        return EXIT_FAILURE;
    }

    int64_t slot_end = clock_ms() + SLOT_MS, counted = clock_ms();
    while (s.running) {
        for (int64_t left = slot_end - clock_ms(); left > 0 && s.running && !end_signal; left = slot_end - clock_ms()) {
            int k = render_key((int)left);
            if (k != RKEY_NONE) key(&s, k);
        }
        if (end_signal) end_unasked(&s);
        if (!s.running) break;
        int64_t now = clock_ms();
        slot_end = slot_end + SLOT_MS > now ? slot_end + SLOT_MS : now + SLOT_MS;
        if (s.seeking) {
            run_rewind(&s);
        } else if (s.loaded && !menu_open_now(&s) && !s.broken && !game_lost(&s.game)) {
            slot(&s);
            s.game.played_ms += (uint64_t)(clock_ms() - counted);
        }
        counted = clock_ms();
        draw(&s);
    }

    render_close();
    seek_free(&s.seek);
    drop_other(&s);
    if (s.loaded) {
        game_free(&s.game);
        rewind_free(&s.ladder);
    }
    menu_free(&s.menu);
    return EXIT_SUCCESS;
}
