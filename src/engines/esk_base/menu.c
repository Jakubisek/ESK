#include "engines/esk_base/menu.h"
#include "engines/common/docs.h"
#include "engines/common/economy.h"
#include "engines/common/numbers.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/**
    The rows of the top screen.
*/
typedef enum {
    ITEM_RESUME,
    ITEM_REWIND,
    ITEM_UPGRADES,
    ITEM_NEW,
    ITEM_LOAD,
    ITEM_EXPORT,
    ITEM_EXPORT_PROOF,
    ITEM_HELP,
    ITEM_QUIT,
    ITEM_COUNT
} item_t;

/**
    The rows of the new world screen.
*/
typedef enum {
    FIELD_NAME,
    FIELD_MODE,
    FIELD_SIZE,
    FIELD_BACKGROUND,
    FIELD_BORDER,
    FIELD_CREATE,
    FIELD_COUNT
} field_t;

static const char *const ITEM_TEXT[ITEM_COUNT] = {
    [ITEM_RESUME] = "continue", [ITEM_REWIND] = "rewind world", [ITEM_UPGRADES] = "upgrades", [ITEM_NEW] = "new world", [ITEM_LOAD] = "load world",
    [ITEM_EXPORT] = "export as text", [ITEM_EXPORT_PROOF] = "export proof", [ITEM_HELP] = "help", [ITEM_QUIT] = "save and quit",
};

/*
    What each mode is, under its row on the new world screen, one line each: what it is for,
    its constraints, and its goal last. The row keeps room for the longest, so the rows below
    it stay put when the mode changes.
*/
static const char *const MODE_DESCRIPTIONS[MODE_COUNT] = {
    [MODE_FREEPLAY] = "Default: recommended for new players.\n"
                      "Start with a score of 1000; every generated matter block costs score.\n"
                      "-\n"
                      "-\n"
                      "Destroy or transform a score block to get 1000 score.\n"
                      "Reach a score of 1 000 000.",
    [MODE_SURVIVAL] = "Advanced: recommended for experienced players.\n"
                      "Start with a score of 1000; every generated matter block costs score.\n"
                      "Every move that changes your position costs 1 score.\n"
                      "If your score ever reaches 0, the world is lost.\n"
                      "Destroy or transform a score block to get 1000 score.\n"
                      "Reach a score of 1 000 000.",
    [MODE_CREATIVE] = "Default for imports: recommended for testing.\n"
                      "Pull a generator away from any block to copy it, at no cost.\n"
                      "Score is measured but not kept.\n"
                      "-\n"
                      "-\n"
                      "No goal.",
};

// the mode names on the new world screen
static const char *const MODE_VALUES[MODE_COUNT] = { [MODE_FREEPLAY] = "freeplay", [MODE_CREATIVE] = "creative",
                                                     [MODE_SURVIVAL] = "survival" };

// the sizes on the new world screen, in the order left and right go through them
static const uint8_t SIZE_BITS[] = { WORLD_BITS_SMALL, WORLD_BITS_NORMAL, WORLD_BITS_LARGE };
static const char *const SIZE_VALUES[] = { "small: 1024^2", "normal: 65536^2", "large: (2^32)^2" };
constexpr size_t SIZE_COUNT = sizeof SIZE_BITS / sizeof SIZE_BITS[0];


// the place of a size in SIZE_BITS (a size not there counts as the first)
static size_t size_index(uint8_t side_bits)
{
    for (size_t i = 0; i < SIZE_COUNT; i++) {
        if (SIZE_BITS[i] == side_bits) return i;
    }
    return 0;
}


// the rows the top screen has now: resume, rewind and export only with a world (export not for
// text), upgrades only with an economy
static size_t top_items(const menu_session_t *session, item_t items[ITEM_COUNT])
{
    size_t n = 0;
    if (session->loaded) {
        items[n++] = ITEM_RESUME;
        items[n++] = ITEM_REWIND;
        if (economy_on(session->game->mode)) items[n++] = ITEM_UPGRADES;
    }
    items[n++] = ITEM_NEW;
    items[n++] = ITEM_LOAD;
    if (session->loaded && !session->text_world) items[n++] = ITEM_EXPORT;
    if (session->loaded) items[n++] = ITEM_EXPORT_PROOF;
    items[n++] = ITEM_HELP;
    items[n++] = ITEM_QUIT;
    return n;
}


void menu_open(menu_t *menu)
{
    menu->screen = MENU_TOP;
    menu->selected = 0;
    menu->top_selected = 0;
    menu->top = 0;
    menu->message[0] = '\0';
}


void menu_message(menu_t *menu, const char *message)
{
    snprintf(menu->message, sizeof menu->message, "%s", message);
}


upgrade_t menu_chosen_upgrade(const menu_t *menu)
{
    return menu->selected < UPGRADE_COUNT ? (upgrade_t)menu->selected : UPGRADE_CAPACITY;
}


const char *menu_chosen_file(const menu_t *menu)
{
    return menu->selected < menu->files.count ? menu->files.names[menu->selected] : "";
}


// moves the selection up or down a list, wrapping around at its ends
static void move(menu_t *menu, int by, size_t count)
{
    if (count == 0) return;
    menu->selected = (menu->selected + count + (size_t)(by + (int)count)) % count;
}

static bool is_up(int key)
{
    return key == RKEY_UP || key == RKEY_WHEEL_UP;
}

static bool is_down(int key)
{
    return key == RKEY_DOWN || key == RKEY_WHEEL_DOWN;
}


// to a screen, its first row selected; back to the top, the row it was left by
static void go(menu_t *menu, menu_screen_t screen)
{
    if (screen == MENU_CLOSED) {
        menu->screen = MENU_CLOSED;
        return;
    }
    if (menu->screen == MENU_TOP) menu->top_selected = menu->selected;
    menu->screen = screen;
    menu->selected = screen == MENU_TOP ? menu->top_selected : 0;
    menu->top = 0;
}


/*
    To the new world screen, with the default settings, and the default world's name while
    there is no such file (otherwise no name: a name in use would only be refused).
*/
static void go_new(menu_t *menu)
{
    go(menu, MENU_NEW);
    char file[MENU_NAME_MAX + 8];
    snprintf(file, sizeof file, "%s%s", DEFAULT_WORLD_NAME, WORLD_EXTENSION);
    snprintf(menu->name, sizeof menu->name, "%s", worlds_exists(file) ? "" : DEFAULT_WORLD_NAME);
    menu->name_len = strlen(menu->name);
    menu->settings = (new_world_t){ .mode = MODE_FREEPLAY, .side_bits = WORLD_BITS_NORMAL, .background = T_EMPTY };
}


void menu_open_new(menu_t *menu)
{
    menu_open(menu);
    go_new(menu);
}


static menu_action_t key_top(menu_t *menu, int key, const menu_session_t *session)
{
    item_t items[ITEM_COUNT];
    size_t n = top_items(session, items);
    if (menu->selected >= n) menu->selected = 0;
    if (key == RKEY_ESC) return session->loaded ? ACTION_RESUME : ACTION_NONE;
    if (is_up(key) || key == 'w' || key == 'W') move(menu, -1, n);
    if (is_down(key) || key == 's' || key == 'S') move(menu, 1, n);
    if (key != RKEY_ENTER) return ACTION_NONE;
    switch (items[menu->selected]) {
        case ITEM_RESUME: return ACTION_RESUME;
        case ITEM_REWIND: return ACTION_REWIND;
        case ITEM_UPGRADES: go(menu, MENU_UPGRADES); return ACTION_NONE;
        case ITEM_NEW:
            go_new(menu);
            return ACTION_NONE;
        case ITEM_LOAD:
            if (!worlds_list(&menu->files)) menu_message(menu, "the game's directory could not be read");
            else if (menu->files.count == 0) menu_message(menu, "no worlds (only showing .eskw or .txt files)");
            else go(menu, MENU_LOAD);
            return ACTION_NONE;
        case ITEM_EXPORT: return ACTION_EXPORT;
        case ITEM_EXPORT_PROOF: return ACTION_EXPORT_PROOF;
        case ITEM_HELP: go(menu, MENU_HELP); return ACTION_NONE;
        case ITEM_QUIT: return ACTION_QUIT;
        default: return ACTION_NONE;
    }
}


// a character a world's name may have (it becomes a file name)
static bool name_char(int key)
{
    return (key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9') || key == ' ' || key == '-'
           || key == '_';
}


// "create": the name checked, the new world asked for
static menu_action_t create(menu_t *menu)
{
    char file[MENU_NAME_MAX + 8];
    snprintf(file, sizeof file, "%s%s", menu->name, WORLD_EXTENSION);
    if (menu->name_len == 0 || menu->name[0] == ' ' || menu->name[menu->name_len - 1] == ' ') {
        menu_message(menu, "type a name first (it may not start or end with a space)");
        menu->selected = FIELD_NAME;
        return ACTION_NONE;
    }
    if (worlds_exists(file)) {
        menu_message(menu, "a world of that name exists already");
        menu->selected = FIELD_NAME;
        return ACTION_NONE;
    }
    return ACTION_NEW;
}


/*
    The name is typed whenever its row is selected (so the arrows move between rows, not the
    letters w and s); left and right change the other settings. Enter creates the world only
    on "create" (a name that will not do selects the name, with a message); anywhere else it
    goes to "create", so a world is made by a second, deliberate Enter.
*/
static menu_action_t key_new(menu_t *menu, int key)
{
    if (key == RKEY_ESC) {
        go(menu, MENU_TOP);
        return ACTION_NONE;
    }
    if (key == RKEY_ENTER) {
        if (menu->selected == FIELD_CREATE) return create(menu);
        menu->selected = FIELD_CREATE;
        return ACTION_NONE;
    }
    if (is_up(key)) move(menu, -1, FIELD_COUNT);
    if (is_down(key)) move(menu, 1, FIELD_COUNT);
    bool change = key == RKEY_LEFT || key == RKEY_RIGHT;
    switch ((field_t)menu->selected) {
        case FIELD_NAME:
            if (name_char(key) && menu->name_len < MENU_NAME_MAX) {
                menu->name[menu->name_len++] = (char)key;
                menu->name[menu->name_len] = '\0';
            }
            if (key == RKEY_BACKSPACE && menu->name_len > 0) menu->name[--menu->name_len] = '\0';
            break;
        case FIELD_MODE:      // left goes back through the modes, right forward
            if (change) {
                int by = key == RKEY_LEFT ? MODE_COUNT - 1 : 1;
                menu->settings.mode = (game_mode_t)((menu->settings.mode + by) % MODE_COUNT);
            }
            break;
        case FIELD_SIZE:      // left smaller, right larger, stopping at the ends
            if (change) {
                size_t i = size_index(menu->settings.side_bits);
                if (key == RKEY_LEFT && i > 0) i--;
                if (key == RKEY_RIGHT && i + 1 < SIZE_COUNT) i++;
                menu->settings.side_bits = SIZE_BITS[i];
            }
            break;
        case FIELD_BACKGROUND:
            if (change) menu->settings.background = menu->settings.background == T_EMPTY ? T_MATTER : T_EMPTY;
            break;
        case FIELD_BORDER:
            if (change) menu->settings.border = !menu->settings.border;
            break;
        default: break;
    }
    return ACTION_NONE;
}


static menu_action_t key_load(menu_t *menu, int key)
{
    if (key == RKEY_ESC) go(menu, MENU_TOP);
    if (is_up(key) || key == 'w' || key == 'W') move(menu, -1, menu->files.count);
    if (is_down(key) || key == 's' || key == 'S') move(menu, 1, menu->files.count);
    return key == RKEY_ENTER ? ACTION_LOAD : ACTION_NONE;
}


void menu_confirm(menu_t *menu, const confirm_t *confirm)
{
    menu->confirm_from = menu->screen;
    if (menu->screen == MENU_CLOSED) menu_open(menu);
    menu->confirm = *confirm;
    go(menu, MENU_CONFIRM);
    menu->message[0] = '\0';
}


// a confirmation: its yes (the first row) returns its action, its no its no_action; Esc goes back
static menu_action_t key_confirm(menu_t *menu, int key)
{
    if (is_up(key) || is_down(key) || key == RKEY_LEFT || key == RKEY_RIGHT) move(menu, 1, menu->confirm.no ? 2 : 1);
    if (key != RKEY_ENTER && key != RKEY_ESC) return ACTION_NONE;
    menu_action_t action = ACTION_NONE;
    if (key == RKEY_ENTER) action = menu->selected == 0 ? menu->confirm.action : menu->confirm.no_action;
    go(menu, menu->confirm_from);
    return action;
}


/*
    The goal screen: its rows are the numbers of the game (GOAL_STATS of them) and the proof,
    shown but never selected, then its one choice, to continue playing.
*/
enum { GOAL_STATS = 4 + UPGRADE_COUNT, GOAL_PROOF = GOAL_STATS, GOAL_CONTINUE, GOAL_ROWS };


void menu_goal(menu_t *menu, const char *proof, const char *note)
{
    menu_open(menu);
    go(menu, MENU_GOAL);
    menu->selected = GOAL_CONTINUE;
    menu->message[0] = '\0';
    snprintf(menu->goal_proof, sizeof menu->goal_proof, "%s", proof);
    snprintf(menu->goal_note, sizeof menu->goal_note, "%s", note);
}


// the parts of the help, in the order left and right go through them, and their files (links name them)
static const doc_t *const HELP_DOCS[HELP_PARTS] = { &DOC_CONTROLS, &DOC_BASICS, &DOC_RULES };
static const char *const HELP_NAMES[HELP_PARTS] = { "controls", "esk basics", "full rules" };
static const char *const HELP_FILES[HELP_PARTS] = { "controls.md", "basics.md", "rules.md" };


// a part of the help, laid out the first time it is needed (nullptr if memory ran out)
static const markdown_t *help_doc(menu_t *menu, size_t part)
{
    markdown_t *md = &menu->help[part];
    if (md->count == 0 && !markdown_lines(md, HELP_DOCS[part]->lines, HELP_DOCS[part]->count)) return nullptr;
    return md;
}


/*
    Follows a link of the part shown: "#anchor" goes to a heading of the same part,
    "file.md#anchor" to one of another part ("file.md" alone to its top). The place it leaves
    is remembered for Backspace (the oldest one forgotten when there are too many). A target
    that leads nowhere says so, and stays.
*/
static void follow_link(menu_t *menu, const char *target)
{
    const char *hash = strchr(target, '#');
    size_t file_len = hash != nullptr ? (size_t)(hash - target) : strlen(target);
    size_t part = menu->help_part;
    if (file_len > 0) {
        for (part = 0; part < HELP_PARTS; part++) {
            if (strlen(HELP_FILES[part]) == file_len && strncmp(HELP_FILES[part], target, file_len) == 0) break;
        }
    }
    const markdown_t *md = part < HELP_PARTS ? help_doc(menu, part) : nullptr;
    size_t line = md == nullptr ? SIZE_MAX : hash == nullptr || hash[1] == '\0' ? 0 : markdown_find(md, hash + 1);
    if (line == SIZE_MAX) {
        char text[sizeof menu->message];
        snprintf(text, sizeof text, "that link leads nowhere: %.400s", target);
        menu_message(menu, text);
        return;
    }
    if (menu->help_back_count == HELP_HISTORY) {
        memmove(menu->help_back, menu->help_back + 1, (HELP_HISTORY - 1) * sizeof *menu->help_back);
        menu->help_back_count--;
    }
    menu->help_back[menu->help_back_count++] = (help_place_t){ menu->help_part, menu->top, menu->help_link };
    menu->help_part = part;
    menu->help_link = 0;
    menu->help_jump = true;
    menu->help_jump_line = line;
}


/*
    Tab marks the next link, Shift+Tab the previous one, only among the links that show: the
    text never scrolls for it. After the last link that shows comes the first one again (and
    the other way round); a marked link out of view counts as none, so Tab starts from the
    first that shows (Shift+Tab from the last).
*/
static void mark_link(menu_t *menu, bool forward)
{
    const menu_links_t *k = &menu->help_links;
    uint16_t first = k->first_shown, last = k->last_shown, mark = menu->help_link;
    if (first == 0) return;
    if (mark < first || mark > last) mark = forward ? first : last;
    else if (forward) mark = mark == last ? first : mark + 1;
    else mark = mark == first ? last : mark - 1;
    menu->help_link = mark;
}

/// how far PgUp and PgDn scroll the help, in rows
constexpr size_t HELP_PAGE = 10;


/*
    The help: left and right switch its part (from its top), Tab and Shift+Tab mark its links,
    Enter follows the marked one and Backspace goes back, the rest scrolls it (the mark stays,
    even out of view).
*/
static void key_help(menu_t *menu, int key)
{
    if (key == RKEY_ESC) {
        go(menu, MENU_TOP);
        return;
    }
    if (key == RKEY_LEFT || key == RKEY_RIGHT || key == 'a' || key == 'A' || key == 'd' || key == 'D') {
        bool back = key == RKEY_LEFT || key == 'a' || key == 'A';
        menu->help_part = (menu->help_part + (back ? HELP_PARTS - 1 : 1)) % HELP_PARTS;
        menu->top = 0;
        menu->help_link = 0;
        return;
    }
    if (key == '\t' || key == RKEY_BACKTAB) {
        mark_link(menu, key == '\t');
        return;
    }
    if (key == RKEY_ENTER) {
        const markdown_t *md = help_doc(menu, menu->help_part);
        if (md != nullptr && menu->help_link != 0 && menu->help_link <= md->link_count) {
            follow_link(menu, md->targets[menu->help_link - 1]);
        }
        return;
    }
    if (key == RKEY_BACKSPACE) {
        if (menu->help_back_count == 0) return;
        help_place_t place = menu->help_back[--menu->help_back_count];
        menu->help_part = place.part;
        menu->top = place.top;
        menu->help_link = place.link;
        return;
    }
    // too far down is fine: the box keeps the last rows in view (and sets `top` back)
    if ((is_up(key) || key == 'w' || key == 'W') && menu->top > 0) menu->top--;
    if (is_down(key) || key == 's' || key == 'S') menu->top++;
    if (key == RKEY_PAGE_UP) menu->top = menu->top > HELP_PAGE ? menu->top - HELP_PAGE : 0;
    if (key == RKEY_PAGE_DOWN) menu->top += HELP_PAGE;
    if (key == RKEY_HOME) menu->top = 0;
    if (key == RKEY_END) menu->top = SIZE_MAX / 2;
}


menu_action_t menu_key(menu_t *menu, int key, const menu_session_t *session)
{
    menu->message[0] = '\0';
    switch (menu->screen) {
        case MENU_TOP: return key_top(menu, key, session);
        case MENU_NEW: return key_new(menu, key);
        case MENU_LOAD: return key_load(menu, key);
        case MENU_CONFIRM: return key_confirm(menu, key);
        case MENU_UPGRADES:
            if (key == RKEY_ESC) go(menu, MENU_TOP);
            if (is_up(key) || key == 'w' || key == 'W') move(menu, -1, UPGRADE_COUNT);
            if (is_down(key) || key == 's' || key == 'S') move(menu, 1, UPGRADE_COUNT);
            return key == RKEY_ENTER ? ACTION_BUY : ACTION_NONE;
        case MENU_HELP: key_help(menu, key); return ACTION_NONE;
        case MENU_GOAL:
            if (key != RKEY_ENTER && key != RKEY_ESC) return ACTION_NONE;
            go(menu, MENU_CLOSED);
            return ACTION_RESUME;
        default: return ACTION_NONE;
    }
}


// ---------------------------------------------------------------------------------------------
// what the menu shows

static const char *const MODE_NAMES[MODE_COUNT] = { [MODE_FREEPLAY] = "FREEPLAY", [MODE_CREATIVE] = "CREATIVE",
                                                    [MODE_SURVIVAL] = "SURVIVAL" };

// the subtitle: the loaded world, its mode and score; or that none is loaded
static const char *subtitle(const menu_session_t *session, status_t *text)
{
    if (!session->loaded) {
        status_add(text, STYLE_TEXT, "no world loaded");
    } else if (session->game->mode == MODE_CREATIVE) {
        status_add(text, STYLE_TEXT, "loaded: %s    %s", session->file, MODE_NAMES[session->game->mode]);
    } else {
        status_add(text, STYLE_TEXT, "loaded: %s    %s    score %llu", session->file, MODE_NAMES[session->game->mode],
                   (unsigned long long)session->game->state.score);
    }
    return text->segments[text->segment_count - 1].text;
}


// a piece of text kept in the frame's storage, for a row
[[gnu::format(printf, 2, 3)]] static const char *stash(status_t *text, const char *format, ...)
{
    char piece[200];
    va_list args;
    va_start(args, format);
    vsnprintf(piece, sizeof piece, format, args);
    va_end(args);
    status_add(text, STYLE_TEXT, "%s", piece);
    return text->segments[text->segment_count - 1].text;
}


/*
    The upgrades: each row the upgrade's name, the price of its next level at the right, and
    what that level does under it; the numbers short (see numbers.h).
*/
static void upgrade_rows(const play_state_t *state, menu_row_t *rows, status_t *text)
{
    char now[16], then[16], price[16];
    for (upgrade_t u = 0; u < UPGRADE_COUNT; u++) {
        play_state_t next = *state;
        next.levels[u]++;
        bool capacity = u == UPGRADE_CAPACITY, player = u == UPGRADE_REWARD_PLAYER;
        number_short(capacity ? economy_capacity(state) : economy_reward(state, player), now, sizeof now);
        number_short(capacity ? economy_capacity(&next) : economy_reward(&next, player), then, sizeof then);
        number_short(economy_price(state, u), price, sizeof price);
        const char *effect = stash(text, "level %u: %s -> %s %s", state->levels[u], now, then,
                                   capacity ? "blocks per step of the cost of matter" : "score per score block");
        rows[u] = (menu_row_t){ .text = economy_upgrade_name(u),
                                .right = state->levels[u] >= UPGRADE_MAX_LEVEL ? "highest level" : stash(text, "%s", price),
                                .detail = effect };
    }
}




void menu_view(menu_t *menu, const menu_session_t *session, menu_view_t *view, menu_row_t *rows, size_t room, status_t *text)
{
    status_clear(text);
    *view = (menu_view_t){ .rows = rows, .selected = menu->selected, .width = 80, .top = &menu->top };
    const char *keys = nullptr;
    switch (menu->screen) {
        case MENU_TOP: {
            item_t items[ITEM_COUNT];
            view->count = top_items(session, items);
            if (menu->selected >= view->count) menu->selected = view->selected = 0;
            for (size_t i = 0; i < view->count && i < room; i++) {
                bool nothing_to_save = items[i] == ITEM_QUIT && !session->loaded;
                rows[i] = (menu_row_t){ .text = nothing_to_save ? "quit esk" : ITEM_TEXT[items[i]] };
            }
            view->title = "ESK";
            view->subtitle = subtitle(session, text);
            keys = session->loaded ? "Enter: choose   Esc: continue   Ctrl+S: save   Ctrl+C: save and quit"
                                   : "Enter: choose   Ctrl+C: quit";
            break;
        }
        case MENU_NEW:
            view->title = "New world";
            view->subtitle = "saved as NAME.eskw, next to the esk_base executable";
            rows[FIELD_NAME] = (menu_row_t){ .text = "name", .input = menu->name };
            rows[FIELD_MODE] = (menu_row_t){ .text = "mode", .right = MODE_VALUES[menu->settings.mode],
                                             .detail = MODE_DESCRIPTIONS[menu->settings.mode],
                                             .details = MODE_DESCRIPTIONS, .detail_count = MODE_COUNT };
            rows[FIELD_SIZE] = (menu_row_t){ .text = "size", .right = SIZE_VALUES[size_index(menu->settings.side_bits)] };
            rows[FIELD_BACKGROUND] = (menu_row_t){ .text = "background", .right = menu->settings.background == T_MATTER ? "matter" : "empty" };
            rows[FIELD_BORDER] = (menu_row_t){ .text = "border", .right = menu->settings.border ? "on" : "off" };
            rows[FIELD_CREATE] = (menu_row_t){ .text = "create", .centered = true };
            view->count = FIELD_COUNT;
            keys = menu->selected == FIELD_CREATE ? "Enter: create   up/down: settings   Esc: back"
                   : menu->selected == FIELD_NAME ? "type the name   up/down: settings   Enter: to create   Esc: back"
                                                  : "left/right: change   Enter: to create   Esc: back";
            break;
        case MENU_LOAD:
            view->title = "Load world";
            status_add(text, STYLE_TEXT, "%zu world%s here (.txt worlds are read-only: saved as .eskw)", menu->files.count,
                       menu->files.count == 1 ? "" : "s");
            view->subtitle = text->segments[text->segment_count - 1].text;
            view->count = menu->files.count < room ? menu->files.count : room;
            for (size_t i = 0; i < view->count; i++) {
                bool current = session->loaded && strcmp(menu->files.names[i], session->file) == 0;
                rows[i] = (menu_row_t){ .text = menu->files.names[i], .right = current ? "(loaded)" : nullptr };
            }
            keys = "Enter: load   Esc: back";
            break;
        case MENU_UPGRADES: {
            char score[16];
            view->title = "Upgrades";
            number_short(session->game->state.score, score, sizeof score);
            view->subtitle = stash(text, "score %s    upgrades improve what score things give and cost", score);
            upgrade_rows(&session->game->state, rows, text);
            view->count = UPGRADE_COUNT;
            keys = "Enter: buy   Esc: back";
            break;
        }
        case MENU_GOAL: {
            const game_t *g = session->game;
            uint64_t seconds = g->played_ms / 1000;
            view->title = "Goal";
            view->subtitle = stash(text, "a score of %llu: the goal is reached", (unsigned long long)g->state.score);
            rows[0] = (menu_row_t){ .text = "time played", .right = stash(text, "%llu:%02u:%02u", (unsigned long long)(seconds / 3600),
                                                                          (unsigned)(seconds / 60 % 60), (unsigned)(seconds % 60)) };
            rows[1] = (menu_row_t){ .text = "moves", .right = stash(text, "%llu", (unsigned long long)g->log.actions) };
            rows[2] = (menu_row_t){ .text = "ticks", .right = stash(text, "%llu", (unsigned long long)g->log.ticks) };
            rows[3] = (menu_row_t){ .text = "blocks in the world",
                                    .right = stash(text, "%llu", (unsigned long long)economy_blocks(g->automata)) };
            for (upgrade_t u = 0; u < UPGRADE_COUNT; u++) {
                rows[4 + u] = (menu_row_t){ .text = economy_upgrade_name(u), .right = stash(text, "level %u", g->state.levels[u]) };
            }
            rows[GOAL_PROOF] = (menu_row_t){ .text = "proof", .right = menu->goal_proof, .detail = menu->goal_note };
            rows[GOAL_CONTINUE] = (menu_row_t){ .text = "continue playing", .centered = true };
            view->count = GOAL_ROWS;
            keys = "Enter, Esc: continue playing";
            break;
        }
        case MENU_CONFIRM:
            view->title = menu->confirm.title;
            view->subtitle = menu->confirm.question;
            rows[0] = (menu_row_t){ .text = menu->confirm.yes, .detail = menu->confirm.details };
            rows[1] = (menu_row_t){ .text = menu->confirm.no };
            view->count = menu->confirm.no ? 2 : 1;
            keys = menu->confirm.no ? "Enter: choose   Esc: no" : "Enter: continue";
            break;
        case MENU_HELP: {
            // each part laid out once, when first shown
            const markdown_t *md = help_doc(menu, menu->help_part);
            if (md == nullptr) {
                menu_message(menu, "not enough memory to load help");
                md = &menu->help[menu->help_part];      // empty
            }
            view->title = "Help";
            view->subtitle = stash(text, "%s%s%s   %s%s%s   %s%s%s", menu->help_part == 0 ? "[" : " ", HELP_NAMES[0],
                                   menu->help_part == 0 ? "]" : " ", menu->help_part == 1 ? "[" : " ", HELP_NAMES[1],
                                   menu->help_part == 1 ? "]" : " ", menu->help_part == 2 ? "[" : " ", HELP_NAMES[2],
                                   menu->help_part == 2 ? "]" : " ");
            view->rows = nullptr;
            view->count = 0;
            view->lines = md->lines;
            view->line_count = md->count;
            view->width = HELP_WIDTH;
            view->link = menu->help_link;
            view->jump = menu->help_jump;
            view->jump_line = menu->help_jump_line;
            view->links = &menu->help_links;
            view->position = true;
            menu->help_jump = false;        // once, in this frame
            keys = md->link_count > 0 ? "left/right: part   up/down, PgUp/PgDn: scroll   Tab: links   Enter: follow   Backspace: back"
                                      : "left/right: part   up/down, PgUp/PgDn, Home/End: scroll   Esc: back";
            break;
        }
        default: break;
    }
    view->footer = menu->message[0] != '\0' ? menu->message : keys;
    view->footer_bold = menu->message[0] != '\0';
}


void menu_free(menu_t *menu)
{
    for (size_t i = 0; i < HELP_PARTS; i++) markdown_free(&menu->help[i]);
    worlds_free(&menu->files);
}
