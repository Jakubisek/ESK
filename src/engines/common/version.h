#ifndef VERSION_H
#define VERSION_H

#include <stdio.h>

/**
    @file
    What a build of the game is: its version (from git describe when it was built: the last tag,
    the commits since and the commit, "-dirty" if the tree had changes), and every version
    number its files and rules must match.
*/

/// the build's version, as git describe gave it ("unknown" outside a git checkout)
extern const char ESK_VERSION[];


/**
 * Prints the build's version and every number a world, a proof or a snapshot must match to
 * be loaded or replayed (the answer to --version).
 *
 * @param out where to print it
 * @param engine the engine's name ("esk_base")
 */
void version_print(FILE *out, const char *engine);

#endif // VERSION_H
