#include "host.h"
#include "input.h"
#include "log.h"

#include <SDL3/SDL.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "frame_png.h"

#define FRAME_W 640
#define FRAME_H 480

/* Host frame period: events, keys and the screen are handled this often,
 * however slow the emulation. */
#define HOST_FRAME_NS (1000000000ull / 60u)
/* Most emulated time the host owes the guest. When the emulation runs
 * slower than the phone, older debt is dropped: the guest's time runs
 * slower than wall-clock time instead of the window stalling to catch up. */
#define MAX_LAG_NS (HOST_FRAME_NS * 2u)

/* Loads the device bezel and finds the magenta area the LCD goes into. */
static SDL_Texture *load_frame(SDL_Renderer *ren, SDL_FRect *screen)
{
    SDL_Surface *png = SDL_LoadPNG_IO(SDL_IOFromConstMem(frame_png, sizeof frame_png), true);
    SDL_Surface *rgba;
    SDL_Texture *tex;
    int x, y, x0 = FRAME_W, y0 = FRAME_H, x1 = -1, y1 = -1;
    if (!png) {
        ng_log(NG_LOG_WARN, "frame: %s", SDL_GetError());
        return NULL;
    }
    rgba = SDL_ConvertSurface(png, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(png);
    if (!rgba) {
        return NULL;
    }
    for (y = 0; y < rgba->h; y++) {
        const Uint8 *row = (const Uint8 *)rgba->pixels + y * rgba->pitch;
        for (x = 0; x < rgba->w; x++) {
            const Uint8 *p = row + x * 4;
            if (p[0] == 255 && p[1] == 0 && p[2] == 255) {
                if (x < x0) {
                    x0 = x;
                }
                if (x > x1) {
                    x1 = x;
                }
                if (y < y0) {
                    y0 = y;
                }
                if (y > y1) {
                    y1 = y;
                }
            }
        }
    }
    if (x1 < 0) {
        ng_log(NG_LOG_WARN, "frame: no magenta screen area found");
        x0 = (FRAME_W - NG_LCD_W) / 2;
        y0 = (FRAME_H - NG_LCD_H) / 2;
        x1 = x0 + NG_LCD_W - 1;
        y1 = y0 + NG_LCD_H - 1;
    }
    screen->x = (float)x0;
    screen->y = (float)y0;
    screen->w = (float)(x1 - x0 + 1);
    screen->h = (float)(y1 - y0 + 1);
    tex = SDL_CreateTextureFromSurface(ren, rgba);
    SDL_DestroySurface(rgba);
    if (tex) {
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    }
    return tex;
}

/* ---- sound: played in the window, and kept in a WAV file on request ---- */

typedef struct Sound
{
    SDL_AudioStream *play;
    SDL_IOStream *wav;
    Uint32 wav_bytes;
} Sound;

/* Most sound queued for the device before it is dropped, in bytes. */
#define SOUND_MAX_QUEUED ((int)(NG_AUDIO_HZ / 4u) * 2)
/* Keep a little silence queued so brief slow moments do not crackle. */
#define SOUND_LOW  ((int)(NG_AUDIO_HZ / 50u) * 2)
#define SOUND_LEAD ((int)(NG_AUDIO_HZ / 10u) * 2)

static void put_le(Uint8 *p, Uint32 v, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        p[i] = (Uint8)(v >> (8 * i));
    }
}

/* The 44-byte header of a 16-bit mono PCM WAV file of data bytes. */
static void wav_header(Uint8 *h, Uint32 data)
{
    SDL_memcpy(h, "RIFF\0\0\0\0WAVEfmt ", 16);
    put_le(h + 4, 36u + data, 4);
    put_le(h + 16, 16, 4);
    put_le(h + 20, 1, 2); /* PCM */
    put_le(h + 22, 1, 2); /* mono */
    put_le(h + 24, NG_AUDIO_HZ, 4);
    put_le(h + 28, NG_AUDIO_HZ * 2u, 4);
    put_le(h + 32, 2, 2);
    put_le(h + 34, 16, 2);
    SDL_memcpy(h + 36, "data", 4);
    put_le(h + 40, data, 4);
}

static void sound_open(Sound *snd, const NgHostOptions *opt, int play)
{
    SDL_zerop(snd);
    if (opt->wav) {
        Uint8 h[44];
        snd->wav = SDL_IOFromFile(opt->wav, "wb");
        wav_header(h, 0);
        if (!snd->wav || SDL_WriteIO(snd->wav, h, sizeof h) != sizeof h) {
            ng_log(NG_LOG_WARN, "%s: %s", opt->wav, SDL_GetError());
        }
    }
    if (play) {
        SDL_AudioSpec spec;
        spec.format = SDL_AUDIO_S16;
        spec.channels = 1;
        spec.freq = (int)NG_AUDIO_HZ;
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO) ||
            !(snd->play = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL))) {
            ng_log(NG_LOG_WARN, "no sound: %s", SDL_GetError());
        } else {
            SDL_ResumeAudioStreamDevice(snd->play);
        }
    }
}

/* Moves the sound made so far to the device and the file. */
static void sound_pump(Sound *snd, NgMachine *m)
{
    s16 buf[1024];
    int n;
    while ((n = ng_machine_audio(m, buf, (int)SDL_arraysize(buf))) > 0) {
        if (snd->play) {
            int queued = SDL_GetAudioStreamQueued(snd->play);
            if (queued > SOUND_MAX_QUEUED) {
                SDL_ClearAudioStream(snd->play);
            } else if (queued >= 0 && queued < SOUND_LOW) {
                static const s16 silence[SOUND_LEAD / 2] = { 0 };
                SDL_PutAudioStreamData(snd->play, silence, (SOUND_LEAD - queued) & ~1);
            }
            SDL_PutAudioStreamData(snd->play, buf, n * (int)sizeof buf[0]);
        }
        if (snd->wav) {
            Uint8 le[2 * SDL_arraysize(buf)];
            int i;
            for (i = 0; i < n; i++) {
                put_le(le + 2 * i, (Uint16)buf[i], 2);
            }
            snd->wav_bytes += (Uint32)SDL_WriteIO(snd->wav, le, (size_t)n * 2u);
        }
    }
}

static void sound_close(Sound *snd, NgMachine *m)
{
    sound_pump(snd, m);
    if (snd->play) {
        SDL_DestroyAudioStream(snd->play);
    }
    if (snd->wav) {
        Uint8 h[44];
        wav_header(h, snd->wav_bytes);
        if (SDL_SeekIO(snd->wav, 0, SDL_IO_SEEK_SET) != 0 || SDL_WriteIO(snd->wav, h, sizeof h) != sizeof h) {
            ng_log(NG_LOG_WARN, "WAV file: %s", SDL_GetError());
        }
        SDL_CloseIO(snd->wav);
    }
}

static const char *stop_name(ArmStop s)
{
    switch (s) {
    case ARM_STOP_BUS_FAULT:
        return "unmapped physical access";
    case ARM_STOP_UNSUPPORTED:
        return "guest used a feature that is not modelled yet";
    case ARM_STOP_BREAK:
        return "breakpoint";
    case ARM_STOP_POWER_OFF:
        return "the phone switched off";
    default:
        return "stopped";
    }
}

static int report_stop(NgMachine *m, ArmStop s)
{
    if (s == ARM_STOP_POWER_OFF) {
        /* The UEM cut the supplies: the display goes dark. Not a fault. */
        SDL_memset(m->framebuffer, 0, sizeof m->framebuffer);
        ng_log(NG_LOG_INFO, "the phone switched off at cycle %llu", (unsigned long long)m->cpu.cycles);
        return 0;
    }
    ng_log(NG_LOG_ERROR, "emulation stopped: %s", stop_name(s));
    arm_dump(&m->cpu);
    return 2;
}

/* The keys --press holds at cycle now, and the cycle that changes next
 * (or ~0). Presses last NG_HOST_PRESS_US at the CPU's top speed. */
static u32 pressed_keys(const NgHostOptions *opt, u64 now, u64 *next)
{
    const u64 hold = (u64)NG_CPU_MAX_HZ / 1000000u * NG_HOST_PRESS_US;
    u32 keys = 0;
    int k;
    *next = ~(u64)0;
    for (k = 0; k < opt->presses; k++) {
        u64 on = opt->press_at[k], off = on + hold;
        if (now >= on && now < off) {
            keys |= NG_KEY_BIT(opt->press_key[k]);
        }
        if (on > now && on < *next) {
            *next = on;
        }
        if (off > now && off < *next) {
            *next = off;
        }
    }
    return keys;
}

/* Applies scripted card toggles whose cycle has come; returns the cycle of
 * the next one (~0 if none). */
static u64 card_toggles_due(NgMachine *m, const NgHostOptions *opt, int *done)
{
    while (*done < opt->card_toggles && m->cpu.cycles >= opt->card_toggle_at[*done]) {
        int in = ng_machine_card_toggle(m);
        ng_log(NG_LOG_INFO, "card toggle at cycle %llu: %s",
               (unsigned long long)opt->card_toggle_at[*done], in ? "inserted" : "ejected");
        (*done)++;
    }
    return *done < opt->card_toggles ? opt->card_toggle_at[*done] : ~(u64)0;
}

static int run_headless(NgMachine *m, const NgHostOptions *opt)
{
    u64 left = opt->max_cycles ? opt->max_cycles : (u64)NG_CPU_MAX_HZ * 10u;
    int toggles_done = 0;
    Sound snd;
    sound_open(&snd, opt, 0);
    while (left) {
        u64 slice = left < 1000000u ? left : 1000000u;
        u64 before = m->cpu.cycles, next_toggle, next_press, next, done;
        u32 keys;
        ArmStop s;
        next_toggle = card_toggles_due(m, opt, &toggles_done);
        keys = pressed_keys(opt, before, &next_press);
        if (keys != m->keys) {
            ng_log(NG_LOG_INFO, "keys %08X at cycle %llu", (unsigned)keys,
                   (unsigned long long)before);
            ng_machine_set_keys(m, keys);
        }
        next = next_toggle < next_press ? next_toggle : next_press;
        if (next != ~(u64)0 && next > before && next - before < slice) {
            slice = next - before;
        }
        s = ng_machine_run(m, slice);
        done = m->cpu.cycles - before;
        sound_pump(&snd, m);
        if (s != ARM_STOP_BUDGET) {
            sound_close(&snd, m);
            return report_stop(m, s);
        }
        left = done >= left ? 0 : left - done;
    }
    sound_close(&snd, m);
    ng_log(NG_LOG_INFO, "ran %llu cycles", (unsigned long long)m->cpu.cycles);
    arm_dump(&m->cpu);
    return 0;
}

/* ---- runtime MMC attachment (F9 when the slot is empty) ---- */

/* The native Windows common file/folder dialogs follow the app's preferred
 * mode. SDL starts it as AllowDark; force dark while one of our dialogs is
 * open so they stay dark even when Windows itself is in light mode. */
static void dark_native_dialog(int on)
{
#ifdef _WIN32
    HMODULE uxtheme = LoadLibraryA("uxtheme.dll");
    if (uxtheme) {
        typedef int(WINAPI * SetPreferredAppModeFn)(int);
        SetPreferredAppModeFn fn = (SetPreferredAppModeFn)(void *)GetProcAddress(uxtheme, MAKEINTRESOURCEA(135));
        if (fn) {
            fn(on ? 2 : 1); /* ForceDark : AllowDark */
        }
        FreeLibrary(uxtheme);
    }
#else
    (void)on;
#endif
}

/* Text in the dark dialog, at 1x or 2x the 8x8 debug font. */
static void dark_text(SDL_Renderer *ren, float x, float y, int scale, const char *text)
{
    if (scale == 1) {
        SDL_RenderDebugText(ren, x, y, text);
    } else {
        SDL_SetRenderScale(ren, (float)scale, (float)scale);
        SDL_RenderDebugText(ren, x / (float)scale, y / (float)scale, text);
        SDL_SetRenderScale(ren, 1.0f, 1.0f);
    }
}

static void dark_fill(SDL_Renderer *ren, float x, float y, float w, float h, Uint8 r, Uint8 g, Uint8 b)
{
    SDL_FRect rc = { x, y, w, h };
    SDL_SetRenderDrawColor(ren, r, g, b, 255);
    SDL_RenderFillRect(ren, &rc);
}

static void dark_frame(SDL_Renderer *ren, float x, float y, float w, float h, Uint8 r, Uint8 g, Uint8 b)
{
    SDL_FRect rc = { x, y, w, h };
    SDL_SetRenderDrawColor(ren, r, g, b, 255);
    SDL_RenderRect(ren, &rc);
}

static int dark_wrap(const char *text, char lines[][48], int max_lines, int width)
{
    int n = 0, len = 0;
    const char *p = text;
    if (max_lines <= 0) {
        return 0;
    }
    lines[0][0] = 0;
    while (*p && n < max_lines) {
        if (*p == '\n') {
            lines[n][len] = 0;
            n++;
            len = 0;
            p++;
            if (n < max_lines) {
                lines[n][0] = 0;
            }
            continue;
        }
        while (*p == ' ') {
            p++;
        }
        if (!*p || *p == '\n') {
            continue;
        }
        {
            const char *w = p;
            size_t wl;
            while (*p && *p != ' ' && *p != '\n') {
                p++;
            }
            wl = (size_t)(p - w);
            if (wl > (size_t)width) {
                wl = (size_t)width;
            }
            if (len > 0 && len + 1 + (int)wl > width) {
                lines[n][len] = 0;
                n++;
                len = 0;
                if (n >= max_lines) {
                    break;
                }
                lines[n][0] = 0;
            }
            if (len > 0) {
                lines[n][len++] = ' ';
            }
            SDL_memcpy(lines[n] + len, w, wl);
            len += (int)wl;
            lines[n][len] = 0;
        }
    }
    if (n < max_lines && (len > 0 || n == 0)) {
        n++;
    }
    return n;
}

/* A modal dark dialog drawn in the emulator's own window. In the small
 * LCD-only view it switches to a compact 1x layout with stacked buttons so
 * the whole dialog fits inside the 176x208 screen. Returns the chosen button
 * index, or cancel_button on Escape/window close. */
static int dark_dialog(SDL_Renderer *ren, SDL_Window *win, int view_w, int view_h, const char *title,
                       const char *message, const char *const *labels, int nbuttons, int default_button,
                       int cancel_button)
{
    const int compact = view_w < 400 || view_h < 300;
    const int scale = compact ? 1 : 2;
    const int char_w = 8 * scale;
    const int line_h = compact ? 10 : 22;
    const int title_h = compact ? 20 : 48;
    const int text_top = compact ? title_h + 4 : 64;
    const int pad = compact ? 6 : 22;
    const int btn_h = compact ? 18 : 36;
    const int btn_gap = compact ? 3 : 16;
    const int border = compact ? 1 : 2;
    int panel_w = compact ? view_w - 8 : 620;
    int panel_x = (view_w - panel_w) / 2;
    int max_chars = (panel_w - 2 * pad) / char_w;
    char lines[14][48];
    SDL_FRect rects[4];
    int widths[4], xs[4];
    int nlines, total = 0, i, panel_h, panel_y, buttons_top, buttons_h, focus, hover = -1, result = -1;

    if (max_chars < 1) {
        max_chars = 1;
    }
    if (max_chars > 47) {
        max_chars = 47;
    }
    nlines = dark_wrap(message, lines, compact ? 11 : 14, max_chars);
    if (nbuttons < 1) {
        nbuttons = 1;
    }
    if (nbuttons > 4) {
        nbuttons = 4;
    }
    if (default_button < 0 || default_button >= nbuttons) {
        default_button = 0;
    }
    if (cancel_button < 0 || cancel_button >= nbuttons) {
        cancel_button = nbuttons - 1;
    }
    focus = default_button;
    if (compact) {
        for (i = 0; i < nbuttons; i++) {
            widths[i] = panel_w - 2 * pad;
            xs[i] = panel_x + pad;
        }
        buttons_top = text_top + nlines * line_h + 4;
        buttons_h = nbuttons * btn_h + (nbuttons - 1) * btn_gap;
    } else {
        int gap = btn_gap;
        for (i = 0; i < nbuttons; i++) {
            int tw = (int)SDL_strlen(labels[i]) * char_w;
            widths[i] = tw + 24;
            if (widths[i] < 96) {
                widths[i] = 96;
            }
            total += widths[i];
        }
        if (nbuttons > 1) {
            total += (nbuttons - 1) * gap;
        }
        if (total > panel_w - 2 * pad && nbuttons > 1) {
            gap = (panel_w - 2 * pad - (total - (nbuttons - 1) * btn_gap)) / (nbuttons - 1);
            if (gap < 4) {
                gap = 4;
            }
            total = 0;
            for (i = 0; i < nbuttons; i++) {
                total += widths[i];
            }
            total += (nbuttons - 1) * gap;
        }
        {
            int x = panel_x + (panel_w - total) / 2;
            for (i = 0; i < nbuttons; i++) {
                xs[i] = x;
                x += widths[i] + gap;
            }
        }
        buttons_top = text_top + nlines * line_h + 14;
        buttons_h = btn_h;
    }
    panel_h = buttons_top + buttons_h + (compact ? 6 : 20);
    if (panel_h > view_h - 4 && view_h > 4) {
        panel_h = view_h - 4;
    }
    panel_y = (view_h - panel_h) / 2;
    if (panel_y < 2) {
        panel_y = 2;
    }
    for (i = 0; i < nbuttons; i++) {
        rects[i].x = (float)xs[i];
        rects[i].y = (float)(panel_y + buttons_top + (compact ? i * (btn_h + btn_gap) : 0));
        rects[i].w = (float)widths[i];
        rects[i].h = (float)btn_h;
    }
    SDL_RaiseWindow(win);

    while (result < 0) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                SDL_Event q = ev;
                SDL_PushEvent(&q);
                result = cancel_button;
                break;
            }
            if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                if (ev.key.scancode == SDL_SCANCODE_LEFT || ev.key.scancode == SDL_SCANCODE_UP ||
                    (ev.key.scancode == SDL_SCANCODE_TAB && (ev.key.mod & SDL_KMOD_SHIFT))) {
                    focus = (focus + nbuttons - 1) % nbuttons;
                } else if (ev.key.scancode == SDL_SCANCODE_RIGHT || ev.key.scancode == SDL_SCANCODE_DOWN ||
                           ev.key.scancode == SDL_SCANCODE_TAB) {
                    focus = (focus + 1) % nbuttons;
                } else if (ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER ||
                           ev.key.scancode == SDL_SCANCODE_SPACE) {
                    result = focus;
                    break;
                } else if (ev.key.scancode == SDL_SCANCODE_ESCAPE) {
                    result = cancel_button;
                    break;
                }
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION || ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                SDL_Event ce = ev;
                if (SDL_ConvertEventToRenderCoordinates(ren, &ce)) {
                    float mx = (ev.type == SDL_EVENT_MOUSE_MOTION) ? ce.motion.x : ce.button.x;
                    float my = (ev.type == SDL_EVENT_MOUSE_MOTION) ? ce.motion.y : ce.button.y;
                    hover = -1;
                    for (i = 0; i < nbuttons; i++) {
                        if (mx >= rects[i].x && mx < rects[i].x + rects[i].w &&
                            my >= rects[i].y && my < rects[i].y + rects[i].h) {
                            hover = i;
                            break;
                        }
                    }
                    if (hover >= 0 && ev.type == SDL_EVENT_MOUSE_MOTION) {
                        focus = hover;
                    }
                    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ce.button.button == SDL_BUTTON_LEFT && hover >= 0) {
                        result = hover;
                        break;
                    }
                }
            }
        }
        if (result >= 0) {
            break;
        }
        /* backdrop */
        SDL_SetRenderDrawColor(ren, 12, 14, 18, 255);
        SDL_RenderClear(ren);
        /* panel and title bar */
        dark_fill(ren, (float)(panel_x - border), (float)(panel_y - border),
                  (float)(panel_w + 2 * border), (float)(panel_h + 2 * border), 70, 79, 94);
        dark_fill(ren, (float)panel_x, (float)panel_y, (float)panel_w, (float)panel_h, 30, 33, 40);
        dark_fill(ren, (float)panel_x, (float)panel_y, (float)panel_w, (float)title_h, 38, 43, 52);
        dark_fill(ren, (float)panel_x, (float)(panel_y + title_h - border), (float)panel_w, (float)border,
                  59, 130, 246);
        /* title and message */
        SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
        dark_text(ren, (float)(panel_x + pad), (float)(panel_y + (compact ? 6 : 16)), scale, title);
        SDL_SetRenderDrawColor(ren, 203, 213, 225, 255);
        for (i = 0; i < nlines; i++) {
            dark_text(ren, (float)(panel_x + pad), (float)(panel_y + text_top + i * line_h), scale, lines[i]);
        }
        /* buttons */
        for (i = 0; i < nbuttons; i++) {
            int focused = (i == focus) || (i == hover);
            int tw = (int)SDL_strlen(labels[i]) * char_w;
            SDL_FRect r = rects[i];
            if (focused) {
                dark_fill(ren, r.x, r.y, r.w, r.h, 37, 99, 235);
                dark_frame(ren, r.x, r.y, r.w, r.h, 147, 197, 253);
            } else {
                dark_fill(ren, r.x, r.y, r.w, r.h, 45, 50, 60);
                dark_frame(ren, r.x, r.y, r.w, r.h, 86, 96, 112);
            }
            SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
            dark_text(ren, r.x + (r.w - (float)tw) / 2.0f, r.y + (r.h - 8.0f * (float)scale) / 2.0f, scale,
                      labels[i]);
        }
        SDL_RenderPresent(ren);
        SDL_Delay(10);
    }
    return result;
}

static void dark_message(SDL_Renderer *ren, SDL_Window *win, int view_w, int view_h, const char *message)
{
    static const char *const buttons[] = { "OK" };
    dark_dialog(ren, win, view_w, view_h, "Insert MMC card", message, buttons, 1, 0, 0);
}

typedef struct CardDialog
{
    SDL_AtomicInt done;
    char *path;
    char error[256];
} CardDialog;

static void SDLCALL card_path_selected(void *userdata, const char *const *files, int filter)
{
    CardDialog *dialog = (CardDialog *)userdata;
    (void)filter;
    if (!files) {
        const char *error = SDL_GetError();
        SDL_strlcpy(dialog->error, *error ? error : "the file dialog failed", sizeof dialog->error);
    } else if (files[0]) {
        dialog->path = SDL_strdup(files[0]);
        if (!dialog->path) {
            SDL_strlcpy(dialog->error, "out of memory", sizeof dialog->error);
        }
    }
    SDL_SetAtomicInt(&dialog->done, 1);
}

/* Opens the native Windows file or folder dialog and waits for its choice.
 * Returns NULL when cancelled or on error (error has the reason). */
static char *choose_card_path(SDL_Window *win, int folder, char *error, size_t errorlen)
{
    static const SDL_DialogFileFilter filters[] = {
        { "AaruFormat image", "aaruf;aaru" },
        { "All files", "*" },
    };
    CardDialog dialog = { 0 };
    error[0] = 0;
    dark_native_dialog(1);
    if (folder) {
        SDL_ShowOpenFolderDialog(card_path_selected, &dialog, win, NULL, false);
    } else {
        SDL_ShowOpenFileDialog(card_path_selected, &dialog, win, filters, 2, NULL, false);
    }
    while (!SDL_GetAtomicInt(&dialog.done)) {
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    dark_native_dialog(0);
    if (dialog.error[0]) {
        SDL_strlcpy(error, dialog.error, errorlen);
    }
    return dialog.path;
}

static int choose_card_kind(SDL_Renderer *ren, SDL_Window *win, int view_w, int view_h)
{
    static const char *const buttons[] = { "Aaruf image...", "Folder...", "Cancel" };
    const int compact = view_w < 400 || view_h < 300;
    const char *message = compact
                              ? "MMC slot is empty.\n"
                                "Attach AaruFormat image (.aaruf) or a folder.\n"
                                "Up to 1 GB."
                              : "The MMC slot is empty.\n"
                                "Attach an AaruFormat image (.aaruf)\n"
                                "or a folder as the memory card.\n"
                                "Up to 1 GB.";
    return dark_dialog(ren, win, view_w, view_h, "Insert MMC card", message, buttons, 3, 0, 2);
}

static void hot_insert_card(NgMachine *m, const NgHostOptions *opt, SDL_Window *win, SDL_Renderer *ren,
                            int view_w, int view_h)
{
    NgCardSlot *slot = opt->card_slot;
    int lcd = opt->lcd_only || opt->lcd_fit;
    int kind;
    char err[256] = "", *path = NULL;

    if (lcd) {
        SDL_ShowCursor();
    }
    if (!slot) {
        ng_log(NG_LOG_WARN, "F9: no card slot to attach a card to");
        goto done;
    }
    kind = choose_card_kind(ren, win, view_w, view_h);
    if (kind != 0 && kind != 1) {
        ng_log(NG_LOG_INFO, "F9: memory card insertion cancelled");
        goto done;
    }
    path = choose_card_path(win, kind == 1, err, sizeof err);
    if (!path) {
        if (err[0]) {
            ng_log(NG_LOG_WARN, "F9: file dialog: %s", err);
            dark_message(ren, win, view_w, view_h, err);
        } else {
            ng_log(NG_LOG_INFO, "F9: memory card insertion cancelled");
        }
        goto done;
    }
    if (!ng_card_slot_load(slot, m, path, NG_CARDSLOT_HOT_MAX_BYTES, err, sizeof err)) {
        ng_log(NG_LOG_WARN, "F9: cannot attach %s: %s", path, err);
        dark_message(ren, win, view_w, view_h, err);
    } else {
        ng_log(NG_LOG_INFO, "F9: memory card attached from %s", path);
    }
done:
    SDL_free(path);
    if (lcd) {
        SDL_HideCursor();
    }
}

#define NG_FILTER_MAX_BANDS 8

typedef struct FilterJob
{
    NgScreenFilter filter;
    const uint16_t *src;
    int src_w, src_h, scale, rgb565;
    uint8_t *dst;
    int row0, row1;
} FilterJob;

typedef struct FilterPool FilterPool;

typedef struct FilterWorker
{
    FilterPool *pool;
    int index;
} FilterWorker;

struct FilterPool
{
    SDL_Mutex *mutex;
    SDL_Condition *start;
    SDL_Condition *done;
    SDL_Thread *threads[NG_FILTER_MAX_BANDS];
    FilterWorker workers[NG_FILTER_MAX_BANDS];
    FilterJob jobs[NG_FILTER_MAX_BANDS];
    int bands;
    int worker_count;
    int generation;
    int pending;
    int stop;
};

static int SDLCALL filter_worker_main(void *data)
{
    FilterWorker *w = (FilterWorker *)data;
    FilterPool *p = w->pool;
    int seen = 0;
    for (;;) {
        FilterJob job;
        SDL_LockMutex(p->mutex);
        while (!p->stop && p->generation == seen) {
            SDL_WaitCondition(p->start, p->mutex);
        }
        if (p->stop) {
            SDL_UnlockMutex(p->mutex);
            break;
        }
        seen = p->generation;
        job = p->jobs[w->index];
        SDL_UnlockMutex(p->mutex);
        ng_filter_apply_rows_fmt(job.filter, job.src, job.src_w, job.src_h, job.dst, job.scale,
                                 job.row0, job.row1, job.rgb565);
        SDL_LockMutex(p->mutex);
        p->pending--;
        if (p->pending == 0) {
            SDL_SignalCondition(p->done);
        }
        SDL_UnlockMutex(p->mutex);
    }
    return 0;
}

static void filter_pool_init(FilterPool *p)
{
    int cores = SDL_GetNumLogicalCPUCores();
    int total, i;
    SDL_memset(p, 0, sizeof *p);
    p->bands = 1;
    if (cores < 1) {
        cores = 1;
    }
    total = cores > NG_FILTER_MAX_BANDS ? NG_FILTER_MAX_BANDS : cores;
    if (total <= 1) {
        return;
    }
    p->mutex = SDL_CreateMutex();
    p->start = SDL_CreateCondition();
    p->done = SDL_CreateCondition();
    if (!p->mutex || !p->start || !p->done) {
        if (p->done) SDL_DestroyCondition(p->done);
        if (p->start) SDL_DestroyCondition(p->start);
        if (p->mutex) SDL_DestroyMutex(p->mutex);
        SDL_memset(p, 0, sizeof *p);
        p->bands = 1;
        return;
    }
    for (i = 1; i < total; i++) {
        p->workers[i].pool = p;
        p->workers[i].index = i;
        p->threads[i] = SDL_CreateThread(filter_worker_main, "ng-filter", &p->workers[i]);
        if (!p->threads[i]) {
            break;
        }
        p->worker_count++;
    }
    p->bands = p->worker_count + 1;
}

static void filter_pool_run(FilterPool *p, NgScreenFilter filter, const uint16_t *src, int sw, int sh,
                            uint8_t *dst, int scale, int rgb565)
{
    int t;
    if (p->worker_count <= 0) {
        ng_filter_apply_rows_fmt(filter, src, sw, sh, dst, scale, 0, sh, rgb565);
        return;
    }
    for (t = 0; t < p->bands; t++) {
        FilterJob *j = &p->jobs[t];
        j->filter = filter;
        j->src = src;
        j->src_w = sw;
        j->src_h = sh;
        j->scale = scale;
        j->rgb565 = rgb565;
        j->dst = dst;
        j->row0 = sh * t / p->bands;
        j->row1 = sh * (t + 1) / p->bands;
    }
    SDL_LockMutex(p->mutex);
    p->pending = p->worker_count;
    p->generation++;
    SDL_BroadcastCondition(p->start);
    SDL_UnlockMutex(p->mutex);
    ng_filter_apply_rows_fmt(filter, src, sw, sh, dst, scale, p->jobs[0].row0, p->jobs[0].row1, rgb565);
    SDL_LockMutex(p->mutex);
    while (p->pending > 0) {
        SDL_WaitCondition(p->done, p->mutex);
    }
    SDL_UnlockMutex(p->mutex);
}

static void filter_pool_destroy(FilterPool *p)
{
    int i;
    if (!p->mutex) {
        return;
    }
    SDL_LockMutex(p->mutex);
    p->stop = 1;
    SDL_BroadcastCondition(p->start);
    SDL_UnlockMutex(p->mutex);
    for (i = 1; i <= p->worker_count; i++) {
        SDL_WaitThread(p->threads[i], NULL);
    }
    SDL_DestroyCondition(p->done);
    SDL_DestroyCondition(p->start);
    SDL_DestroyMutex(p->mutex);
    SDL_memset(p, 0, sizeof *p);
}

int ng_host_run(NgMachine *m, const NgHostOptions *opt)
{
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex, *frame;
    SDL_FRect screen;
    Uint64 start_ns, next_frame_ns, title_ns;
    double emu_ns = 0.0; /* emulated time so far, against start_ns */
    double title_emu_ns = 0.0;
    int scale = opt->scale > 0 ? opt->scale : 1;
    NgScreenFilter filter = opt->filter;
    int cpu_filter = ng_filter_is_cpu(filter);
    SDL_Texture *filter_tex = NULL;
    Uint8 *filter_pixels = NULL;
    int filter_scale = 0;
    int filter_warned = 0;
    FilterPool filter_pool;
    /* LCD-only mode (small displays): no bezel, the picture is the 176x208 LCD. */
    const int lcd = opt->lcd_only || opt->lcd_fit;
    const int view_w = lcd ? NG_LCD_W : FRAME_W;
    const int view_h = lcd ? NG_LCD_H : FRAME_H;
    const SDL_RendererLogicalPresentation fit_mode =
        opt->lcd_fit ? SDL_LOGICAL_PRESENTATION_LETTERBOX : SDL_LOGICAL_PRESENTATION_INTEGER_SCALE;
    int code = 0, running = 1, halted = 0, toggles_done = 0;
    NgInput input;
    Sound snd;

    if (opt->headless) {
        return run_headless(m, opt);
    }

    SDL_memset(&filter_pool, 0, sizeof filter_pool);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        ng_log(NG_LOG_ERROR, "SDL_Init: %s", SDL_GetError());
        return 1;
    }
    if (!SDL_CreateWindowAndRenderer("N-GAGE-QD-emu", view_w * scale, view_h * scale,
                                     SDL_WINDOW_RESIZABLE | (opt->fullscreen ? SDL_WINDOW_FULLSCREEN : 0), &win, &ren)) {
        ng_log(NG_LOG_ERROR, "SDL window: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    /* No vsync: Present must not block the emulation, which paces itself
     * below. */
    SDL_SetRenderVSync(ren, 0);
    if (lcd) {
        SDL_HideCursor();
    }
    /* Whatever the window or screen size: fit the logical view at an integer
     * scale (bezel mode and --lcd-only) or letterboxed (--lcd-fit). */
    if (!SDL_SetRenderLogicalPresentation(ren, view_w, view_h, fit_mode)) {
        ng_log(NG_LOG_ERROR, "render presentation: %s", SDL_GetError());
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    SDL_SetDefaultTextureScaleMode(ren, SDL_SCALEMODE_NEAREST);
    tex = SDL_CreateTexture(ren, m->asic.lcd_bits == 16 ? SDL_PIXELFORMAT_RGB565 : SDL_PIXELFORMAT_XRGB4444,
                            SDL_TEXTUREACCESS_STREAMING, NG_LCD_W, NG_LCD_H);
    SDL_SetTextureScaleMode(tex, filter == NG_FILTER_LINEAR ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    frame = lcd ? NULL : load_frame(ren, &screen);
    if (lcd) {
        screen.x = 0.0f;
        screen.y = 0.0f;
        screen.w = NG_LCD_W;
        screen.h = NG_LCD_H;
    }
    if (cpu_filter) {
        ng_filter_init();
        filter_pool_init(&filter_pool);
    }
    /* Gamepads already plugged in arrive as GAMEPAD_ADDED events too. */
    ng_input_init(&input);
    if (opt->keymap) {
        ng_input_set_keymap(&input, opt->keymap);
    }
    ng_log(NG_LOG_INFO, "controls: run \"N-GAGE-QD-emu keys\" for the layout; F9 ejects the MMC card or opens the attach dialog");
    sound_open(&snd, opt, 1);

    start_ns = SDL_GetTicksNS();
    next_frame_ns = start_ns;
    title_ns = start_ns;
    while (running) {
        SDL_Event ev;
        Uint64 now, elapsed, deadline;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                running = 0;
            }
            if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_F11 && !ev.key.repeat) {
                SDL_SetWindowFullscreen(win, !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN));
            }
            if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.scancode == SDL_SCANCODE_F9 && !ev.key.repeat) {
                if (m->card_inserted) {
                    ng_card_slot_eject(opt->card_slot, m);
                    ng_log(NG_LOG_INFO, "F9: memory card ejected");
                } else {
                    hot_insert_card(m, opt, win, ren, view_w, view_h);
                }
            }
            ng_input_event(&input, &ev);
        }
        {
            /* Keys are sampled once per host frame (~16 ms), far finer
             * than the phone's own keypad scan. */
            u32 keys = ng_input_keys(&input);
            if (keys != m->keys) {
                ng_machine_set_keys(m, keys);
            }
        }
        /* Emulated time follows wall-clock time at the CPU clock the guest
         * has programmed; the guest never runs faster than the hardware.
         * Run in slices of at most 1 ms so a clock change takes effect
         * promptly, and for one host frame of wall-clock time at most, so
         * the window keeps answering however slow the emulation is. */
        now = SDL_GetTicksNS();
        elapsed = now - start_ns;
        deadline = now + HOST_FRAME_NS;
        while (!halted && emu_ns < (double)elapsed && SDL_GetTicksNS() < deadline) {
            double hz = (double)m->cpu_hz;
            u64 want = (u64)(((double)elapsed - emu_ns) * hz / 1e9) + 1, before = m->cpu.cycles;
            ArmStop s;
            if (want > (u64)(hz / 1000.0)) {
                want = (u64)(hz / 1000.0);
            }
            s = ng_machine_run(m, want);
            emu_ns += (double)(m->cpu.cycles - before) * 1e9 / hz;
            /* On a stop the machine freezes; the window stays open. */
            if (s != ARM_STOP_BUDGET) {
                code = report_stop(m, s);
                halted = 1;
            }
            if (opt->max_cycles && m->cpu.cycles >= opt->max_cycles) {
                halted = 1;
            }
        }
        if (opt->max_cycles && m->cpu.cycles >= opt->max_cycles) {
            halted = 1;
        }
        card_toggles_due(m, opt, &toggles_done);
        sound_pump(&snd, m);
        now = SDL_GetTicksNS();
        if (halted) {
            emu_ns = (double)(now - start_ns);
        } else if ((double)(now - start_ns) - emu_ns > (double)MAX_LAG_NS) {
            start_ns = now - (Uint64)emu_ns - MAX_LAG_NS;
        }
        if (now - title_ns >= 1000000000ull) {
            /* Speed against the phone, once a second. */
            char title[64];
            SDL_snprintf(title, sizeof title, halted ? "N-GAGE-QD-emu - stopped" : "N-GAGE-QD-emu - %d%%",
                         (int)((emu_ns - title_emu_ns) * 100.0 / (double)(now - title_ns) + 0.5));
            SDL_SetWindowTitle(win, title);
            title_ns = now;
            title_emu_ns = emu_ns;
        }
        if (cpu_filter) {
            int out_w = 0, out_h = 0, new_scale;
            double sx, sy, vis_scale;
            SDL_GetRenderOutputSize(ren, &out_w, &out_h);
            if (out_w <= 0 || out_h <= 0) {
                out_w = view_w;
                out_h = view_h;
            }
            sx = (double)out_w / (double)view_w;
            sy = (double)out_h / (double)view_h;
            vis_scale = sx < sy ? sx : sy;
            if (fit_mode == SDL_LOGICAL_PRESENTATION_INTEGER_SCALE) {
                new_scale = (int)vis_scale;
            } else {
                new_scale = (int)(vis_scale + 0.5);
            }
            if (new_scale < 1) {
                new_scale = 1;
            }
            if (new_scale > 4) {
                new_scale = 4;
            }
            if (new_scale != filter_scale || !filter_tex) {
                SDL_DestroyTexture(filter_tex);
                SDL_free(filter_pixels);
                filter_tex = NULL;
                filter_pixels = NULL;
                filter_pixels = (Uint8 *)SDL_malloc((size_t)NG_LCD_W * new_scale *
                                                    (size_t)NG_LCD_H * new_scale * 4);
                filter_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                               NG_LCD_W * new_scale, NG_LCD_H * new_scale);
                if (!filter_pixels || !filter_tex) {
                    if (!filter_warned) {
                        ng_log(NG_LOG_WARN, "screen filter texture: %s", SDL_GetError());
                        filter_warned = 1;
                    }
                    SDL_DestroyTexture(filter_tex);
                    SDL_free(filter_pixels);
                    filter_tex = NULL;
                    filter_pixels = NULL;
                    filter_scale = 0;
                    cpu_filter = 0;
                } else {
                    filter_scale = new_scale;
                }
            }
            if (filter_tex) {
                SDL_SetTextureScaleMode(filter_tex, SDL_SCALEMODE_NEAREST);
            }
        }
        SDL_UpdateTexture(tex, NULL, m->framebuffer, NG_LCD_W * 2);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if (frame) {
            SDL_RenderTexture(ren, frame, NULL, NULL);
        }
        if (cpu_filter && filter_tex && filter_pixels) {
            filter_pool_run(&filter_pool, filter, m->framebuffer, NG_LCD_W, NG_LCD_H,
                            filter_pixels, filter_scale, m->asic.lcd_bits == 16);
            SDL_UpdateTexture(filter_tex, NULL, filter_pixels, NG_LCD_W * filter_scale * 4);
            SDL_RenderTexture(ren, filter_tex, NULL, &screen);
        } else {
            SDL_RenderTexture(ren, tex, NULL, &screen);
        }
        SDL_RenderPresent(ren);
        /* Caught up (or stopped): wait for the next host frame. */
        next_frame_ns += HOST_FRAME_NS;
        now = SDL_GetTicksNS();
        if (next_frame_ns > now) {
            SDL_DelayNS(next_frame_ns - now);
        } else {
            next_frame_ns = now;
        }
    }
    sound_close(&snd, m);
    ng_input_quit(&input);
    filter_pool_destroy(&filter_pool);
    SDL_DestroyTexture(tex);
    SDL_DestroyTexture(filter_tex);
    SDL_free(filter_pixels);
    if (frame) {
        SDL_DestroyTexture(frame);
    }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return code;
}
