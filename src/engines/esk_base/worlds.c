#define _DEFAULT_SOURCE             // opendir(), readdir(), strdup(), readlink(), realpath()

#include "engines/esk_base/worlds.h"

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// cuts a path to its directory ("." for a bare name, "/" for a file in the root)
static void cut_to_directory(char *path)
{
    char *slash = strrchr(path, '/');
    if (slash == nullptr) strcpy(path, ".");
    else if (slash == path) path[1] = '\0';
    else *slash = '\0';
}


/*
    The file is made absolute before the move (from the directory the game started in), and
    shortened to its name after it if its directory turns out to be the game's (compared as
    real paths, so links and ".." do not matter).
*/
const char *worlds_enter(const char *argv0, const char *file, char *out, size_t size)
{
    if (file != nullptr) snprintf(out, size, "%s", file);
    char dir[PATH_MAX];
    ssize_t len = readlink("/proc/self/exe", dir, sizeof dir - 1);
    if (len > 0) {
        dir[len] = '\0';
    } else if (argv0 != nullptr && strchr(argv0, '/') != nullptr && strlen(argv0) < sizeof dir) {
        strcpy(dir, argv0);
    } else {
        return nullptr;     // run from the PATH, without procfs: the current directory it is
    }
    cut_to_directory(dir);

    char absolute[PATH_MAX];
    if (file != nullptr) {
        char cwd[PATH_MAX];
        if (file[0] == '/') snprintf(absolute, sizeof absolute, "%s", file);
        else if (getcwd(cwd, sizeof cwd) == nullptr) return "the current directory could not be found";
        else if (snprintf(absolute, sizeof absolute, "%s/%s", cwd, file) >= (int)sizeof absolute) return "the path is too long";
    }
    if (chdir(dir) != 0) return "the game's directory could not be entered";
    if (file == nullptr) return nullptr;

    char file_dir[PATH_MAX], real_file_dir[PATH_MAX], real_dir[PATH_MAX];
    snprintf(file_dir, sizeof file_dir, "%s", absolute);
    cut_to_directory(file_dir);
    bool here = realpath(file_dir, real_file_dir) != nullptr && realpath(".", real_dir) != nullptr
                && strcmp(real_file_dir, real_dir) == 0;
    const char *name = strrchr(absolute, '/') + 1;      // absolute: it has a slash
    snprintf(out, size, "%s", here ? name : absolute);
    return nullptr;
}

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
