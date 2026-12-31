#ifndef MENU_H
#define MENU_H

#include "engines/common/game.h"
#include "engines/esk_base/worlds.h"
#include "render/markdown.h"
#include "render/render.h"
#include "render/status.h"

/**
    @file
    The base game's menu (Esc): its screens, what keys do in them, and what they show. The world
    stands still while the menu is open. The menu only says what was chosen (menu_action_t);
    main.c does it, and tells the menu how it went (menu_message()).

    - The top: continue (back to the world), rewind it, upgrades (with an economy), new world,
      load world, export as text (not for a text world: its text file is the one export would
      write),
      export proof, help, save and quit (as Ctrl+C; "quit esk" without a world).
    - Upgrades: each with the price of its next level and what it does; Enter buys.
    - New world: its name (offered as the default world's, while there is no such file), its
      mode (with what the mode is under it), its size (small, normal, large: see
      WORLD_BITS_NORMAL), its background (empty or matter) and its border (on or off).
    - Load world: the world saves and text worlds of the game's directory (next to its
      executable, see worlds.h). A text world is never saved over: its first save makes a
      world save beside it.
    - Help: three parts, which left and right switch: how to play (docs/controls.md), the
      basics of the rules (docs/basics.md) and the rules in every detail (docs/rules.md).
    - A confirmation (menu_confirm()): a choice the player is asked about, opened by main.c
      over the menu or straight from the world.
*/

/// the parts of the help, and how wide its box is (it gets less on a narrow terminal)
constexpr size_t HELP_PARTS = 3;
constexpr int HELP_WIDTH = 100;
/// how many links back Backspace can go in the help
constexpr size_t HELP_HISTORY = 64;

/**
    A place in the help to go back to: a part, how far down it was, and the link marked there.
*/
typedef struct {
    size_t part;
    size_t top;
    uint16_t link;
} help_place_t;

/// the longest name of a new world
constexpr size_t MENU_NAME_MAX = 32;

/**
    The menu's screens.
*/
typedef enum {
    MENU_CLOSED,
    MENU_TOP,
    MENU_NEW,
    MENU_LOAD,
    MENU_HELP,
    MENU_CONFIRM,
    MENU_UPGRADES,
    MENU_GOAL,
} menu_screen_t;

/**
    What the player chose, for main.c to do.
*/
typedef enum {
    ACTION_NONE,
    ACTION_RESUME,      ///< back to the world
    ACTION_NEW,         ///< create the new world (menu_t.name, .settings)
    ACTION_LOAD,        ///< load the chosen file (menu_chosen_file())
    ACTION_EXPORT,      ///< write the world as text
    ACTION_EXPORT_PROOF,    ///< write the world's proof to a proof file
    ACTION_QUIT,        ///< save the world and quit
    ACTION_REWIND,      ///< rewind the world (seek back through its proof)
    ACTION_SWITCH,      ///< confirmed: jump to the end of the proof rewound from (Ctrl+R)
    ACTION_SAVE_ANYWAY, ///< confirmed: save, though it drops much of the saved proof
    ACTION_SAVE_AS,     ///< confirmed: leave a text world by saving it as a world save
    ACTION_DISCARD,     ///< confirmed: leave a text world, its changes discarded
    ACTION_BUY,         ///< buy the chosen upgrade (menu_chosen_upgrade())
} menu_action_t;

/**
    A confirmation: the question (the subtitle), the choice that does it, with what it does
    under it, and the choice that does not (which may do something else). Esc always goes back.
*/
typedef struct {
    const char *title;
    const char *question;
    const char *yes;
    const char *details;        ///< under the yes, or nullptr
    const char *no;             ///< nullptr: no second choice (a message to acknowledge)
    menu_action_t action;       ///< what the yes returns
    menu_action_t no_action;    ///< what the no returns (ACTION_NONE: only back)
} confirm_t;

/**
    What the menu needs to know about the session.
*/
typedef struct {
    bool loaded;                ///< a world is loaded
    bool text_world;            ///< it is a text world
    const char *file;           ///< its file, if loaded
    const game_t *game;         ///< it, if loaded
} menu_session_t;

/**
    The menu.
*/
typedef struct {
    menu_screen_t screen;
    size_t selected;
    size_t top_selected;            ///< the top screen's selected row, kept while another screen is open
    size_t top;                     ///< the first row shown of a long list
    char name[MENU_NAME_MAX + 1];   ///< the new world's name
    size_t name_len;
    new_world_t settings;           ///< the new world's settings
    world_list_t files;             ///< the files to load
    char message[512];              ///< a message in place of the footer, until the next key
    size_t help_part;               ///< the part of the help shown
    markdown_t help[HELP_PARTS];    ///< each part's lines, once laid out
    uint16_t help_link;             ///< the marked link of the part shown (0: none)
    bool help_jump;                 ///< the next frame scrolls to help_jump_line
    size_t help_jump_line;
    menu_links_t help_links;        ///< the links the last frame showed
    help_place_t help_back[HELP_HISTORY];   ///< where links were followed from, the last one last
    size_t help_back_count;
    confirm_t confirm;              ///< the confirmation, while it is open
    menu_screen_t confirm_from;     ///< the screen it was opened over (MENU_CLOSED: the world)
    char goal_proof[300];           ///< the goal screen's proof: its file, or that it is not saved
    char goal_note[300];            ///< what the goal screen says about the proof
} menu_t;


/**
 * Opens the menu at its top.
 *
 * @param menu the menu
 */
void menu_open(menu_t *menu);


/**
 * A key in the menu.
 *
 * @param menu the menu (open)
 * @param key the key
 * @param session the session
 * @return what was chosen, if anything
 */
menu_action_t menu_key(menu_t *menu, int key, const menu_session_t *session);


/**
 * The file chosen to load (after ACTION_LOAD).
 *
 * @param menu the menu
 * @return its name
 */
const char *menu_chosen_file(const menu_t *menu);


/**
 * Opens the menu at the new world screen (as the game does when it starts without its
 * default world).
 *
 * @param menu the menu
 */
void menu_open_new(menu_t *menu);


/**
 * Opens a confirmation, over the menu or straight from the world (when it is closed). Its yes
 * returns its action (and the confirmation closes, back to where it was opened); its no and
 * Esc only close it. The texts must stay valid while it is open.
 *
 * @param menu the menu
 * @param confirm the confirmation
 */
void menu_confirm(menu_t *menu, const confirm_t *confirm);


/**
 * Opens the goal screen over the world: the numbers of the game, its proof, and one choice, to
 * continue playing (as Esc does).
 *
 * @param menu the menu
 * @param proof the proof's file, or why there is none, shown at the right (copied)
 * @param note what is said about the proof, under it (copied)
 */
void menu_goal(menu_t *menu, const char *proof, const char *note);


/**
 * The upgrade chosen to buy (after ACTION_BUY).
 *
 * @param menu the menu
 * @return the upgrade
 */
upgrade_t menu_chosen_upgrade(const menu_t *menu);


/**
 * Shows a message in place of the footer (how an action went), until the next key.
 *
 * @param menu the menu
 * @param message the message
 */
void menu_message(menu_t *menu, const char *message);


/**
 * What the menu shows, for a frame.
 *
 * @param menu the menu (open)
 * @param session the session
 * @param view receives the view
 * @param rows room for its rows
 * @param room how many rows fit (a longer list of files is cut there)
 * @param text room for the text it needs (the subtitle, the values, the help)
 */
void menu_view(menu_t *menu, const menu_session_t *session, menu_view_t *view, menu_row_t *rows, size_t room, status_t *text);


/**
 * Releases what the menu holds.
 *
 * @param menu the menu
 */
void menu_free(menu_t *menu);

#endif // MENU_H
