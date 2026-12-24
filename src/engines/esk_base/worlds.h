#ifndef WORLDS_H
#define WORLDS_H

#include <stddef.h>

/**
    @file
    The world files the base game offers: every world save (.esk) and text world (.txt) in the
    current directory, where new worlds are saved too.
*/

/// the extension of a world save
constexpr char WORLD_EXTENSION[] = ".esk";
/// the extension of a text world
constexpr char TEXT_EXTENSION[] = ".txt";

/**
    A list of file names, sorted.
*/
typedef struct {
    char **names;
    size_t count;
} world_list_t;


/**
 * Lists the world files of the current directory: names ending in .esk or .txt, sorted.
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
