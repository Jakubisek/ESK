#include "engines/common/version.h"
#include "automata/automata.h"
#include "engines/common/game.h"
#include "engines/common/save.h"

/*
    The version, then the rules a proof replays under, then the formats of the files: a world
    save and a proof load only if their numbers match these, and the snapshot (the world inside
    both) too.
*/
void version_print(FILE *out, const char *engine)
{
    fprintf(out, "%s %s\n", engine, ESK_VERSION);
    fprintf(out, "rules: automata v%u, game v%u\n", (unsigned)AUTOMATA_RULES, (unsigned)GAME_RULES);
    fprintf(out, "files: world save v%u, proof v%u, snapshot v%u\n", (unsigned)SAVE_VERSION, (unsigned)PROOF_VERSION,
            (unsigned)AUTOMATA_SNAPSHOT_VERSION);
}
