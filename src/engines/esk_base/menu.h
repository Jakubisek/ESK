#ifndef MENU_H
#define MENU_H

#include "engines/common/game.h"
#include "engines/esk_base/worlds.h"
#include "render/render.h"
#include "render/status.h"

/**
    @file
    The base game's menu (Esc): its screens, what keys do in them, and what they show. The world
    stands still while the menu is open. The menu only says what was chosen (menu_action_t);
    main.c does it, and tells the menu how it went (menu_message()).

    - The top: resume the world, new world, load world, export as text (a saved world only: a
      text world is saved as text anyway), help, quit (saving the world first).
    - New world: its name, its mode (with what the mode is under it), its background (empty
      or matter) and its border (on or off).
    - Load world: the world saves and text worlds of the current directory.
    - Help: what the keys do.

    TODO: the help is a temporary window, until the help is written (in two parts)
*/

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
    ACTION_QUIT,        ///< save the world and quit
} menu_action_t;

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
