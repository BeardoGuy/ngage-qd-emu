/* N-GAGE-QD-emu: per-executable data directory selection. */
#include "datadir.h"

#include <SDL3/SDL.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static char *g_data_dir;

static int ensure_directory(const char *dir)
{
    SDL_PathInfo pi;
    if (SDL_GetPathInfo(dir, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY) {
        return 1;
    }
    if (!SDL_CreateDirectory(dir)) {
        fprintf(stderr, "cannot create data directory %s: %s (use --data-dir DIR or NGAGE_DATA_DIR)\n", dir, SDL_GetError());
        return 0;
    }
    return 1;
}

static int adopt_directory(char *dir)
{
    if (!dir) {
        return 0;
    }
    if (!ensure_directory(dir)) {
        SDL_free(dir);
        return 0;
    }
    SDL_free(g_data_dir);
    g_data_dir = dir;
    return 1;
}

static int is_absolute_path(const char *path)
{
#ifdef _WIN32
    if (path[0] == '/' || path[0] == '\\') {
        return 1;
    }
    return isalpha((unsigned char)path[0]) && path[1] == ':';
#else
    return path[0] == '/';
#endif
}

int ng_data_dir_set(const char *path)
{
    char *dir = NULL;
    size_t len;

    if (!path || !*path) {
        fprintf(stderr, "--data-dir needs a directory\n");
        return 0;
    }
    if (!is_absolute_path(path)) {
        char *cwd = SDL_GetCurrentDirectory();
        size_t cwd_len;
        if (!cwd) {
            fprintf(stderr, "cannot resolve data directory %s: %s\n", path, SDL_GetError());
            return 0;
        }
        cwd_len = strlen(cwd);
        while (cwd_len > 1 && (cwd[cwd_len - 1] == '/' || cwd[cwd_len - 1] == '\\')) {
            cwd[--cwd_len] = 0;
        }
        if (SDL_asprintf(&dir, "%s/%s", cwd, path) < 0) {
            dir = NULL;
        }
        SDL_free(cwd);
    } else {
        dir = SDL_strdup(path);
    }
    if (!dir) {
        fprintf(stderr, "cannot resolve data directory %s: %s\n", path, SDL_GetError());
        return 0;
    }
    len = strlen(dir);
    if (len && dir[len - 1] != '/' && dir[len - 1] != '\\') {
        char *grown = (char *)SDL_realloc(dir, len + 2);
        if (!grown) {
            SDL_free(dir);
            fprintf(stderr, "out of memory for data directory\n");
            return 0;
        }
        dir = grown;
        dir[len++] = '/';
        dir[len] = 0;
    }
    return adopt_directory(dir);
}

static int resolve_default(void)
{
    const char *env = SDL_getenv("NGAGE_DATA_DIR");
    const char *base;
    char *dir = NULL;

    if (env && *env) {
        return ng_data_dir_set(env);
    }
    base = SDL_GetBasePath();
    if (!base) {
        fprintf(stderr, "cannot determine the executable directory: %s\n", SDL_GetError());
        return 0;
    }
    if (SDL_asprintf(&dir, "%sdata/", base) < 0 || !dir) {
        fprintf(stderr, "out of memory for data directory\n");
        return 0;
    }
    return adopt_directory(dir);
}

const char *ng_data_dir(void)
{
    if (!g_data_dir && !resolve_default()) {
        return NULL;
    }
    return g_data_dir;
}

int ng_data_dir_parse_args(int *argc, char **argv)
{
    const char *override = NULL;
    int i, w = 1;

    for (i = 1; i < *argc; i++) {
        if (!strcmp(argv[i], "--data-dir")) {
            if (i + 1 >= *argc) {
                fprintf(stderr, "--data-dir needs a directory\n");
                return 0;
            }
            override = argv[++i];
        } else if (!strncmp(argv[i], "--data-dir=", 11)) {
            override = argv[i] + 11;
            if (!*override) {
                fprintf(stderr, "--data-dir needs a directory\n");
                return 0;
            }
        } else {
            argv[w++] = argv[i];
        }
    }
    *argc = w;
    if (override) {
        return ng_data_dir_set(override);
    }
    return 1;
}
