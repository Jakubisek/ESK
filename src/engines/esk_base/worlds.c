#define _POSIX_C_SOURCE 200809L     // opendir(), readdir(), strdup()

#include "engines/esk_base/worlds.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

bool worlds_has_extension(const char *name, const char *extension)
{
    size_t n = strlen(name), e = strlen(extension);
    return n > e && strcmp(name + n - e, extension) == 0;
}


static int compare_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}


bool worlds_list(world_list_t *list)
{
    worlds_free(list);
    DIR *dir = opendir(".");
    if (dir == nullptr) return false;
    size_t cap = 0;
    bool ok = true;
    for (struct dirent *entry = readdir(dir); entry != nullptr && ok; entry = readdir(dir)) {
        const char *name = entry->d_name;
        if (name[0] == '.' || !(worlds_has_extension(name, WORLD_EXTENSION) || worlds_has_extension(name, TEXT_EXTENSION))) {
            continue;
        }
        if (list->count == cap) {
            cap = cap ? 2 * cap : 16;
            char **grown = realloc(list->names, cap * sizeof *grown);
            if (grown == nullptr) {
                ok = false;
                break;
            }
            list->names = grown;
        }
        list->names[list->count] = strdup(name);
        ok = list->names[list->count] != nullptr;
        if (ok) list->count++;
    }
    closedir(dir);
    if (!ok) {
        worlds_free(list);
        return false;
    }
    if (list->count > 1) qsort(list->names, list->count, sizeof *list->names, compare_names);
    return true;
}


bool worlds_exists(const char *name)
{
    struct stat st;
    return stat(name, &st) == 0;
}


void worlds_free(world_list_t *list)
{
    for (size_t i = 0; i < list->count; i++) free(list->names[i]);
    free(list->names);
    *list = (world_list_t){ 0 };
}
