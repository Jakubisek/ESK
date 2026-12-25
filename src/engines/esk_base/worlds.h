#ifndef WORLDS_H
#define WORLDS_H

#include <stddef.h>

/**
    @file
    The world files the base game offers: every world save (.eskw) and text world (.txt) in the
    game's directory (the one its executable lies in), where new worlds are saved too. The game
    moves there when it starts (worlds_enter()), so its world files are named as they are in
    it; the rest of this file speaks of the current directory, which that makes it.
*/

/// the extension of a world save
constexpr char WORLD_EXTENSION[] = ".eskw";
/// the extension of a text world
constexpr char TEXT_EXTENSION[] = ".txt";

/// the extension of a proof file (an exported proof, see save.h)
constexpr char PROOF_EXTENSION[] = ".eskp";

/// the default world: loaded when the game starts without a world named, and the name a new
/// world is offered while there is no such file
constexpr char DEFAULT_WORLD_NAME[] = "world";

/**
    A list of file names, sorted.
*/
typedef struct {
    char **names;
    size_t count;
} world_list_t;


/**
 * Moves to the directory the executable lies in: found through /proc/self/exe (Linux), or
 * argv[0] if it holds a slash; otherwise (run from the PATH, without procfs) the current
 * directory stays. A file named on the command line (relative to the directory the game was
 * started in) is named again so it still names the same file there: by its name alone if it
 * lies in the game's directory, otherwise by its full path.
 *
 * @param argv0 argv[0]
 * @param file the file named on the command line, or nullptr
 * @param out receives it as named in the game's directory (if `file` is not nullptr)
 * @param size room in `out`
 * @return nullptr on success, otherwise why it failed (the current directory then stays, and
 *         `out` is the file as given)
 */
const char *worlds_enter(const char *argv0, const char *file, char *out, size_t size);


/**
 * Lists the world files of the current directory: names ending in .eskw or .txt, sorted.
 *
 * @param list the list to fill (its previous contents are freed)
 * @return true on success, false if the directory could not be read or memory ran out (the
 *         list is then empty)
 */
bool worlds_list(world_list_t *list);


/**
 * Whether a file exists in the current directory.
 *
 * @param name its name
 * @return true if it does
 */
bool worlds_exists(const char *name);


/**
 * Whether a name ends with an extension.
 *
 * @param name the name
 * @param extension the extension (".txt")
 * @return true if it does
 */
bool worlds_has_extension(const char *name, const char *extension);


/**
 * Releases a list, which is left empty.
 *
 * @param list the list
 */
void worlds_free(world_list_t *list);

#endif // WORLDS_H
