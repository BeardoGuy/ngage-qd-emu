/* N-GAGE-QD-emu: command-line entry point.
 *
 *   N-GAGE-QD-emu install <files|dir>   install the firmware (MCU file and
 *                                   language pack) or a SYM.ROM dump
 *   N-GAGE-QD-emu info                  show the installed firmware
 *   N-GAGE-QD-emu run [options] [dir]   boot with the folder/zip as memory card
 *   N-GAGE-QD-emu keys                  show the keyboard and gamepad layout
 *   N-GAGE-QD-emu imei [IMEI]           show or set the virtual phone's IMEI
 *   N-GAGE-QD-emu cid [CID]             show or set the memory card's CID
 */
#include "card.h"
#include "datadir.h"
#include "host.h"
#include "input.h"
#include "log.h"
#include "machine.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROM_FILE   "SYM.ROM"
#define FLASH_FILE "FLASH.BIN"
/* The phone's own writes to its flash (the C: drive, its settings), kept
 * between runs: "NGFLCHG1", then for every 64 KB block that differs from
 * the installed firmware its offset (32 bit, little-endian) and contents. */
#define CHANGES_FILE  "FLASH-CHANGES.BIN"
#define CHANGES_MAGIC "NGFLCHG1"
#define CHANGES_BLOCK 0x10000u
/* The audio DSP's flash image, as installed (adsp.h). */
#define ADSP_FILE "ADSP.USB"
#define IMEI_FILE "IMEI.txt"
#define CID_FILE  "CID.txt"

static void usage(void)
{
    fprintf(stderr,
            "N-GAGE-QD-emu %s - Nokia N-Gage emulator\n\n"
            "global options:\n"
            "  --data-dir DIR   use DIR for flash, C: drive, ROM and settings\n"
            "                   (default: data/ next to the executable;\n"
            "                   environment variable: NGAGE_DATA_DIR)\n\n"
            "usage:\n"
            "  N-GAGE-QD-emu install <files|dir>   install the phone's firmware (once): the two\n"
            "                                  service files (e.g. RH2941.0C1 and RH2941.026),\n"
            "                                  or the folder holding them. RH-29 has no\n"
            "                                  separate audio DSP: an ADSP .USB image is\n"
            "                                  only used by NEM-4 and is ignored for RH-29\n"
            "  N-GAGE-QD-emu info                  show the installed firmware\n"
            "  N-GAGE-QD-emu adsp [--cycles N] [--trace] [--io] [--discover] [--dump W N]\n"
            "                   [--disasm B N]\n"
            "                                  boot the NEM-4 audio DSP on its own (not RH-29)\n"
            "  N-GAGE-QD-emu run [options] [dir|zip|aaruf]  boot; an optional folder, zip or AaruFormat\n"
            "                                  image becomes the MMC card\n"
            "  N-GAGE-QD-emu keys                  show the keyboard and gamepad layout\n"
            "                                  (from keymap.cfg in the data directory;\n"
            "                                  edit it in the launcher's Keymap window)\n"
            "  N-GAGE-QD-emu imei [IMEI]           show or set the virtual phone's IMEI (kept)\n"
            "  N-GAGE-QD-emu cid [CID]             show or set the memory card's CID, 32 hex digits (kept)\n\n"
            "run options:\n"
            "  --headless       no window, run as fast as possible\n"
            "  --cycles N       stop after N CPU cycles\n"
            "  --scale N        window scale of the frame (default 1)\n"
            "  --fullscreen     start fullscreen (F11 toggles while running)\n"
            "  --lcd-only       show only the phone's screen, no bezel (small displays)\n"
            "  --lcd-fit        like --lcd-only, stretched to fill the display\n"
            "  --filter NAME    LCD scaling filter: nearest, linear, dot_mobile,\n"
            "                   dotpsp_color_mobile, lcd_grid, grayscale\n"
            "  --imei IMEI      use this IMEI for this run only\n"
            "  --cid CID        use this memory card CID for this run only\n"
            "  --mmc-writable   write changed/new files back to folder cards at exit\n"
            "  --debug-window   open a separate console window for log output (Windows)\n"
            "  --wav FILE       record the phone's sound (16-bit mono 48 kHz) to FILE\n"
            "  --card-toggle N  eject/insert the MMC card at CPU cycle N (repeatable,\n"
            "                   up to 16; for scripted RH-29 hot-swap tests)\n"
            "  --no-sim         leave the SIM holder empty (test no-SIM behaviour)\n"
            "  --sync-time      set the phone calendar and RTC from the host local\n"
            "                   date/time at startup (also NGAGE_SYNC_TIME=1)\n"
            "  --press C KEY    headless: hold key KEY from CPU cycle C for 100 ms\n"
            "                   (repeatable, up to 32; names from \"N-GAGE-QD-emu keys\")\n"
            "  --fresh          start from the installed firmware: ignore the kept\n"
            "                   C: drive and settings, and keep nothing from this run\n"
            "  --screenshot F   save the screen to the BMP file F when the run ends\n"
            "  --interpreter    run the phone's code with the interpreter instead of\n"
            "                   the x86-64/AArch64 JIT\n"
            "  --verbose        log device and chip traffic\n"
            "  --trace          log every instruction\n"
            "  --trace-from N   log every instruction from CPU cycle N on\n"
            "  --lenient        raise external aborts on unmapped accesses instead of stopping\n"
            "\nDuring a windowed run F9 ejects the MMC card; when the slot is empty it opens a\n"
            "dialog to attach an AaruFormat image or a folder (up to 1 GB).\n",
            "0.2.0");
}

static void log_sink(NgLogLevel level, const char *msg)
{
    static const char *tag[] = { "error", "warn", "info", "debug", "trace" };
    fprintf(level <= NG_LOG_WARN ? stderr : stdout, "[%s] %s\n", tag[level], msg);
}

/* Give the process a console of its own when a launcher or another GUI
 * program started it without one, so --debug-window shows the log output. */
static void debug_window_open(void)
{
#ifdef _WIN32
    if (!GetConsoleWindow()) {
        /* A CREATE_NO_WINDOW process has no console window but still needs
         * its hidden console released before a visible one can be allocated. */
        FreeConsole();
        if (!AllocConsole()) {
            return;
        }
        SetConsoleTitleA("N-GAGE-QD-emu debug window");
        SetConsoleOutputCP(CP_UTF8);
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
        freopen("CONIN$", "r", stdin);
        setvbuf(stdout, NULL, _IONBF, 0);
        setvbuf(stderr, NULL, _IONBF, 0);
    }
#endif
}

/* Directory the installed ROM lives in, with a trailing separator.
 * Defaults to data/ next to the executable so separate development copies
 * can run side by side; --data-dir or NGAGE_DATA_DIR overrides it. */
static char *data_dir(void)
{
    const char *dir = ng_data_dir();
    return dir ? SDL_strdup(dir) : NULL;
}

static char *data_path(const char *file)
{
    char *dir = data_dir(), *path = NULL;
    if (dir) {
        SDL_asprintf(&path, "%s%s", dir, file);
        SDL_free(dir);
    }
    return path;
}

static char *setting_path(const char *file)
{
    char *dir = data_dir(), *path = NULL;
    if (dir) {
        SDL_asprintf(&path, "%s%s", dir, file);
        SDL_free(dir);
    }
    return path;
}

/* Reads a kept setting's first line into text; 0 if there is none. */
static int load_setting(const char *file, char *text, size_t cap)
{
    char *path = setting_path(file);
    size_t size = 0;
    char *data = path ? (char *)SDL_LoadFile(path, &size) : NULL;
    SDL_free(path);
    if (!data) {
        return 0;
    }
    SDL_strlcpy(text, data, size + 1 < cap ? size + 1 : cap);
    SDL_free(data);
    text[strcspn(text, "\r\n")] = 0;
    return 1;
}

static int save_setting(const char *file, const char *value)
{
    char *path = setting_path(file), *line = NULL;
    int ok;
    SDL_asprintf(&line, "%s\n", value);
    ok = path && line && SDL_SaveFile(path, line, strlen(line));
    if (!ok) {
        fprintf(stderr, "cannot write %s: %s\n", path ? path : "(data directory)", SDL_GetError());
    }
    SDL_free(path);
    SDL_free(line);
    return ok;
}

static char *imei_path(void)
{
    return setting_path(IMEI_FILE);
}

/* The kept CID, or the default when none was set. Returns 0 if damaged. */
static int load_cid(u8 out[NG_CID_BYTES])
{
    char text[128], err[96];
    if (!load_setting(CID_FILE, text, sizeof text)) {
        memcpy(out, ng_cid_default, NG_CID_BYTES);
        return 1;
    }
    if (!ng_cid_parse(text, out, err, (int)sizeof err)) {
        fprintf(stderr, "the kept CID is damaged (%s): set it again with N-GAGE-QD-emu cid <CID>\n", err);
        return 0;
    }
    return 1;
}

static int cmd_cid(const char *value)
{
    u8 cid[NG_CID_BYTES];
    char hex[2 * NG_CID_BYTES + 1], desc[160], err[96];
    if (!value) {
        if (!load_cid(cid)) {
            return 1;
        }
    } else {
        if (!ng_cid_parse(value, cid, err, (int)sizeof err)) {
            fprintf(stderr, "%s is not a CID: %s\n", value, err);
            return 1;
        }
    }
    ng_cid_format(cid, hex, desc, (int)sizeof desc);
    if (value && !save_setting(CID_FILE, hex)) {
        return 1;
    }
    printf("CID %s\n    %s\n", hex, desc);
    return 0;
}

/* The kept IMEI, or the default when none was set. Returns 0 if the kept
 * file is damaged. */
static int load_imei(char out[NG_IMEI_DIGITS + 1])
{
    char *path = imei_path(), err[96], text[64];
    size_t size = 0;
    char *data = path ? (char *)SDL_LoadFile(path, &size) : NULL;
    SDL_free(path);
    if (!data) {
        memcpy(out, NG_IMEI_DEFAULT, NG_IMEI_DIGITS + 1);
        return 1;
    }
    SDL_strlcpy(text, data, size + 1 < sizeof text ? size + 1 : sizeof text);
    SDL_free(data);
    text[strcspn(text, "\r\n")] = 0;
    if (!ng_imei_parse(text, out, err, (int)sizeof err)) {
        fprintf(stderr, "the kept IMEI is damaged (%s): set it again with N-GAGE-QD-emu imei <IMEI>\n", err);
        return 0;
    }
    return 1;
}

static int cmd_imei(const char *value)
{
    char imei[NG_IMEI_DIGITS + 1], err[96], *path, line[NG_IMEI_DIGITS + 2];
    if (!value) {
        if (!load_imei(imei)) {
            return 1;
        }
        printf("%s\n", imei);
        return 0;
    }
    if (!ng_imei_parse(value, imei, err, (int)sizeof err)) {
        fprintf(stderr, "%s is not an IMEI: %s\n", value, err);
        return 1;
    }
    path = imei_path();
    SDL_snprintf(line, sizeof line, "%s\n", imei);
    if (!path || !SDL_SaveFile(path, line, strlen(line))) {
        fprintf(stderr, "cannot write %s: %s\n", path ? path : "(data directory)", SDL_GetError());
        SDL_free(path);
        return 1;
    }
    SDL_free(path);
    printf("IMEI %s\n", imei);
    return 0;
}

static void print_info(const NgRomInfo *ri)
{
    char when[32];
    ng_rom_time_string(ri->time, when, sizeof when);
    printf("  built          %s\n", when);
    printf("  size           %lu bytes\n", (unsigned long)ri->rom_size);
    printf("  linked at      %08X\n", ri->rom_base);
    printf("  reset entry    %08X\n", ri->reset_target);
    printf("  kernel data    %08X - %08X\n", ri->kern_data, ri->kern_limit);
    printf("  root directory %08X\n", ri->root_dir);
    printf("  primary file   %08X\n", ri->primary);
    printf("  checksum       %08X\n", ri->checksum);
}

/* A loaded input file. */
typedef struct
{
    const char *path;
    u8 *data;
    size_t size;
    NgFwInfo fw;
    NgAdspInfo adsp; /* for the audio DSP's image */
} Input;

#define MAX_INPUTS 8

static int add_input(Input *in, int *n, const char *path, int quiet)
{
    if (*n == MAX_INPUTS) {
        fprintf(stderr, "too many files: give the MCU file and the language pack\n");
        return 0;
    }
    in[*n].path = path;
    in[*n].data = (u8 *)SDL_LoadFile(path, &in[*n].size);
    if (!in[*n].data) {
        if (!quiet) {
            fprintf(stderr, "cannot read %s: %s\n", path, SDL_GetError());
        }
        return quiet;
    }
    (*n)++;
    return 1;
}

static void free_inputs(Input *in, int n)
{
    while (n--) {
        SDL_free(in[n].data);
    }
}

/* Removes an installed file the emulator made itself, if there is one. */
static void remove_installed(const char *file)
{
    char *path = data_path(file);
    if (path) {
        SDL_RemovePath(path);
    }
    SDL_free(path);
}

static int save_installed(const char *file, const void *data, size_t size, char **where)
{
    char *path = data_path(file);
    if (!path || !SDL_SaveFile(path, data, size)) {
        fprintf(stderr, "cannot write %s: %s\n", path ? path : "(data directory)", SDL_GetError());
        SDL_free(path);
        return 0;
    }
    *where = path;
    return 1;
}

static int install_sym_rom(Input *in)
{
    char err[160], *dst;
    NgRomInfo ri;
    if (!ng_rom_parse(in->data, in->size, &ri, err, sizeof err)) {
        fprintf(stderr, "%s is neither a Nokia firmware file nor a system ROM: %s\n", in->path, err);
        return 1;
    }
    if (!save_installed(ROM_FILE, in->data, in->size, &dst)) {
        return 1;
    }
    remove_installed(FLASH_FILE);
    remove_installed(CHANGES_FILE);
    printf("installed %s\n  -> %s\n", in->path, dst);
    printf("  a SYM.ROM dump fills only the first flash chip; install the firmware\n"
           "  files instead for a complete phone\n");
    print_info(&ri);
    SDL_free(dst);
    return 0;
}

/* Keeps the audio DSP's flash image. */
static int install_adsp(const Input *in)
{
    char *dst;
    if (!save_installed(ADSP_FILE, in->data, in->size, &dst)) {
        return 1;
    }
    printf("audio DSP     %s (%s)\n  -> %s\n", in->path, in->adsp.version, dst);
    SDL_free(dst);
    return 0;
}

/* After installing the phone's firmware: say so when the audio DSP has no
 * image yet. */
static void note_missing_adsp(void)
{
    char *path = data_path(ADSP_FILE);
    SDL_PathInfo pi;
    if (path && !SDL_GetPathInfo(path, &pi)) {
        printf("no audio DSP image installed: install the data package's .USB file too\n"
               "  (for V4.03: E403A400H450.USB); the phone still runs without it for now\n");
    }
    SDL_free(path);
}

static int install_firmware(Input *in, int n, NgModel *installed_model)
{
    char err[160], *dst;
    int i, mcu = -1, packs = 0;
    u8 *image;
    NgRomInfo ri;
    NgModel model;
    for (i = 0; i < n; i++) {
        if (!in[i].fw.is_mcu) {
            packs++;
            continue;
        }
        if (mcu >= 0) {
            fprintf(stderr, "%s and %s are both MCU files: give one, with its language pack\n",
                    in[mcu].path, in[i].path);
            return 1;
        }
        mcu = i;
    }
    model = (NgModel)in[0].fw.model;
    for (i = 1; i < n; i++) {
        if (in[i].fw.model != in[0].fw.model) {
            fprintf(stderr, "%s and %s belong to different N-Gage models\n",
                    in[0].path, in[i].path);
            return 1;
        }
    }
    if (mcu < 0) {
        fprintf(stderr, "the MCU file is missing (give the service MCU file, or a single combined MCU+PPM file)\n");
        return 1;
    }
    if (!packs && !in[mcu].fw.has_ppm) {
        fprintf(stderr, "the language pack is missing (e.g. v4.10: RH2941.026; v4.60: RH2946.0S5); the phone needs both\n");
        return 1;
    }
    image = (u8 *)malloc(NG_FLASH_IMAGE_SIZE);
    if (!image) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }
    memset(image, 0xFF, NG_FLASH_IMAGE_SIZE);
    /* The phone is flashed with the MCU file first; the language pack
     * then replaces some of its blocks. */
    ng_fw_apply_model(in[mcu].data, in[mcu].size, image, model);
    for (i = 0; i < n; i++) {
        if (i != mcu) {
            ng_fw_apply_model(in[i].data, in[i].size, image, model);
        }
    }
    if (ng_fw_decode(image, err, (int)sizeof err) < 0) {
        fprintf(stderr, "%s\n", err);
        free(image);
        return 1;
    }
    if (!ng_rom_parse_header(image, NG_FLASH_IMAGE_SIZE, &ri, err, sizeof err)) {
        fprintf(stderr, "these files do not make an N-Gage system ROM: %s\n", err);
        free(image);
        return 1;
    }
    if (!save_installed(FLASH_FILE, image, NG_FLASH_IMAGE_SIZE, &dst)) {
        free(image);
        return 1;
    }
    free(image);
    remove_installed(ROM_FILE);
    remove_installed(CHANGES_FILE);
    for (i = 0; i < n; i++) {
        const char *role = i == mcu ? (in[i].fw.has_ppm ? "MCU+PPM file " : "MCU file     ") : "language pack";
        printf("%s %s (%s, %lu blocks)\n", role,
               in[i].path, in[i].fw.name, (unsigned long)in[i].fw.blocks);
    }
    printf("installed the flash of the %s\n  -> %s\n",
           model == NG_MODEL_RH29 ? "RH-29 (two chips: 16 MB + 8 MB)" : "all three chips", dst);
    print_info(&ri);
    if (installed_model) {
        *installed_model = model;
    }
    if (model == NG_MODEL_RH29) {
        remove_installed(ADSP_FILE); /* RH-29 has no separate audio DSP */
    }
    SDL_free(dst);
    return 0;
}

/* 1 if the loaded input is the audio DSP's image (not a Nokia firmware
 * file, which starts with 0xA2). */
static int is_adsp(Input *in)
{
    char err[160];
    return in->size && in->data[0] != 0xA2 &&
           ng_adsp_check(in->data, in->size, &in->adsp, err, (int)sizeof err);
}

static u8 *load_installed_flash(int *from_rom);

static int cmd_install(int argc, char **argv)
{
    Input in[MAX_INPUTS], adsp;
    char err[160], **names = NULL;
    int i, n = 0, code = 1, fw = 0, have_adsp = 0;
    SDL_PathInfo pi;

    memset(&adsp, 0, sizeof adsp);
    if (argc == 1 && SDL_GetPathInfo(argv[0], &pi) && pi.type == SDL_PATHTYPE_DIRECTORY) {
        /* A folder: take the firmware files and the audio DSP image in it. */
        int count = 0;
        names = SDL_GlobDirectory(argv[0], NULL, 0, &count);
        for (i = 0; names && i < count; i++) {
            char *path = NULL;
            SDL_asprintf(&path, "%s/%s", argv[0], names[i]);
            if (!path || !SDL_GetPathInfo(path, &pi) || pi.type != SDL_PATHTYPE_FILE ||
                pi.size < 9 || !add_input(in, &n, path, 1)) {
                SDL_free(path);
                continue;
            }
            if (!have_adsp && is_adsp(&in[n - 1])) {
                adsp = in[--n];
                have_adsp = 1;
                continue;
            }
            if (in[n - 1].data[0] != 0xA2 ||
                !ng_fw_check(in[n - 1].data, in[n - 1].size, &in[n - 1].fw, err, (int)sizeof err)) {
                n--;
                SDL_free(in[n].data);
                SDL_free(path);
            }
        }
        if (!n && !have_adsp) {
            fprintf(stderr, "%s holds no Nokia firmware files\n", argv[0]);
            goto done;
        }
        fw = 1;
    } else {
        for (i = 0; i < argc; i++) {
            if (!add_input(in, &n, argv[i], 0)) {
                goto done;
            }
            if (is_adsp(&in[n - 1])) {
                if (have_adsp) {
                    fprintf(stderr, "%s and %s are both audio DSP images: give one\n", adsp.path,
                            in[n - 1].path);
                    goto done;
                }
                adsp = in[--n];
                have_adsp = 1;
            }
        }
        for (i = 0; i < n; i++) {
            if (in[i].size && in[i].data[0] == 0xA2) {
                fw++;
            }
        }
        if (n == 1 && !fw) {
            code = install_sym_rom(&in[0]);
            if (!code && have_adsp) {
                code = install_adsp(&adsp);
            }
            goto done;
        }
        for (i = 0; i < n; i++) {
            if (!ng_fw_check(in[i].data, in[i].size, &in[i].fw, err, (int)sizeof err)) {
                fprintf(stderr, "%s: %s\n", in[i].path, err);
                goto done;
            }
        }
    }
    /* The audio DSP's image alone leaves the installed firmware as it is. */
    {
        NgModel model = n ? (NgModel)in[0].fw.model : NG_MODEL_NEM4;
        if (!n) {
            int from_rom = 0;
            u8 *installed = load_installed_flash(&from_rom);
            if (installed) {
                model = ng_model_from_flash(installed);
                SDL_free(installed);
            }
        }
        code = n ? install_firmware(in, n, &model) : 0;
        if (!code) {
            if (model == NG_MODEL_RH29) {
                if (have_adsp) {
                    printf("RH-29 has no separate audio DSP: ignored %s\n"
                           "  (RH-29 sound uses UPP_WD2's internal DSP and the UEM's audio DAC)\n",
                           adsp.path);
                }
            } else if (have_adsp) {
                code = install_adsp(&adsp);
            } else {
                note_missing_adsp();
            }
        }
    }
done:
    if (names) {
        for (i = 0; i < n; i++) {
            SDL_free((void *)in[i].path);
        }
        if (have_adsp) {
            SDL_free((void *)adsp.path);
        }
        SDL_free(names);
    }
    free_inputs(in, n);
    SDL_free(adsp.data);
    return code;
}

/* The installed audio DSP image into the machine; 0 when there is none
 * (the phone runs without it for now) or it is damaged. */
static int load_installed_adsp(NgMachine *m)
{
    char *path = data_path(ADSP_FILE), err[160];
    size_t size = 0;
    u8 *data = path ? (u8 *)SDL_LoadFile(path, &size) : NULL;
    NgAdspInfo info;
    int ok = 0;
    if (m->model == NG_MODEL_RH29) {
        /* RH-29 (N-Gage QD) has no TMS320DA250 ADSP, no AIC23 codec and
         * no ADSP flash: do not load or expect one. */
        SDL_free(data);
        SDL_free(path);
        ng_log(NG_LOG_INFO, "RH-29: no separate audio DSP; sound uses UPP_WD2's internal DSP and the UEM");
        return 0;
    }
    if (!data) {
        ng_log(NG_LOG_INFO, "no audio DSP image installed");
    } else if (!ng_adsp_check(data, size, &info, err, (int)sizeof err)) {
        ng_log(NG_LOG_WARN, "the installed audio DSP image %s is damaged (%s): install it again",
               path, err);
    } else if (!ng_adsp_load(&m->adsp, data, size)) {
        ng_log(NG_LOG_WARN, "out of memory for the audio DSP's flash");
    } else {
        ng_log(NG_LOG_INFO, "audio DSP image %s (%s)", path, info.version);
        ok = 1;
    }
    SDL_free(data);
    SDL_free(path);
    return ok;
}

/* The installed flash contents, NG_FLASH_IMAGE_SIZE bytes; *from_rom is
 * set when it was made from a SYM.ROM dump. NULL if nothing is installed. */
static u8 *load_installed_flash(int *from_rom)
{
    char *path = data_path(FLASH_FILE);
    size_t size = 0;
    u8 *data = path ? (u8 *)SDL_LoadFile(path, &size) : NULL, *image;
    SDL_free(path);
    *from_rom = 0;
    if (data) {
        if (size == NG_FLASH_IMAGE_SIZE) {
            return data;
        }
        fprintf(stderr, "the installed firmware is damaged: install it again\n");
        SDL_free(data);
        return NULL;
    }
    path = data_path(ROM_FILE);
    data = path ? (u8 *)SDL_LoadFile(path, &size) : NULL;
    SDL_free(path);
    if (!data) {
        char *dir = data_dir();
        if (dir) {
            size_t n = strlen(dir);
            while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) {
                dir[--n] = 0;
            }
        }
        fprintf(stderr, "no firmware installed in %s. Run: N-GAGE-QD-emu install <folder with RH2941.0C1 and RH2941.026>\n",
                dir ? dir : "(data directory)");
        SDL_free(dir);
        return NULL;
    }
    /* A SYM.ROM dump: its first 8 MB go into the first chip. */
    image = (u8 *)SDL_malloc(NG_FLASH_IMAGE_SIZE);
    if (image) {
        memset(image, 0xFF, NG_FLASH_IMAGE_SIZE);
        memcpy(image, data, size < NG_FLASH_CHIP_SIZE ? size : NG_FLASH_CHIP_SIZE);
        *from_rom = 1;
    }
    SDL_free(data);
    return image;
}

/* Boots the audio DSP alone and runs it until it meets something not
 * modelled (or for --cycles N), then shows where it is. */
static int cmd_adsp(int argc, char **argv)
{
    NgMachine *m;
    u64 cycles = 100000000ull;
    int i, trace = 0, code = 1, discover = 0, io_log = 0;
    u32 dump_at = 0, dump_len = 0, dis_at = 0, dis_len = 0;
    char err[200], line[160];
    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--trace")) {
            trace = 1;
        } else if (!strcmp(argv[i], "--discover")) {
            discover = 1;
        } else if (!strcmp(argv[i], "--io")) {
            io_log = 1;
        } else if (!strcmp(argv[i], "--cycles") && i + 1 < argc) {
            cycles = strtoull(argv[++i], NULL, 0);
        } else if (!strcmp(argv[i], "--disasm") && i + 2 < argc) {
            dis_at = (u32)strtoul(argv[++i], NULL, 0);
            dis_len = (u32)strtoul(argv[++i], NULL, 0);
        } else if (!strcmp(argv[i], "--dump") && i + 2 < argc) {
            dump_at = (u32)strtoul(argv[++i], NULL, 0);
            dump_len = (u32)strtoul(argv[++i], NULL, 0);
        } else {
            usage();
            return 1;
        }
    }
    {
        int from_rom = 0;
        u8 *installed = load_installed_flash(&from_rom);
        if (installed) {
            NgModel model = ng_model_from_flash(installed);
            SDL_free(installed);
            if (model == NG_MODEL_RH29) {
                fprintf(stderr, "RH-29 has no separate audio DSP: its tones and sounds are "
                                "generated by UPP_WD2's internal DSP and the UEM's audio DAC.\n");
                return 1;
            }
        }
    }
    m = (NgMachine *)calloc(1, sizeof *m);
    if (!m) {
        return 1;
    }
    if (discover) {
        m->adsp.discover = (NgAdspDiscovery *)calloc(1, sizeof *m->adsp.discover);
    }
    if (discover && !m->adsp.discover) {
        fprintf(stderr, "out of memory\n");
    } else if (!load_installed_adsp(m)) {
        fprintf(stderr, "no audio DSP image installed. Run: N-GAGE-QD-emu install <E403A400H450.USB>\n");
    } else if (!ng_adsp_boot(&m->adsp, err, (int)sizeof err)) {
        fprintf(stderr, "the audio DSP does not boot: %s\n", err);
    } else {
        C55x *c = &m->adsp.cpu;
        C55xStop s = C55X_STOP_BUDGET;
        m->adsp.io_log = io_log;
        if (io_log && !ng_log_enabled(NG_LOG_INFO)) {
            ng_log_set_level(NG_LOG_INFO);
        }
        printf("audio DSP: reset vector -> %06X\n", (unsigned)c->pc);
        while (dis_len--) { /* list code after the boot, then run as asked */
            int n = c55x_disasm(c, dis_at, line, (int)sizeof line);
            printf("%s\n", line);
            dis_at += n ? (u32)n : 1u;
        }
        while (c->cycles < cycles) {
            if (trace) {
                c55x_disasm(c, c->pc, line, (int)sizeof line);
                printf("%s\n", line);
            }
            s = ng_adsp_run(&m->adsp, trace ? 1 : cycles - c->cycles);
            if (s != C55X_STOP_BUDGET) {
                break;
            }
        }
        if (s == C55X_STOP_BUDGET) {
            printf("audio DSP: still running at %06X after %llu cycles\n", (unsigned)c->pc,
                   (unsigned long long)c->cycles);
        } else {
            c55x_disasm(c, c->pc, line, (int)sizeof line);
            printf("audio DSP: stopped after %llu cycles: %s\n  %s\n",
                   (unsigned long long)c->cycles, c->why, line);
        }
        if (dump_len) {
            u32 w;
            printf("data words from %06X:", (unsigned)dump_at);
            for (w = 0; w < dump_len; w++) {
                u16 v = 0;
                if (w % 8 == 0) {
                    printf("\n  %06X:", (unsigned)(dump_at + w));
                }
                if (c55x_read(c, dump_at + w, &v)) {
                    printf(" %04X", (unsigned)v);
                } else {
                    printf(" ----");
                }
            }
            printf("\n");
        }
        if (m->adsp.discover) {
            const NgAdspDiscovery *x = m->adsp.discover;
            u32 p;
            printf("I/O ports used (port: first cycle, reads, writes, last value):\n");
            for (p = 0; p < 0x10000; p++) {
                if (x->first[p]) {
                    printf("  %04X: %10llu %8u %8u  %04X\n", (unsigned)p,
                           (unsigned long long)(x->first[p] - 1), (unsigned)x->reads[p],
                           (unsigned)x->writes[p], (unsigned)x->value[p]);
                }
            }
        }
        code = 0;
    }
    free(m->adsp.discover);
    ng_machine_free(m);
    free(m);
    return code;
}

static int cmd_info(void)
{
    int from_rom;
    u8 *image = load_installed_flash(&from_rom);
    char err[160], *path;
    NgRomInfo ri;
    if (!image) {
        return 1;
    }
    if (!ng_rom_parse_header(image, NG_FLASH_IMAGE_SIZE, &ri, err, sizeof err)) {
        fprintf(stderr, "the installed firmware is damaged: %s\n", err);
        SDL_free(image);
        return 1;
    }
    path = data_path(from_rom ? ROM_FILE : FLASH_FILE);
    printf("%s %s\n", from_rom ? "system ROM dump (first flash chip only)" : "firmware", path);
    printf("  model          %s\n",
           ng_model_from_flash(image) == NG_MODEL_RH29 ? "RH-29 (N-Gage QD)" : "NEM-4 (N-Gage)");
    print_info(&ri);
    SDL_free(path);
    if (!from_rom && ng_model_from_flash(image) == NG_MODEL_RH29) {
        printf("flash chips    2 (16 MB at PA 0x00000000 + 8 MB at PA 0x02000000; no chip at 0x04000000)\n");
        printf("audio DSP      none (no separate ADSP; UPP_WD2 internal DSP + UEM audio DAC/ADC)\n");
        printf("radios/ports   Bluetooth LRB-4 (MBT8016), MMC (3-wire, hot swap); no FM radio, USB or IR\n");
        SDL_free(image);
        return 0;
    }
    SDL_free(image);
    path = data_path(ADSP_FILE);
    {
        size_t size = 0;
        u8 *data = path ? (u8 *)SDL_LoadFile(path, &size) : NULL;
        NgAdspInfo ai;
        if (!data) {
            printf("audio DSP: no image installed\n");
        } else if (!ng_adsp_check(data, size, &ai, err, (int)sizeof err)) {
            printf("audio DSP %s: damaged (%s)\n", path, err);
        } else {
            printf("audio DSP %s\n  version        %s\n  size           %lu bytes\n", path,
                   ai.version, (unsigned long)size);
        }
        SDL_free(data);
    }
    SDL_free(path);
    return 0;
}

/* Puts the kept flash changes (CHANGES_FILE) into image. */
static void load_flash_changes(u8 *image)
{
    char *path = data_path(CHANGES_FILE);
    size_t size = 0, pos;
    const size_t rec = 4 + CHANGES_BLOCK, head = sizeof CHANGES_MAGIC - 1;
    u8 *data = path ? (u8 *)SDL_LoadFile(path, &size) : NULL;
    if (!data) {
        SDL_free(path);
        return;
    }
    if (size < head || memcmp(data, CHANGES_MAGIC, head) || (size - head) % rec) {
        fprintf(stderr, "%s is damaged: starting from the installed firmware\n", path);
    } else {
        for (pos = head; pos < size; pos += rec) {
            u32 off = (u32)data[pos] | (u32)data[pos + 1] << 8 | (u32)data[pos + 2] << 16 |
                      (u32)data[pos + 3] << 24;
            if (off % CHANGES_BLOCK || off >= NG_FLASH_IMAGE_SIZE) {
                continue;
            }
            memcpy(image + off, data + pos + 4, CHANGES_BLOCK);
        }
        ng_log(NG_LOG_INFO, "flash changes from %s: %lu blocks", path,
               (unsigned long)((size - head) / rec));
    }
    SDL_free(data);
    SDL_free(path);
}

/* Current contents of the 64 KB flash block at image offset `off`.
 * RH-29's first bank is 16 MB (image 0..0xFFFFFF) and the second is 8 MB
 * (image 0x1000000..0x17FFFFF), unlike NEM-4's three 8 MB chips. */
static const u8 *flash_block_contents(NgMachine *m, u32 off)
{
    NgFlash *f;
    if (m->model == NG_MODEL_RH29) {
        if (off < 0x01000000u) {
            f = &m->flash[0];
            return f->ram ? f->ram + off : m->rom + off;
        }
        f = &m->flash[1];
        return f->ram ? f->ram + (off - 0x01000000u) : m->rom + off;
    }
    f = &m->flash[off / NG_FLASH_CHIP_SIZE];
    return f->ram ? f->ram + (off % NG_FLASH_CHIP_SIZE) : m->rom + off;
}

/* Keeps the blocks of the machine's flash that differ from the installed
 * firmware in CHANGES_FILE. */
static void save_flash_changes(NgMachine *m, const u8 *installed)
{
    char *path = data_path(CHANGES_FILE);
    const size_t rec = 4 + CHANGES_BLOCK, head = sizeof CHANGES_MAGIC - 1;
    u8 *out = (u8 *)malloc(head + rec * (NG_FLASH_IMAGE_SIZE / CHANGES_BLOCK));
    size_t n = head;
    u32 off;
    if (!path || !out) {
        SDL_free(path);
        free(out);
        return;
    }
    memcpy(out, CHANGES_MAGIC, head);
    for (off = 0; off < NG_FLASH_IMAGE_SIZE; off += CHANGES_BLOCK) {
        const u8 *now = flash_block_contents(m, off);
        if (!memcmp(now, installed + off, CHANGES_BLOCK)) {
            continue;
        }
        out[n] = (u8)off;
        out[n + 1] = (u8)(off >> 8);
        out[n + 2] = (u8)(off >> 16);
        out[n + 3] = (u8)(off >> 24);
        memcpy(out + n + 4, now, CHANGES_BLOCK);
        n += rec;
    }
    if (n == head) {
        SDL_RemovePath(path);
    } else if (!SDL_SaveFile(path, out, n)) {
        fprintf(stderr, "cannot write %s: %s\n", path, SDL_GetError());
    } else {
        ng_log(NG_LOG_INFO, "flash changes kept in %s: %lu blocks", path,
               (unsigned long)((n - head) / rec));
    }
    free(out);
    SDL_free(path);
}

/* Writes the LCD picture to a BMP file. */
static void save_screenshot(NgMachine *m, const char *path)
{
    SDL_Surface *s = SDL_CreateSurfaceFrom(NG_LCD_W, NG_LCD_H,
                                           m->asic.lcd_bits == 16 ? SDL_PIXELFORMAT_RGB565 : SDL_PIXELFORMAT_XRGB4444,
                                           m->framebuffer, NG_LCD_W * 2);
    if (!s || !SDL_SaveBMP(s, path)) {
        fprintf(stderr, "cannot save %s: %s\n", path, SDL_GetError());
    } else {
        printf("screen saved to %s\n", path);
    }
    SDL_DestroySurface(s);
}

/* The host's local time in seconds since 1970, for the phone's clock. */
static unsigned long long host_local_seconds(void)
{
    SDL_Time now;
    SDL_DateTime dt;
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &dt, true)) {
        return 0;
    }
    return (unsigned long long)(SDL_NS_TO_SECONDS(now) + dt.utc_offset);
}

/* Host local date and time, for --sync-time. */
static int host_local_datetime(int *year, int *month, int *day,
                               int *hour, int *minute, int *second)
{
    SDL_Time now;
    SDL_DateTime dt;
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &dt, true)) {
        return 0;
    }
    *year = dt.year;
    *month = dt.month;
    *day = dt.day;
    *hour = dt.hour;
    *minute = dt.minute;
    *second = dt.second;
    return 1;
}

static int cmd_run(int argc, char **argv)
{
    NgHostOptions opt;
    NgCardSlot slot;
    const char *app_dir = NULL, *imei_arg = NULL, *cid_arg = NULL, *shot = NULL;
    char imei[NG_IMEI_DIGITS + 1], err[160], cid_hex[2 * NG_CID_BYTES + 1], cid_desc[160];
    u8 base_cid[NG_CID_BYTES];
    int i, trace = 0, lenient = 0, code, from_rom, fresh = 0, writable = 0, verbose = 0, cid_fixed = 0;
    int no_sim = 0, sync_time = 0, interpreter = 0;
    u64 trace_from = 0;
    u8 *flash, *image;
    NgMachine *m;
    NgCard card;
    NgKeyMap keymap;

    memset(&opt, 0, sizeof opt);
    memset(&slot, 0, sizeof slot);
    memset(&card, 0, sizeof card);
    {
        const char *st = SDL_getenv("NGAGE_SYNC_TIME");
        if (st && *st && strcmp(st, "0") != 0) {
            sync_time = 1;
        }
    }
    ng_keymap_load(&keymap, ng_data_dir());
    opt.keymap = &keymap;
    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--debug-window")) {
            debug_window_open();
            break;
        }
    }
    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--headless")) {
            opt.headless = 1;
        } else if (!strcmp(argv[i], "--trace")) {
            trace = 1;
        } else if (!strcmp(argv[i], "--trace-from") && i + 1 < argc) {
            trace = 1;
            trace_from = strtoull(argv[++i], NULL, 0);
        } else if (!strcmp(argv[i], "--verbose")) {
            verbose = 1;
        } else if (!strcmp(argv[i], "--interpreter")) {
            interpreter = 1;
        } else if (!strcmp(argv[i], "--lenient")) {
            lenient = 1;
        } else if (!strcmp(argv[i], "--fresh")) {
            fresh = 1;
        } else if (!strcmp(argv[i], "--mmc-writable")) {
            writable = 1;
        } else if (!strcmp(argv[i], "--no-sim")) {
            no_sim = 1;
        } else if (!strcmp(argv[i], "--sync-time")) {
            sync_time = 1;
        } else if (!strcmp(argv[i], "--debug-window")) {
            /* The console was opened before option parsing. */
        } else if (!strcmp(argv[i], "--fullscreen")) {
            opt.fullscreen = 1;
        } else if (!strcmp(argv[i], "--lcd-only")) {
            opt.lcd_only = 1;
        } else if (!strcmp(argv[i], "--lcd-fit")) {
            opt.lcd_fit = 1;
        } else if (!strcmp(argv[i], "--filter") && i + 1 < argc) {
            int f = ng_filter_parse(argv[++i]);
            if (f < 0) {
                fprintf(stderr, "unknown screen filter \"%s\"\n", argv[i]);
                return 1;
            }
            opt.filter = (NgScreenFilter)f;
        } else if (!strcmp(argv[i], "--cycles") && i + 1 < argc) {
            opt.max_cycles = strtoull(argv[++i], NULL, 0);
        } else if (!strcmp(argv[i], "--scale") && i + 1 < argc) {
            opt.scale = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--imei") && i + 1 < argc) {
            imei_arg = argv[++i];
        } else if (!strcmp(argv[i], "--cid") && i + 1 < argc) {
            cid_arg = argv[++i];
        } else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) {
            shot = argv[++i];
        } else if (!strcmp(argv[i], "--wav") && i + 1 < argc) {
            opt.wav = argv[++i];
        } else if (!strcmp(argv[i], "--card-toggle") && i + 1 < argc) {
            if (opt.card_toggles >= NG_HOST_CARD_TOGGLES) {
                fprintf(stderr, "too many --card-toggle options (max %d)\n", NG_HOST_CARD_TOGGLES);
                return 1;
            }
            opt.card_toggle_at[opt.card_toggles++] = strtoull(argv[++i], NULL, 0);
        } else if (!strcmp(argv[i], "--press") && i + 2 < argc) {
            int k;
            if (opt.presses >= NG_HOST_PRESSES) {
                fprintf(stderr, "too many --press options (max %d)\n", NG_HOST_PRESSES);
                return 1;
            }
            opt.press_at[opt.presses] = strtoull(argv[++i], NULL, 0);
            for (k = 0; k < NG_KEY_COUNT && strcmp(ng_key_name((NgKey)k), argv[i + 1]); k++) {
            }
            if (k == NG_KEY_COUNT) {
                fprintf(stderr, "unknown key \"%s\"\n", argv[i + 1]);
                return 1;
            }
            opt.press_key[opt.presses++] = k;
            i++;
        } else if (argv[i][0] == '-' && argv[i][1] == '-') {
            usage();
            return 1;
        } else if (!app_dir) {
            app_dir = argv[i];
        } else {
            usage();
            return 1;
        }
    }
    /* No card argument: the phone boots with an empty MMC slot; F9 in the
     * window then opens the card attach dialog. */
    if (app_dir) {
        if (!ng_card_load(&card, app_dir, err, (int)sizeof err) ||
            !ng_card_build(&card, err, (int)sizeof err)) {
            fprintf(stderr, "%s\n", err);
            ng_card_free(&card);
            return 1;
        }
        if (writable && (card.is_zip || card.is_image)) {
            ng_log(NG_LOG_WARN, "--mmc-writable: %s is a %s, which is never written", app_dir,
                   card.is_zip ? "zip file" : "card image");
        }
    }
    if (imei_arg) {
        if (!ng_imei_parse(imei_arg, imei, err, (int)sizeof err)) {
            fprintf(stderr, "%s is not an IMEI: %s\n", imei_arg, err);
            ng_card_free(&card);
            return 1;
        }
    } else if (!load_imei(imei)) {
        ng_card_free(&card);
        return 1;
    }
    if (cid_arg) {
        if (!ng_cid_parse(cid_arg, base_cid, err, (int)sizeof err)) {
            fprintf(stderr, "%s is not a CID: %s\n", cid_arg, err);
            ng_card_free(&card);
            return 1;
        }
        cid_fixed = 1;
    } else if (!load_cid(base_cid)) {
        ng_card_free(&card);
        return 1;
    }
    ng_card_slot_init(&slot, base_cid, cid_fixed, writable);
    if (app_dir) {
        ng_card_slot_adopt(&slot, &card);
    }
    flash = load_installed_flash(&from_rom);
    if (!flash) {
        ng_card_slot_free(&slot);
        return 1;
    }

    image = (u8 *)malloc(NG_FLASH_IMAGE_SIZE);
    m = (NgMachine *)malloc(sizeof *m);
    if (image) {
        memcpy(image, flash, NG_FLASH_IMAGE_SIZE);
        if (!fresh) {
            load_flash_changes(image);
        }
    }
    if (!image || !m || !ng_machine_init(m, image)) {
        SDL_free(flash);
        free(image);
        free(m);
        ng_card_slot_free(&slot);
        return 1;
    }
    free(image);
    if (from_rom) {
        ng_log(NG_LOG_WARN, "running a SYM.ROM dump: only the first flash chip is filled; "
                            "install the firmware files for a complete phone");
    }
    load_installed_adsp(m);
    ng_asic_set_sim_absent(&m->asic, no_sim);
    memcpy(m->imei, imei, sizeof m->imei);
    if (sync_time) {
        int year, month, day, hour, minute, second;
        if (host_local_datetime(&year, &month, &day, &hour, &minute, &second) &&
            ng_machine_sync_host_time(m, year, month, day, hour, minute, second)) {
            /* ng_machine_sync_host_time set the UEM RTC time of day. */
        } else {
            fprintf(stderr, "host time sync could not be applied; using the default RTC\n");
            m->asic.rtc_start = host_local_seconds();
        }
    } else {
        m->asic.rtc_start = host_local_seconds();
    }
    m->card_inserted = 0;
    if (slot.loaded && !ng_card_slot_apply(&slot, m, err, (int)sizeof err)) {
        fprintf(stderr, "%s\n", err);
        SDL_free(flash);
        ng_machine_free(m);
        free(m);
        ng_card_slot_free(&slot);
        return 1;
    }
    opt.card_slot = &slot;
    m->cpu.trace = trace;
    m->cpu.trace_from = trace_from;
    m->cpu.strict = !lenient;
    if (trace) {
        ng_log_set_level(NG_LOG_TRACE);
    } else if (verbose) {
        ng_log_set_level(NG_LOG_DEBUG);
    }
    if (!interpreter && !trace && !arm_set_engine(&m->cpu, ARM_ENGINE_JIT)) {
        ng_log(NG_LOG_INFO, "no machine code on this computer: the interpreter runs the phone's code");
    }
    ng_log(NG_LOG_INFO, "IMEI %s", m->imei);
    ng_cid_format(m->mmc_cid, cid_hex, cid_desc, (int)sizeof cid_desc);
    ng_log(NG_LOG_INFO, "memory card CID %s (%s)", cid_hex, cid_desc);

    code = ng_host_run(m, &opt);
    if (shot) {
        save_screenshot(m, shot);
    }
    if (!fresh) {
        save_flash_changes(m, flash);
    }
    if (!ng_card_slot_save(&slot, err, (int)sizeof err)) {
        ng_log(NG_LOG_WARN, "memory card not written back: %s", err);
    }
    SDL_free(flash);
    ng_machine_free(m);
    free(m);
    ng_card_slot_free(&slot);
    return code;
}

int main(int argc, char **argv)
{
    ng_log_set_sink(log_sink);
    if (!ng_data_dir_parse_args(&argc, argv)) {
        return 1;
    }
    if (argc < 2) {
        usage();
        return 1;
    }
    if (!strcmp(argv[1], "install") && argc >= 3) {
        return cmd_install(argc - 2, argv + 2);
    }
    if (!strcmp(argv[1], "info") && argc == 2) {
        return cmd_info();
    }
    if (!strcmp(argv[1], "adsp")) {
        return cmd_adsp(argc - 2, argv + 2);
    }
    if (!strcmp(argv[1], "run")) {
        return cmd_run(argc - 2, argv + 2);
    }
    if (!strcmp(argv[1], "keys") && argc == 2) {
        NgKeyMap keymap;
        ng_keymap_load(&keymap, ng_data_dir());
        ng_input_print_layout(&keymap);
        return 0;
    }
    if (!strcmp(argv[1], "imei") && argc <= 3) {
        return cmd_imei(argc == 3 ? argv[2] : NULL);
    }
    if (!strcmp(argv[1], "cid") && argc <= 3) {
        return cmd_cid(argc == 3 ? argv[2] : NULL);
    }
    usage();
    return 1;
}
