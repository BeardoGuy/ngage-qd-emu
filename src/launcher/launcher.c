/* N-GAGE-QD-emu launcher: a small dark-themed GUI front end that starts the
 * existing emulator executable with the selected options and memory card. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "datadir.h"
#include "keymapper.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIN_W 540
#define WIN_H 490

enum
{
    CTRL_FULLSCREEN = 0,
    CTRL_LCD_ONLY,
    CTRL_LCD_FIT,
    CTRL_DEBUG_WINDOW,
    CTRL_NO_SIM,
    CTRL_SYNC_TIME,
    CTRL_KEYMAP,
    CTRL_FILTER_PREV,
    CTRL_FILTER_CYCLE,
    CTRL_FILTER_NEXT,
    CTRL_SCALE_MINUS,
    CTRL_SCALE_PLUS,
    CTRL_CARD_NONE,
    CTRL_CARD_FOLDER,
    CTRL_CARD_AARUF,
    CTRL_CARD_BROWSE,
    CTRL_CARD_WRITABLE,
    CTRL_ROM_FOLDER,
    CTRL_ROM_FILES,
    CTRL_LAUNCH,
    CTRL_QUIT,
    CTRL_COUNT
};

enum
{
    CARD_NONE = 0,
    CARD_FOLDER = 1,
    CARD_AARUF = 2
};

typedef struct Launcher
{
    int fullscreen;
    int lcd_only;
    int lcd_fit;
    int debug_window;
    int no_sim;
    int sync_time;
    int filter;
    int scale;
    int card_mode;
    int writable;
    char card_path[1024];
    char emu_path[1024];
    char base_dir[1024];
    char error[256];
    int hover;
    int rom_installed;
} Launcher;

typedef struct PathDialog
{
    SDL_AtomicInt done;
    char **paths;
    int count;
    char error[256];
} PathDialog;

typedef struct UiRect
{
    SDL_FRect r;
    int id;
} UiRect;

static const char *const k_button_launch = "Launch N-GAGE-QD-emu";
static const char *const k_filter_names[] = {
    "nearest", "linear", "dot_mobile", "dotpsp_color_mobile", "lcd_grid", "grayscale"
};
static const char *const k_filter_labels[] = {
    "Nearest (off)", "Linear", "Dot (mobile)", "Dot PSP Color", "LCD grid", "Grayscale"
};
#define FILTER_COUNT ((int)(sizeof k_filter_names / sizeof k_filter_names[0]))

/* Scaling filters only become visible once the 176x208 LCD is upscaled. */
static int filter_needs_upscale(int filter)
{
    return filter == 1 || filter == 2 || filter == 3 || filter == 4;
}

static void set_error(Launcher *l, const char *fmt, const char *a, const char *b)
{
    if (b) {
        SDL_snprintf(l->error, sizeof l->error, fmt, a, b);
    } else if (a) {
        SDL_snprintf(l->error, sizeof l->error, fmt, a);
    } else {
        SDL_strlcpy(l->error, fmt, sizeof l->error);
    }
}

static void clear_error(Launcher *l)
{
    l->error[0] = 0;
}

static int file_exists(const char *path)
{
    SDL_PathInfo pi;
    return path && SDL_GetPathInfo(path, &pi) && pi.type == SDL_PATHTYPE_FILE;
}

static int dir_exists(const char *path)
{
    SDL_PathInfo pi;
    return path && SDL_GetPathInfo(path, &pi) && pi.type == SDL_PATHTYPE_DIRECTORY;
}

/* Same rule as the emulator's load_installed_flash(): a full 24 MiB
 * FLASH.BIN from the firmware installer, or a SYM.ROM dump when no
 * (or no damaged) FLASH.BIN is present. */
#define ROM_FLASH_SIZE (24u * 1024u * 1024u)
static int firmware_installed(void)
{
    const char *dir = ng_data_dir();
    char path[1024];
    SDL_PathInfo pi;
    int ok = 0;
    if (!dir) {
        return 0;
    }
    SDL_snprintf(path, sizeof path, "%sFLASH.BIN", dir);
    if (SDL_GetPathInfo(path, &pi) && pi.type == SDL_PATHTYPE_FILE) {
        ok = (pi.size == ROM_FLASH_SIZE);
    } else {
        SDL_snprintf(path, sizeof path, "%sSYM.ROM", dir);
        if (SDL_GetPathInfo(path, &pi) && pi.type == SDL_PATHTYPE_FILE) {
            ok = 1;
        }
    }
    return ok;
}

static void find_emulator(Launcher *l)
{
    const char *base = SDL_GetBasePath();
    const char *names[] = {
#ifdef _WIN32
        "N-GAGE-QD-emu.exe",
#else
        "N-GAGE-QD-emu",
#endif
        "N-GAGE-QD-emu.exe",
        "N-GAGE-QD-emu",
    };
    size_t i;

    l->emu_path[0] = 0;
    l->base_dir[0] = 0;
    if (base) {
        SDL_strlcpy(l->base_dir, base, sizeof l->base_dir);
        for (i = 0; i < SDL_arraysize(names); i++) {
            SDL_snprintf(l->emu_path, sizeof l->emu_path, "%s%s", base, names[i]);
            if (file_exists(l->emu_path)) {
                return;
            }
        }
    }
    /* Fallback: current directory and its build/ subdirectory. */
    for (i = 0; i < SDL_arraysize(names); i++) {
        SDL_snprintf(l->emu_path, sizeof l->emu_path, "%s", names[i]);
        if (file_exists(l->emu_path)) {
            return;
        }
        SDL_snprintf(l->emu_path, sizeof l->emu_path, "build/%s", names[i]);
        if (file_exists(l->emu_path)) {
            return;
        }
    }
    l->emu_path[0] = 0;
    set_error(l, "N-GAGE-QD-emu executable not found next to launcher", NULL, NULL);
}

static void config_file_path(char *out, size_t cap)
{
    const char *dir = ng_data_dir();
    out[0] = 0;
    if (dir) {
        SDL_snprintf(out, cap, "%slauncher.cfg", dir);
    }
}

static void load_config(Launcher *l)
{
    char cfg[1024], *data;
    size_t size = 0;
    int found = 0;
    char *line, *next;

    config_file_path(cfg, sizeof cfg);
    if (!cfg[0] || !(data = (char *)SDL_LoadFile(cfg, &size))) {
        return;
    }
    {
        char *copy = (char *)SDL_malloc(size + 1);
        if (!copy) {
            SDL_free(data);
            return;
        }
        memcpy(copy, data, size);
        copy[size] = 0;
        SDL_free(data);
        data = copy;
    }
    line = data;
    while (line && *line) {
        next = strchr(line, '\n');
        if (next) {
            *next++ = 0;
        }
        {
            size_t n = strlen(line);
            while (n && (line[n - 1] == '\r' || line[n - 1] == ' ')) {
                line[--n] = 0;
            }
        }
        if (!strncmp(line, "fullscreen=", 11)) {
            l->fullscreen = atoi(line + 11) != 0;
            found = 1;
        } else if (!strncmp(line, "lcd_only=", 9)) {
            l->lcd_only = atoi(line + 9) != 0;
            found = 1;
        } else if (!strncmp(line, "lcd_fit=", 8)) {
            l->lcd_fit = atoi(line + 8) != 0;
            found = 1;
        } else if (!strncmp(line, "debug_window=", 13)) {
            l->debug_window = atoi(line + 13) != 0;
            found = 1;
        } else if (!strncmp(line, "no_sim=", 7)) {
            l->no_sim = atoi(line + 7) != 0;
            found = 1;
        } else if (!strncmp(line, "sync_time=", 10)) {
            l->sync_time = atoi(line + 10) != 0;
            found = 1;
        } else if (!strncmp(line, "filter=", 7)) {
            int k;
            for (k = 0; k < FILTER_COUNT; k++) {
                if (!strcmp(line + 7, k_filter_names[k])) {
                    l->filter = k;
                    found = 1;
                    break;
                }
            }
        } else if (!strncmp(line, "scale=", 6)) {
            l->scale = atoi(line + 6);
            found = 1;
        } else if (!strncmp(line, "card_mode=", 10)) {
            l->card_mode = atoi(line + 10);
            found = 1;
        } else if (!strncmp(line, "writable=", 9)) {
            l->writable = atoi(line + 9) != 0;
            found = 1;
        } else if (!strncmp(line, "card_path=", 10)) {
            SDL_strlcpy(l->card_path, line + 10, sizeof l->card_path);
            found = 1;
        }
        line = next;
    }
    SDL_free(data);
    (void)found;
    if (l->scale < 1 || l->scale > 4) {
        l->scale = 1;
    }
    if (l->filter < 0 || l->filter >= FILTER_COUNT) {
        l->filter = 0;
    }
    if (l->card_mode < CARD_NONE || l->card_mode > CARD_AARUF) {
        l->card_mode = CARD_NONE;
    }
    if (l->lcd_only && l->lcd_fit) {
        l->lcd_fit = 0;
    }
}

static void save_config(const Launcher *l)
{
    char cfg[1024], text[2300];
    SDL_IOStream *io;
    size_t len;

    config_file_path(cfg, sizeof cfg);
    if (!cfg[0]) {
        return;
    }
    len = (size_t)SDL_snprintf(text, sizeof text,
                               "fullscreen=%d\nlcd_only=%d\nlcd_fit=%d\ndebug_window=%d\n"
                               "no_sim=%d\nsync_time=%d\nfilter=%s\nscale=%d\ncard_mode=%d\nwritable=%d\ncard_path=%s\n",
                               l->fullscreen, l->lcd_only, l->lcd_fit, l->debug_window, l->no_sim, l->sync_time,
                               k_filter_names[l->filter], l->scale, l->card_mode, l->writable,
                               l->card_path);
    if (len >= sizeof text) {
        return;
    }
    io = SDL_IOFromFile(cfg, "wb");
    if (io) {
        SDL_WriteIO(io, text, len);
        SDL_CloseIO(io);
    }
}

static void normalize_path(const char *in, char *out, size_t cap)
{
#ifdef _WIN32
    if (GetFullPathNameA(in, (DWORD)cap, out, NULL)) {
        return;
    }
#endif
    SDL_strlcpy(out, in, cap);
}

static void guess_default_card(Launcher *l)
{
    char path[1024], full[1024];
    const char *candidates[3];

    if (l->card_path[0]) {
        return;
    }
    candidates[0] = "../../work/ngage-app";
    candidates[1] = "../work/ngage-app";
    candidates[2] = "work/ngage-app";
    {
        int i;
        for (i = 0; i < 3; i++) {
            if (l->base_dir[0] && i < 2) {
                SDL_snprintf(path, sizeof path, "%s%s", l->base_dir, candidates[i]);
            } else {
                SDL_strlcpy(path, candidates[i], sizeof path);
            }
            if (dir_exists(path)) {
                normalize_path(path, full, sizeof full);
                SDL_strlcpy(l->card_path, full, sizeof l->card_path);
                l->card_mode = CARD_FOLDER;
                return;
            }
        }
    }
}

static void dark_native_dialog(int on)
{
#ifdef _WIN32
    HMODULE uxtheme = LoadLibraryA("uxtheme.dll");
    if (uxtheme) {
        typedef int(WINAPI * SetPreferredAppModeFn)(int);
        SetPreferredAppModeFn fn = (SetPreferredAppModeFn)(void *)GetProcAddress(uxtheme, MAKEINTRESOURCEA(135));
        if (fn) {
            fn(on ? 2 : 1);
        }
        FreeLibrary(uxtheme);
    }
#else
    (void)on;
#endif
}

static void SDLCALL path_selected(void *userdata, const char *const *files, int filter)
{
    PathDialog *dialog = (PathDialog *)userdata;
    (void)filter;
    if (!files) {
        const char *error = SDL_GetError();
        SDL_strlcpy(dialog->error, *error ? error : "the file dialog failed", sizeof dialog->error);
    } else if (files[0]) {
        int n = 0, i;
        while (files[n]) {
            n++;
        }
        dialog->paths = (char **)SDL_calloc((size_t)n, sizeof(char *));
        if (!dialog->paths) {
            SDL_strlcpy(dialog->error, "out of memory", sizeof dialog->error);
        } else {
            for (i = 0; i < n; i++) {
                dialog->paths[i] = SDL_strdup(files[i]);
                if (!dialog->paths[i]) {
                    SDL_strlcpy(dialog->error, "out of memory", sizeof dialog->error);
                    break;
                }
                dialog->count++;
            }
        }
    }
    SDL_SetAtomicInt(&dialog->done, 1);
}

static void free_path_dialog(PathDialog *dialog)
{
    int i;
    for (i = 0; i < dialog->count; i++) {
        SDL_free(dialog->paths[i]);
    }
    SDL_free(dialog->paths);
    dialog->paths = NULL;
    dialog->count = 0;
}

static void run_path_dialog(SDL_Window *win, int folder, int allow_many,
                            const SDL_DialogFileFilter *filters, int nfilters,
                            PathDialog *dialog, char *error, size_t errorlen)
{
    *dialog = (PathDialog){ 0 };
    error[0] = 0;
    dark_native_dialog(1);
    if (folder) {
        SDL_ShowOpenFolderDialog(path_selected, dialog, win, NULL, false);
    } else {
        SDL_ShowOpenFileDialog(path_selected, dialog, win, filters, nfilters, NULL, allow_many);
    }
    while (!SDL_GetAtomicInt(&dialog->done)) {
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    dark_native_dialog(0);
    if (dialog->error[0]) {
        SDL_strlcpy(error, dialog->error, errorlen);
    }
}

static char *choose_card_path(SDL_Window *win, int folder, char *error, size_t errorlen)
{
    static const SDL_DialogFileFilter filters[] = {
        { "AaruFormat image", "aaruf;aaru" },
        { "All files", "*" },
    };
    PathDialog dialog;
    char *result = NULL;
    run_path_dialog(win, folder, 0, filters, 2, &dialog, error, errorlen);
    if (dialog.count > 0) {
        result = SDL_strdup(dialog.paths[0]);
        if (!result) {
            SDL_strlcpy(error, "out of memory", errorlen);
        }
    }
    free_path_dialog(&dialog);
    return result;
}

static void draw_text(SDL_Renderer *ren, float x, float y, int scale, const char *text)
{
    if (scale <= 1) {
        SDL_RenderDebugText(ren, x, y, text);
    } else {
        SDL_SetRenderScale(ren, (float)scale, (float)scale);
        SDL_RenderDebugText(ren, x / (float)scale, y / (float)scale, text);
        SDL_SetRenderScale(ren, 1.0f, 1.0f);
    }
}

static void fill_rect(SDL_Renderer *ren, float x, float y, float w, float h, Uint8 r, Uint8 g, Uint8 b)
{
    SDL_FRect rc = { x, y, w, h };
    SDL_SetRenderDrawColor(ren, r, g, b, 255);
    SDL_RenderFillRect(ren, &rc);
}

static void frame_rect(SDL_Renderer *ren, float x, float y, float w, float h, Uint8 r, Uint8 g, Uint8 b)
{
    SDL_FRect rc = { x, y, w, h };
    SDL_SetRenderDrawColor(ren, r, g, b, 255);
    SDL_RenderRect(ren, &rc);
}

static int build_layout(UiRect *rects)
{
    int n = 0;
#define ADD_RECT(ctrl, cx, cy, cw, ch) \
    do {                               \
        rects[n].id = (ctrl);          \
        rects[n].r.x = (cx);           \
        rects[n].r.y = (cy);           \
        rects[n].r.w = (cw);           \
        rects[n].r.h = (ch);           \
        n++;                           \
    } while (0)
    ADD_RECT(CTRL_FULLSCREEN, 20, 82, 236, 24);
    ADD_RECT(CTRL_LCD_ONLY, 20, 108, 372, 24);
    ADD_RECT(CTRL_LCD_FIT, 20, 134, 456, 24);
    ADD_RECT(CTRL_DEBUG_WINDOW, 276, 156, 244, 32);
    ADD_RECT(CTRL_NO_SIM, 276, 80, 244, 28);
    ADD_RECT(CTRL_SYNC_TIME, 296, 52, 230, 24);
    ADD_RECT(CTRL_KEYMAP, 390, 10, 138, 28);
    ADD_RECT(CTRL_FILTER_PREV, 126, 189, 26, 26);
    ADD_RECT(CTRL_FILTER_CYCLE, 158, 188, 244, 28);
    ADD_RECT(CTRL_FILTER_NEXT, 408, 189, 26, 26);
    ADD_RECT(CTRL_SCALE_MINUS, 128, 160, 24, 24);
    ADD_RECT(CTRL_SCALE_PLUS, 214, 160, 24, 24);
    ADD_RECT(CTRL_CARD_NONE, 20, 272, 104, 24);
    ADD_RECT(CTRL_CARD_FOLDER, 132, 272, 132, 24);
    ADD_RECT(CTRL_CARD_AARUF, 276, 272, 228, 24);
    ADD_RECT(CTRL_CARD_BROWSE, 394, 302, 118, 24);
    ADD_RECT(CTRL_CARD_WRITABLE, 20, 330, 390, 22);
    ADD_RECT(CTRL_ROM_FOLDER, 192, 396, 172, 28);
    ADD_RECT(CTRL_ROM_FILES, 372, 396, 156, 28);
    ADD_RECT(CTRL_LAUNCH, 12, 438, 392, 40);
    ADD_RECT(CTRL_QUIT, 414, 438, 114, 40);
#undef ADD_RECT
    return n;
}

static int hit_control(const UiRect *rects, int n, float x, float y)
{
    int i;
    for (i = 0; i < n; i++) {
        if (x >= rects[i].r.x && x < rects[i].r.x + rects[i].r.w &&
            y >= rects[i].r.y && y < rects[i].r.y + rects[i].r.h) {
            return rects[i].id;
        }
    }
    return -1;
}

static void draw_check(SDL_Renderer *ren, float x, float y, int size, int checked, int hovered)
{
    fill_rect(ren, x, y, (float)size, (float)size, 45, 50, 60);
    if (checked) {
        fill_rect(ren, x + 3, y + 3, (float)size - 6, (float)size - 6, 37, 99, 235);
        frame_rect(ren, x, y, (float)size, (float)size, 147, 197, 253);
    } else {
        frame_rect(ren, x, y, (float)size, (float)size,
                   hovered ? 147 : 100, hovered ? 197 : 110, hovered ? 253 : 125);
    }
}

static void draw_launcher(SDL_Renderer *ren, const Launcher *l, const UiRect *rects, int nrects)
{
    char path_text[80], subtitle[256];
    int i, hover = l->hover;

    SDL_SetRenderDrawColor(ren, 16, 18, 23, 255);
    SDL_RenderClear(ren);

    /* Header */
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 16, 12, 2, "N-GAGE-QD-emu Launcher");
    if (l->error[0]) {
        SDL_SetRenderDrawColor(ren, 248, 113, 113, 255);
        SDL_strlcpy(subtitle, l->error, sizeof subtitle);
        if (strlen(subtitle) > 61) {
            memcpy(subtitle + 58, "...", 4);
        }
    } else {
        SDL_SetRenderDrawColor(ren, 148, 163, 184, 255);
        SDL_strlcpy(subtitle, "Nokia N-Gage QD (RH-29) emulator launcher", sizeof subtitle);
    }
    draw_text(ren, 16, 34, 1, subtitle);

    /* Keymapper button in the header */
    fill_rect(ren, 390, 10, 138, 28, hover == CTRL_KEYMAP ? 37 : 45,
              hover == CTRL_KEYMAP ? 99 : 50, hover == CTRL_KEYMAP ? 235 : 60);
    frame_rect(ren, 390, 10, 138, 28, hover == CTRL_KEYMAP ? 147 : 86,
               hover == CTRL_KEYMAP ? 197 : 96, hover == CTRL_KEYMAP ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 411, 16, 2, "Keymap");

    /* Display panel */
    fill_rect(ren, 10, 50, 520, 180, 70, 79, 94);
    fill_rect(ren, 11, 51, 518, 178, 30, 33, 40);
    fill_rect(ren, 11, 51, 518, 22, 38, 43, 52);
    fill_rect(ren, 11, 72, 518, 1, 59, 130, 246);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 24, 56, 2, "Display");
    draw_check(ren, 300, 56, 16, l->sync_time, hover == CTRL_SYNC_TIME);
    SDL_SetRenderDrawColor(ren, 226, 232, 240, 255);
    draw_text(ren, 324, 56, 2, "Sync PC time");

    draw_check(ren, 24, 84, 16, l->fullscreen, hover == CTRL_FULLSCREEN);
    SDL_SetRenderDrawColor(ren, 226, 232, 240, 255);
    draw_text(ren, 48, 84, 2, "Fullscreen");

    draw_check(ren, 280, 84, 16, l->no_sim, hover == CTRL_NO_SIM);
    SDL_SetRenderDrawColor(ren, 226, 232, 240, 255);
    draw_text(ren, 304, 84, 2, "No SIM card");

    draw_check(ren, 24, 110, 16, l->lcd_only, hover == CTRL_LCD_ONLY);
    draw_text(ren, 48, 110, 2, "LCD only (no bezel)");

    draw_check(ren, 24, 136, 16, l->lcd_fit, hover == CTRL_LCD_FIT);
    draw_text(ren, 48, 136, 2, "LCD fit (stretch to fill)");

    draw_check(ren, 280, 160, 16, l->debug_window, hover == CTRL_DEBUG_WINDOW);
    SDL_SetRenderDrawColor(ren, 226, 232, 240, 255);
    draw_text(ren, 304, 164, 2, "Debug window");

    SDL_SetRenderDrawColor(ren, 203, 213, 225, 255);
    draw_text(ren, 24, 164, 2, "Scale");
    fill_rect(ren, 128, 160, 24, 24, hover == CTRL_SCALE_MINUS ? 37 : 45,
              hover == CTRL_SCALE_MINUS ? 99 : 50, hover == CTRL_SCALE_MINUS ? 235 : 60);
    frame_rect(ren, 128, 160, 24, 24, hover == CTRL_SCALE_MINUS ? 147 : 86,
               hover == CTRL_SCALE_MINUS ? 197 : 96, hover == CTRL_SCALE_MINUS ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 136, 164, 2, "-");
    {
        char scale_text[8];
        SDL_snprintf(scale_text, sizeof scale_text, "%dx", l->scale);
        draw_text(ren, 174, 164, 2, scale_text);
    }
    fill_rect(ren, 214, 160, 24, 24, hover == CTRL_SCALE_PLUS ? 37 : 45,
              hover == CTRL_SCALE_PLUS ? 99 : 50, hover == CTRL_SCALE_PLUS ? 235 : 60);
    frame_rect(ren, 214, 160, 24, 24, hover == CTRL_SCALE_PLUS ? 147 : 86,
               hover == CTRL_SCALE_PLUS ? 197 : 96, hover == CTRL_SCALE_PLUS ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 222, 164, 2, "+");

    SDL_SetRenderDrawColor(ren, 203, 213, 225, 255);
    draw_text(ren, 24, 192, 2, "Filter");
    fill_rect(ren, 126, 189, 26, 26, hover == CTRL_FILTER_PREV ? 37 : 45,
              hover == CTRL_FILTER_PREV ? 99 : 50, hover == CTRL_FILTER_PREV ? 235 : 60);
    frame_rect(ren, 126, 189, 26, 26, hover == CTRL_FILTER_PREV ? 147 : 86,
               hover == CTRL_FILTER_PREV ? 197 : 96, hover == CTRL_FILTER_PREV ? 253 : 112);
    fill_rect(ren, 158, 188, 244, 28, hover == CTRL_FILTER_CYCLE ? 37 : 45,
              hover == CTRL_FILTER_CYCLE ? 99 : 50, hover == CTRL_FILTER_CYCLE ? 235 : 60);
    frame_rect(ren, 158, 188, 244, 28, hover == CTRL_FILTER_CYCLE ? 147 : 86,
               hover == CTRL_FILTER_CYCLE ? 197 : 96, hover == CTRL_FILTER_CYCLE ? 253 : 112);
    fill_rect(ren, 408, 189, 26, 26, hover == CTRL_FILTER_NEXT ? 37 : 45,
              hover == CTRL_FILTER_NEXT ? 99 : 50, hover == CTRL_FILTER_NEXT ? 235 : 60);
    frame_rect(ren, 408, 189, 26, 26, hover == CTRL_FILTER_NEXT ? 147 : 86,
               hover == CTRL_FILTER_NEXT ? 197 : 96, hover == CTRL_FILTER_NEXT ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 134, 194, 2, "<");
    {
        const char *label = k_filter_labels[l->filter];
        int tw = (int)strlen(label) * 16;
        draw_text(ren, (float)(158 + (244 - tw) / 2), 194, 2, label);
    }
    draw_text(ren, 416, 194, 2, ">");

    /* MMC panel */
    fill_rect(ren, 10, 236, 520, 128, 70, 79, 94);
    fill_rect(ren, 11, 237, 518, 126, 30, 33, 40);
    fill_rect(ren, 11, 237, 518, 22, 38, 43, 52);
    fill_rect(ren, 11, 258, 518, 1, 59, 130, 246);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 24, 242, 2, "MMC card");

    draw_check(ren, 24, 274, 16, l->card_mode == CARD_NONE, hover == CTRL_CARD_NONE);
    SDL_SetRenderDrawColor(ren, 226, 232, 240, 255);
    draw_text(ren, 48, 274, 2, "None");
    draw_check(ren, 136, 274, 16, l->card_mode == CARD_FOLDER, hover == CTRL_CARD_FOLDER);
    draw_text(ren, 160, 274, 2, "Folder");
    draw_check(ren, 280, 274, 16, l->card_mode == CARD_AARUF, hover == CTRL_CARD_AARUF);
    draw_text(ren, 304, 274, 2, "Aaruf image");

    fill_rect(ren, 24, 302, 362, 24, 20, 22, 28);
    frame_rect(ren, 24, 302, 362, 24, 75, 85, 99);
    if (l->card_path[0]) {
        size_t len = strlen(l->card_path);
        if (len > 43) {
            SDL_snprintf(path_text, sizeof path_text, "...%s", l->card_path + len - 40);
        } else {
            SDL_strlcpy(path_text, l->card_path, sizeof path_text);
        }
    } else if (l->card_mode == CARD_FOLDER) {
        SDL_strlcpy(path_text, "(choose a folder)", sizeof path_text);
    } else if (l->card_mode == CARD_AARUF) {
        SDL_strlcpy(path_text, "(choose an .aaruf image)", sizeof path_text);
    } else {
        SDL_strlcpy(path_text, "(empty MMC slot)", sizeof path_text);
    }
    SDL_SetRenderDrawColor(ren, l->card_mode == CARD_NONE ? 100 : 203,
                           l->card_mode == CARD_NONE ? 116 : 213, l->card_mode == CARD_NONE ? 139 : 225, 255);
    draw_text(ren, 30, 310, 1, path_text);

    fill_rect(ren, 394, 302, 118, 24, hover == CTRL_CARD_BROWSE ? 37 : 45,
              hover == CTRL_CARD_BROWSE ? 99 : 50, hover == CTRL_CARD_BROWSE ? 235 : 60);
    frame_rect(ren, 394, 302, 118, 24, hover == CTRL_CARD_BROWSE ? 147 : 86,
               hover == CTRL_CARD_BROWSE ? 197 : 96, hover == CTRL_CARD_BROWSE ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 405, 306, 2, "Browse");

    draw_check(ren, 24, 333, 12, l->writable && l->card_mode == CARD_FOLDER, hover == CTRL_CARD_WRITABLE);
    SDL_SetRenderDrawColor(ren, l->card_mode == CARD_FOLDER ? 203 : 120,
                           l->card_mode == CARD_FOLDER ? 213 : 130, l->card_mode == CARD_FOLDER ? 225 : 145, 255);
    draw_text(ren, 42, 335, 1, "Writable folder card (--mmc-writable)");

    /* ROM firmware panel */
    fill_rect(ren, 10, 370, 520, 60, 70, 79, 94);
    fill_rect(ren, 11, 371, 518, 58, 30, 33, 40);
    fill_rect(ren, 11, 371, 518, 22, 38, 43, 52);
    fill_rect(ren, 11, 392, 518, 1, 59, 130, 246);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 24, 376, 2, "Install ROM");
    if (l->rom_installed) {
        SDL_SetRenderDrawColor(ren, 134, 239, 172, 255);
        draw_text(ren, 24, 406, 1, "Installed");
    } else {
        SDL_SetRenderDrawColor(ren, 248, 113, 113, 255);
        draw_text(ren, 24, 406, 1, "Not installed");
    }
    fill_rect(ren, 192, 396, 172, 28, hover == CTRL_ROM_FOLDER ? 37 : 45,
              hover == CTRL_ROM_FOLDER ? 99 : 50, hover == CTRL_ROM_FOLDER ? 235 : 60);
    frame_rect(ren, 192, 396, 172, 28, hover == CTRL_ROM_FOLDER ? 147 : 86,
               hover == CTRL_ROM_FOLDER ? 197 : 96, hover == CTRL_ROM_FOLDER ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 206, 402, 2, "Folder...");
    fill_rect(ren, 372, 396, 156, 28, hover == CTRL_ROM_FILES ? 37 : 45,
              hover == CTRL_ROM_FILES ? 99 : 50, hover == CTRL_ROM_FILES ? 235 : 60);
    frame_rect(ren, 372, 396, 156, 28, hover == CTRL_ROM_FILES ? 147 : 86,
               hover == CTRL_ROM_FILES ? 197 : 96, hover == CTRL_ROM_FILES ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 386, 402, 2, "Files...");

    /* Bottom buttons */
    fill_rect(ren, 12, 438, 392, 40, hover == CTRL_LAUNCH ? 37 : 30,
              hover == CTRL_LAUNCH ? 99 : 64, hover == CTRL_LAUNCH ? 235 : 175);
    frame_rect(ren, 12, 438, 392, 40, hover == CTRL_LAUNCH ? 147 : 86,
               hover == CTRL_LAUNCH ? 197 : 96, hover == CTRL_LAUNCH ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    {
        int tw = (int)strlen(k_button_launch) * 16;
        draw_text(ren, 12 + (392 - tw) / 2, 450, 2, k_button_launch);
    }
    fill_rect(ren, 414, 438, 114, 40, hover == CTRL_QUIT ? 37 : 45,
              hover == CTRL_QUIT ? 99 : 50, hover == CTRL_QUIT ? 235 : 60);
    frame_rect(ren, 414, 438, 114, 40, hover == CTRL_QUIT ? 147 : 86,
               hover == CTRL_QUIT ? 197 : 96, hover == CTRL_QUIT ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 439, 450, 2, "Quit");

    (void)rects;
    (void)nrects;
    (void)i;
}

static void set_install_error(Launcher *l, const void *output, size_t outsize, int exitcode)
{
    char line[200];
    size_t end = outsize, begin, len;
    const char *data = (const char *)output;

    line[0] = 0;
    if (data && outsize > 0) {
        while (end > 0 && (data[end - 1] == '\n' || data[end - 1] == '\r' || data[end - 1] == ' ')) {
            end--;
        }
        begin = end;
        while (begin > 0 && data[begin - 1] != '\n' && data[begin - 1] != '\r') {
            begin--;
        }
        len = end - begin;
        while (len > 0 && (data[begin] == ' ' || data[begin] == '\t')) {
            begin++;
            len--;
        }
        if (len > sizeof line - 1) {
            len = sizeof line - 1;
        }
        if (len > 0) {
            memcpy(line, data + begin, len);
            line[len] = 0;
        }
    }
    if (line[0]) {
        SDL_snprintf(l->error, sizeof l->error, "Install failed: %s", line);
    } else if (exitcode != 0) {
        SDL_snprintf(l->error, sizeof l->error, "Install failed (exit code %d).", exitcode);
    } else {
        SDL_strlcpy(l->error, "Install finished, but no ROM is installed.", sizeof l->error);
    }
}

static int install_rom(Launcher *l, char **paths, int count)
{
    const char *args[16];
    const char *dir = ng_data_dir();
    int n = 0, i, exitcode = -1;
    size_t outsize = 0;
    char *output;
    SDL_PropertiesID props;
    SDL_Process *proc;

    clear_error(l);
    if (!l->emu_path[0]) {
        find_emulator(l);
    }
    if (!l->emu_path[0]) {
        return 0;
    }
    if (count < 1) {
        return 0;
    }
    if (count > 8) {
        set_error(l, "Too many firmware files selected (max 8).", NULL, NULL);
        return 0;
    }
    if (!dir) {
        set_error(l, "Could not determine the emulator data directory.", NULL, NULL);
        return 0;
    }
    args[n++] = l->emu_path;
    args[n++] = "install";
    args[n++] = "--data-dir";
    args[n++] = dir;
    for (i = 0; i < count; i++) {
        args[n++] = paths[i];
    }
    args[n] = NULL;

    props = SDL_CreateProperties();
    if (!props) {
        set_error(l, "Could not create install properties: %s", SDL_GetError(), NULL);
        return 0;
    }
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    if (l->base_dir[0]) {
        SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, l->base_dir);
    }
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    proc = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!proc) {
        set_error(l, "Could not run N-GAGE-QD-emu install: %s", SDL_GetError(), NULL);
        return 0;
    }
    output = (char *)SDL_ReadProcess(proc, &outsize, &exitcode);
    SDL_DestroyProcess(proc);
    l->rom_installed = firmware_installed();
    if (exitcode == 0 && l->rom_installed) {
        SDL_free(output);
        return 1;
    }
    set_install_error(l, output, outsize, exitcode);
    SDL_free(output);
    return 0;
}

static int launch_emulator(Launcher *l)
{
    const char *args[16];
    const char *dir = ng_data_dir();
    char scale_buf[8];
    int n = 0, result = 0;
    SDL_PropertiesID props;
    SDL_Process *proc;

    clear_error(l);
    if (!l->emu_path[0]) {
        find_emulator(l);
    }
    if (!l->emu_path[0]) {
        return 0;
    }
    l->rom_installed = firmware_installed();
    if (!l->rom_installed) {
        set_error(l, "No ROM installed. Use Install ROM (Folder/Files) first.", NULL, NULL);
        return 0;
    }
    if (l->card_mode == CARD_FOLDER) {
        if (!l->card_path[0] || !dir_exists(l->card_path)) {
            set_error(l, "The selected MMC folder does not exist.", NULL, NULL);
            return 0;
        }
    } else if (l->card_mode == CARD_AARUF) {
        if (!l->card_path[0] || !file_exists(l->card_path)) {
            set_error(l, "The selected .aaruf image does not exist.", NULL, NULL);
            return 0;
        }
    }
    if (!dir) {
        set_error(l, "Could not determine the emulator data directory.", NULL, NULL);
        return 0;
    }
    args[n++] = l->emu_path;
    args[n++] = "run";
    args[n++] = "--data-dir";
    args[n++] = dir;
    if (l->fullscreen) {
        args[n++] = "--fullscreen";
    }
    if (l->lcd_only) {
        args[n++] = "--lcd-only";
    } else if (l->lcd_fit) {
        args[n++] = "--lcd-fit";
    }
    if (l->debug_window) {
        args[n++] = "--debug-window";
    }
    if (l->no_sim) {
        args[n++] = "--no-sim";
    }
    if (l->sync_time) {
        args[n++] = "--sync-time";
    }
    if (l->scale != 1) {
        SDL_snprintf(scale_buf, sizeof scale_buf, "%d", l->scale);
        args[n++] = "--scale";
        args[n++] = scale_buf;
    }
    if (l->filter != 0) {
        args[n++] = "--filter";
        args[n++] = k_filter_names[l->filter];
    }
    if (l->card_mode == CARD_FOLDER && l->writable) {
        args[n++] = "--mmc-writable";
    }
    if (l->card_mode == CARD_FOLDER || l->card_mode == CARD_AARUF) {
        args[n++] = l->card_path;
    }
    args[n] = NULL;

    props = SDL_CreateProperties();
    if (!props) {
        set_error(l, "Could not create launch properties: %s", SDL_GetError(), NULL);
        return 0;
    }
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    if (l->base_dir[0]) {
        SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, l->base_dir);
    }
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    proc = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!proc) {
        set_error(l, "Could not launch N-GAGE-QD-emu: %s", SDL_GetError(), NULL);
        return 0;
    }
    SDL_DestroyProcess(proc);
    result = 1;
    save_config(l);
    return result;
}

int main(int argc, char **argv)
{
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    Launcher l;
    UiRect rects[CTRL_COUNT];
    NgKeymapper *km = NULL;
    int nrects, running = 1;
    int launch_now = 0;

    memset(&l, 0, sizeof l);
    l.scale = 1;
    l.card_mode = CARD_NONE;
    l.hover = -1;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (!ng_data_dir_parse_args(&argc, argv) || !ng_data_dir()) {
        SDL_Quit();
        return 1;
    }
    find_emulator(&l);
    load_config(&l);
    if (filter_needs_upscale(l.filter) && l.scale == 1) {
        l.scale = 2;
    }
    guess_default_card(&l);
    l.rom_installed = firmware_installed();
    nrects = build_layout(rects);

    if (!SDL_CreateWindowAndRenderer("N-GAGE-QD-emu Launcher", WIN_W, WIN_H,
                                     SDL_WINDOW_RESIZABLE, &win, &ren)) {
        fprintf(stderr, "SDL window: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, 0);
    SDL_SetRenderLogicalPresentation(ren, WIN_W, WIN_H, SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    SDL_SetDefaultTextureScaleMode(ren, SDL_SCALEMODE_NEAREST);

    while (running && !launch_now) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && km &&
                ev.window.windowID == ng_keymapper_window_id(km)) {
                ng_keymapper_close(km);
                km = NULL;
                continue;
            }
            if (km && ng_keymapper_handle_event(km, &ev)) {
                if (ng_keymapper_wants_close(km)) {
                    ng_keymapper_close(km);
                    km = NULL;
                }
                continue;
            }
            if (ev.type == SDL_EVENT_QUIT) {
                running = 0;
            } else if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                running = 0;
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                if (ev.key.scancode == SDL_SCANCODE_ESCAPE) {
                    running = 0;
                } else if (ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER) {
                    if (launch_emulator(&l)) {
                        launch_now = 1;
                    }
                }
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION || ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                SDL_Event ce = ev;
                if (SDL_ConvertEventToRenderCoordinates(ren, &ce)) {
                    float mx = (ev.type == SDL_EVENT_MOUSE_MOTION) ? ce.motion.x : ce.button.x;
                    float my = (ev.type == SDL_EVENT_MOUSE_MOTION) ? ce.motion.y : ce.button.y;
                    int ctrl = hit_control(rects, nrects, mx, my);
                    l.hover = ctrl;
                    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ce.button.button == SDL_BUTTON_LEFT && ctrl >= 0) {
                        switch (ctrl) {
                        case CTRL_FULLSCREEN:
                            l.fullscreen = !l.fullscreen;
                            clear_error(&l);
                            break;
                        case CTRL_LCD_ONLY:
                            l.lcd_only = !l.lcd_only;
                            if (l.lcd_only) {
                                l.lcd_fit = 0;
                            }
                            clear_error(&l);
                            break;
                        case CTRL_LCD_FIT:
                            l.lcd_fit = !l.lcd_fit;
                            if (l.lcd_fit) {
                                l.lcd_only = 0;
                            }
                            clear_error(&l);
                            break;
                        case CTRL_DEBUG_WINDOW:
                            l.debug_window = !l.debug_window;
                            clear_error(&l);
                            break;
                        case CTRL_NO_SIM:
                            l.no_sim = !l.no_sim;
                            clear_error(&l);
                            break;
                        case CTRL_SYNC_TIME:
                            l.sync_time = !l.sync_time;
                            clear_error(&l);
                            break;
                        case CTRL_KEYMAP:
                            if (!km) {
                                km = ng_keymapper_open(ng_data_dir());
                                if (km) {
                                    clear_error(&l);
                                } else {
                                    set_error(&l, "Could not open Keymap window: %s", SDL_GetError(), NULL);
                                }
                            }
                            break;
                        case CTRL_FILTER_PREV:
                            l.filter = (l.filter + FILTER_COUNT - 1) % FILTER_COUNT;
                            if (filter_needs_upscale(l.filter) && l.scale == 1) {
                                l.scale = 2;
                            }
                            clear_error(&l);
                            break;
                        case CTRL_FILTER_NEXT:
                        case CTRL_FILTER_CYCLE:
                            l.filter = (l.filter + 1) % FILTER_COUNT;
                            if (filter_needs_upscale(l.filter) && l.scale == 1) {
                                l.scale = 2;
                            }
                            clear_error(&l);
                            break;
                        case CTRL_SCALE_MINUS:
                            l.scale = l.scale > 1 ? l.scale - 1 : 4;
                            clear_error(&l);
                            break;
                        case CTRL_SCALE_PLUS:
                            l.scale = l.scale < 4 ? l.scale + 1 : 1;
                            clear_error(&l);
                            break;
                        case CTRL_CARD_NONE:
                            l.card_mode = CARD_NONE;
                            clear_error(&l);
                            break;
                        case CTRL_CARD_FOLDER:
                            l.card_mode = CARD_FOLDER;
                            clear_error(&l);
                            break;
                        case CTRL_CARD_AARUF:
                            l.card_mode = CARD_AARUF;
                            clear_error(&l);
                            break;
                        case CTRL_CARD_BROWSE: {
                            char err[256], *path;
                            int folder = l.card_mode != CARD_AARUF;
                            if (l.card_mode == CARD_NONE) {
                                l.card_mode = CARD_FOLDER;
                            }
                            path = choose_card_path(win, folder, err, sizeof err);
                            if (path) {
                                SDL_strlcpy(l.card_path, path, sizeof l.card_path);
                                SDL_free(path);
                                clear_error(&l);
                            } else if (err[0]) {
                                set_error(&l, "%s", err, NULL);
                            }
                            break;
                        }
                        case CTRL_CARD_WRITABLE:
                            if (l.card_mode == CARD_FOLDER) {
                                l.writable = !l.writable;
                                clear_error(&l);
                            }
                            break;
                        case CTRL_ROM_FOLDER: {
                            char err[256];
                            PathDialog dialog;
                            run_path_dialog(win, 1, 0, NULL, 0, &dialog, err, sizeof err);
                            if (dialog.count > 0) {
                                install_rom(&l, dialog.paths, 1);
                            } else if (err[0]) {
                                set_error(&l, "%s", err, NULL);
                            }
                            free_path_dialog(&dialog);
                            break;
                        }
                        case CTRL_ROM_FILES: {
                            static const SDL_DialogFileFilter rom_filters[] = {
                                { "Nokia firmware files", "0C1;0c1;026;0S5;0s5;3c1;326;rom;ROM;USB;usb" },
                                { "All files", "*" },
                            };
                            char err[256];
                            PathDialog dialog;
                            run_path_dialog(win, 0, 1, rom_filters, 2, &dialog, err, sizeof err);
                            if (dialog.count > 0) {
                                install_rom(&l, dialog.paths, dialog.count);
                            } else if (err[0]) {
                                set_error(&l, "%s", err, NULL);
                            }
                            free_path_dialog(&dialog);
                            break;
                        }
                        case CTRL_LAUNCH:
                            if (launch_emulator(&l)) {
                                launch_now = 1;
                            }
                            break;
                        case CTRL_QUIT:
                            running = 0;
                            break;
                        default:
                            break;
                        }
                    }
                }
            }
        }
        if (running && !launch_now) {
            draw_launcher(ren, &l, rects, nrects);
            SDL_RenderPresent(ren);
            if (km) {
                ng_keymapper_render(km);
            }
            SDL_Delay(16);
        }
    }

    if (km) {
        ng_keymapper_close(km);
    }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
