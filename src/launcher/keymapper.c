/* N-GAGE-QD-emu launcher: separate Keymap window.
 *
 * Lists every N-Gage key with its keyboard and gamepad bindings. Click a
 * binding cell and press the new key/button/stick direction to replace it;
 * right-click clears a column; Reset defaults restores the built-in layout.
 * Changes are saved immediately to keymap.cfg in the active data directory. */
#include "keymapper.h"
#include "keymap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KM_W 1200
#define KM_H 704
#define ROW_Y0 78
#define ROW_H 22
#define ROWS ((int)(sizeof k_order / sizeof k_order[0]))

#define COL_KEY_X 24
#define COL_KBD_X 256
#define COL_PAD_X 658
#define COL_KBD_W 390
#define COL_PAD_W 526
#define CELL_MAX_KBD 23
#define CELL_MAX_PAD 32

#define BTN_RESET_X 24
#define BTN_RESET_Y 642
#define BTN_RESET_W 240
#define BTN_RESET_H 32
#define BTN_CLOSE_X 1080
#define BTN_CLOSE_Y 642
#define BTN_CLOSE_W 96
#define BTN_CLOSE_H 32

#define KM_MAX_PADS 8

struct NgKeymapper
{
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_WindowID win_id;
    char data_dir[1024];
    NgKeyMap map;
    int hover_row;
    int hover_col;
    int hover_button; /* 0 none, 1 reset, 2 close */
    int capture_row;
    int capture_col; /* 0 keyboard, 1 gamepad, -1 none */
    int wanted_close;
    char status[200];
    SDL_Gamepad *pads[KM_MAX_PADS];
    SDL_JoystickID pad_ids[KM_MAX_PADS];
};

static const NgKey k_order[] = {
    NG_KEY_UP, NG_KEY_DOWN, NG_KEY_LEFT, NG_KEY_RIGHT, NG_KEY_SELECT,
    NG_KEY_LSOFT, NG_KEY_RSOFT, NG_KEY_SEND, NG_KEY_END, NG_KEY_MENU,
    NG_KEY_CLEAR, NG_KEY_EDIT, NG_KEY_POWER,
    NG_KEY_1, NG_KEY_2, NG_KEY_3, NG_KEY_4, NG_KEY_5, NG_KEY_6,
    NG_KEY_7, NG_KEY_8, NG_KEY_9, NG_KEY_STAR, NG_KEY_0, NG_KEY_HASH
};

static const char *const k_key_labels[NG_KEY_COUNT] = {
    "Up", "Down", "Left", "Right", "Select",
    "Left softkey", "Right softkey", "Send (green)", "End (red)", "Menu",
    "C (clear)", "Edit", "Power",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "#"
};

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

static void fill_rect(SDL_Renderer *ren, float x, float y, float w, float h,
                      Uint8 r, Uint8 g, Uint8 b)
{
    SDL_FRect rc = { x, y, w, h };
    SDL_SetRenderDrawColor(ren, r, g, b, 255);
    SDL_RenderFillRect(ren, &rc);
}

static void frame_rect(SDL_Renderer *ren, float x, float y, float w, float h,
                       Uint8 r, Uint8 g, Uint8 b)
{
    SDL_FRect rc = { x, y, w, h };
    SDL_SetRenderDrawColor(ren, r, g, b, 255);
    SDL_RenderRect(ren, &rc);
}

static void fit_text(char *out, size_t cap, const char *text, int maxchars)
{
    int len = (int)strlen(text);
    if (len <= maxchars) {
        SDL_strlcpy(out, text, cap);
        return;
    }
    if (maxchars > 3) {
        memcpy(out, text, (size_t)(maxchars - 3));
        memcpy(out + maxchars - 3, "...", 4);
    } else {
        SDL_strlcpy(out, "...", cap);
    }
}

static void open_pad(NgKeymapper *km, SDL_JoystickID id)
{
    int i, free_slot = -1;
    for (i = 0; i < KM_MAX_PADS; i++) {
        if (km->pads[i] && km->pad_ids[i] == id) {
            return;
        }
        if (!km->pads[i] && free_slot < 0) {
            free_slot = i;
        }
    }
    if (free_slot >= 0) {
        SDL_Gamepad *p = SDL_OpenGamepad(id);
        if (p) {
            km->pads[free_slot] = p;
            km->pad_ids[free_slot] = id;
        }
    }
}

static void close_pad(NgKeymapper *km, SDL_JoystickID id)
{
    int i;
    for (i = 0; i < KM_MAX_PADS; i++) {
        if (km->pads[i] && km->pad_ids[i] == id) {
            SDL_CloseGamepad(km->pads[i]);
            km->pads[i] = NULL;
        }
    }
}

static void close_all_pads(NgKeymapper *km)
{
    int i;
    for (i = 0; i < KM_MAX_PADS; i++) {
        if (km->pads[i]) {
            SDL_CloseGamepad(km->pads[i]);
            km->pads[i] = NULL;
        }
    }
}

NgKeymapper *ng_keymapper_open(const char *data_dir)
{
    NgKeymapper *km = (NgKeymapper *)SDL_calloc(1, sizeof *km);
    int count = 0, i;
    SDL_JoystickID *ids;

    if (!km) {
        return NULL;
    }
    km->hover_row = km->hover_col = -1;
    km->capture_row = km->capture_col = -1;
    if (data_dir) {
        SDL_strlcpy(km->data_dir, data_dir, sizeof km->data_dir);
    }
    ng_keymap_load(&km->map, km->data_dir);
    if (!SDL_CreateWindowAndRenderer("N-GAGE-QD-emu Keymap", KM_W, KM_H, 0,
                                     &km->win, &km->ren)) {
        SDL_free(km);
        return NULL;
    }
    km->win_id = SDL_GetWindowID(km->win);
    SDL_SetRenderVSync(km->ren, 0);
    SDL_SetRenderLogicalPresentation(km->ren, KM_W, KM_H, SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    SDL_SetDefaultTextureScaleMode(km->ren, SDL_SCALEMODE_NEAREST);

    ids = SDL_GetGamepads(&count);
    if (ids) {
        for (i = 0; i < count; i++) {
            open_pad(km, ids[i]);
        }
        SDL_free(ids);
    }
    return km;
}

void ng_keymapper_close(NgKeymapper *km)
{
    if (!km) {
        return;
    }
    close_all_pads(km);
    SDL_DestroyRenderer(km->ren);
    SDL_DestroyWindow(km->win);
    SDL_free(km);
}

SDL_WindowID ng_keymapper_window_id(const NgKeymapper *km)
{
    return km ? km->win_id : 0;
}

int ng_keymapper_wants_close(const NgKeymapper *km)
{
    return km && km->wanted_close;
}

static int in_rect(float mx, float my, float x, float y, float w, float h)
{
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

static void update_hover(NgKeymapper *km, float mx, float my)
{
    int r;
    km->hover_row = km->hover_col = -1;
    km->hover_button = 0;
    if (in_rect(mx, my, BTN_RESET_X, BTN_RESET_Y, BTN_RESET_W, BTN_RESET_H)) {
        km->hover_button = 1;
        return;
    }
    if (in_rect(mx, my, BTN_CLOSE_X, BTN_CLOSE_Y, BTN_CLOSE_W, BTN_CLOSE_H)) {
        km->hover_button = 2;
        return;
    }
    if (my >= ROW_Y0 && my < ROW_Y0 + ROWS * ROW_H) {
        r = (int)((my - ROW_Y0) / ROW_H);
        if (r >= 0 && r < ROWS) {
            if (in_rect(mx, my, COL_KBD_X, ROW_Y0 + r * ROW_H, COL_KBD_W, ROW_H - 2)) {
                km->hover_row = r;
                km->hover_col = 0;
            } else if (in_rect(mx, my, COL_PAD_X, ROW_Y0 + r * ROW_H, COL_PAD_W, ROW_H - 2)) {
                km->hover_row = r;
                km->hover_col = 1;
            }
        }
    }
}

static void save_status(NgKeymapper *km)
{
    if (!ng_keymap_save(&km->map, km->data_dir)) {
        SDL_strlcpy(km->status, "Could not save keymap.cfg in the data directory.", sizeof km->status);
    }
}

int ng_keymapper_handle_event(NgKeymapper *km, const SDL_Event *ev)
{
    if (!km) {
        return 0;
    }
    if (ev->type == SDL_EVENT_GAMEPAD_ADDED) {
        open_pad(km, ev->gdevice.which);
        return 1;
    }
    if (ev->type == SDL_EVENT_GAMEPAD_REMOVED) {
        close_pad(km, ev->gdevice.which);
        return 1;
    }
    if (ev->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || ev->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        if (km->capture_row >= 0 && km->capture_col == 1) {
            NgKey key = k_order[km->capture_row];
            char label[64];
            if (ev->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                ev->gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
                ng_keymap_set_button(&km->map, key, ev->gbutton.button);
                SDL_strlcpy(label, ng_keymap_button_label(ev->gbutton.button), sizeof label);
                SDL_snprintf(km->status, sizeof km->status, "%s: gamepad = %s",
                             k_key_labels[key], label);
                save_status(km);
                km->capture_row = km->capture_col = -1;
            } else if (ev->type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
                       ev->gaxis.axis < SDL_GAMEPAD_AXIS_COUNT &&
                       abs((int)ev->gaxis.value) >= 16000) {
                int positive = ev->gaxis.value > 0;
                ng_keymap_set_axis(&km->map, key, ev->gaxis.axis, positive);
                SDL_snprintf(km->status, sizeof km->status, "%s: gamepad = %s",
                             k_key_labels[key],
                             ng_keymap_axis_label(ev->gaxis.axis, positive));
                save_status(km);
                km->capture_row = km->capture_col = -1;
            }
        }
        return 1;
    }
    if (ev->type == SDL_EVENT_KEY_DOWN && ev->window.windowID == km->win_id) {
        if (ev->key.repeat) {
            return 1;
        }
        if (km->capture_row >= 0 && km->capture_col == 0) {
            NgKey key = k_order[km->capture_row];
            SDL_Scancode sc = ev->key.scancode;
            if (sc == SDL_SCANCODE_ESCAPE) {
                km->capture_row = km->capture_col = -1;
                SDL_strlcpy(km->status, "Capture cancelled.", sizeof km->status);
            } else if (sc > SDL_SCANCODE_UNKNOWN && sc < SDL_SCANCODE_COUNT) {
                char scratch[64];
                ng_keymap_set_key(&km->map, key, sc);
                SDL_snprintf(km->status, sizeof km->status, "%s: keyboard = %s",
                             k_key_labels[key],
                             ng_keymap_scancode_label(sc, scratch, sizeof scratch));
                save_status(km);
                km->capture_row = km->capture_col = -1;
            }
            return 1;
        }
        if (km->capture_row >= 0) {
            /* Gamepad capture: Escape cancels. */
            if (ev->key.scancode == SDL_SCANCODE_ESCAPE) {
                km->capture_row = km->capture_col = -1;
                SDL_strlcpy(km->status, "Capture cancelled.", sizeof km->status);
            }
            return 1;
        }
        if (ev->key.scancode == SDL_SCANCODE_ESCAPE) {
            km->wanted_close = 1;
        }
        return 1;
    }
    if ((ev->type == SDL_EVENT_MOUSE_MOTION || ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN) &&
        ev->window.windowID == km->win_id) {
        SDL_Event ce = *ev;
        float mx, my;
        if (!SDL_ConvertEventToRenderCoordinates(km->ren, &ce)) {
            return 1;
        }
        mx = (ev->type == SDL_EVENT_MOUSE_MOTION) ? ce.motion.x : ce.button.x;
        my = (ev->type == SDL_EVENT_MOUSE_MOTION) ? ce.motion.y : ce.button.y;
        update_hover(km, mx, my);
        if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN && ce.button.button == SDL_BUTTON_LEFT) {
            if (km->hover_button == 1) {
                ng_keymap_defaults(&km->map);
                km->capture_row = km->capture_col = -1;
                SDL_strlcpy(km->status, "Restored default bindings.", sizeof km->status);
                save_status(km);
            } else if (km->hover_button == 2) {
                km->wanted_close = 1;
            } else if (km->hover_row >= 0) {
                km->capture_row = km->hover_row;
                km->capture_col = km->hover_col;
                if (km->capture_col == 0) {
                    SDL_snprintf(km->status, sizeof km->status,
                                 "Press a keyboard key for %s (Esc cancels)...",
                                 k_key_labels[k_order[km->capture_row]]);
                } else {
                    SDL_snprintf(km->status, sizeof km->status,
                                 "Press a gamepad button or move a stick for %s (Esc cancels)...",
                                 k_key_labels[k_order[km->capture_row]]);
                }
            }
        } else if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                   ce.button.button == SDL_BUTTON_RIGHT && km->hover_row >= 0) {
            NgKey key = k_order[km->hover_row];
            if (km->hover_col == 0) {
                ng_keymap_clear_keys(&km->map, key);
                SDL_snprintf(km->status, sizeof km->status, "%s: keyboard cleared",
                             k_key_labels[key]);
            } else {
                ng_keymap_clear_pad(&km->map, key);
                SDL_snprintf(km->status, sizeof km->status, "%s: gamepad cleared",
                             k_key_labels[key]);
            }
            save_status(km);
        }
        return 1;
    }
    return 0;
}

void ng_keymapper_render(NgKeymapper *km)
{
    SDL_Renderer *ren;
    char line1[96], line2[200], text[240], shown[64];
    int r;

    if (!km) {
        return;
    }
    ren = km->ren;
    SDL_SetRenderDrawColor(ren, 16, 18, 23, 255);
    SDL_RenderClear(ren);

    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, 24, 12, 2, "Keymap");
    SDL_SetRenderDrawColor(ren, 148, 163, 184, 255);
    draw_text(ren, 24, 36, 1, "N-GAGE-QD-emu keyboard and gamepad bindings - click a cell to rebind");

    /* Column headers and separators */
    SDL_SetRenderDrawColor(ren, 203, 213, 225, 255);
    draw_text(ren, COL_KEY_X, 56, 2, "N-Gage key");
    draw_text(ren, COL_KBD_X, 56, 2, "Keyboard");
    draw_text(ren, COL_PAD_X, 56, 2, "Gamepad");
    fill_rect(ren, COL_KBD_X - 8, 56, 1, 568, 51, 65, 85);
    fill_rect(ren, COL_PAD_X - 8, 56, 1, 568, 51, 65, 85);
    fill_rect(ren, 16, 74, KM_W - 32, 1, 59, 130, 246);

    for (r = 0; r < ROWS; r++) {
        NgKey key = k_order[r];
        float y = (float)(ROW_Y0 + r * ROW_H);
        int c;
        SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
        draw_text(ren, COL_KEY_X + 8, y + 3, 2, k_key_labels[key]);
        for (c = 0; c < 2; c++) {
            float x = c == 0 ? COL_KBD_X : COL_PAD_X;
            float w = c == 0 ? COL_KBD_W : COL_PAD_W;
            int hovered = km->hover_row == r && km->hover_col == c;
            int capturing = km->capture_row == r && km->capture_col == c;
            int maxchars = c == 0 ? CELL_MAX_KBD : CELL_MAX_PAD;
            if (capturing) {
                fill_rect(ren, x, y, w, ROW_H - 2, 30, 58, 95);
                frame_rect(ren, x, y, w, ROW_H - 2, 147, 197, 253);
                SDL_SetRenderDrawColor(ren, 191, 219, 254, 255);
                SDL_strlcpy(text, c == 0 ? "Press key..." : "Press button / stick...", sizeof text);
            } else {
                fill_rect(ren, x, y, w, ROW_H - 2,
                          hovered ? 37 : ((r & 1) ? 26 : 24),
                          hovered ? 45 : ((r & 1) ? 29 : 27),
                          hovered ? 60 : ((r & 1) ? 36 : 33));
                if (hovered) {
                    frame_rect(ren, x, y, w, ROW_H - 2, 96, 165, 250);
                }
                if (c == 0) {
                    ng_keymap_format_keys(&km->map, key, text, sizeof text);
                } else {
                    ng_keymap_format_pad(&km->map, key, text, sizeof text);
                }
                if (!text[0]) {
                    SDL_SetRenderDrawColor(ren, 100, 116, 139, 255);
                    SDL_strlcpy(text, "(none)", sizeof text);
                } else {
                    SDL_SetRenderDrawColor(ren, 226, 232, 240, 255);
                }
            }
            fit_text(shown, sizeof shown, text, maxchars);
            draw_text(ren, x + 6, y + 3, 2, shown);
        }
    }

    /* Footer buttons */
    fill_rect(ren, BTN_RESET_X, BTN_RESET_Y, BTN_RESET_W, BTN_RESET_H,
              km->hover_button == 1 ? 37 : 45, km->hover_button == 1 ? 99 : 50,
              km->hover_button == 1 ? 235 : 60);
    frame_rect(ren, BTN_RESET_X, BTN_RESET_Y, BTN_RESET_W, BTN_RESET_H,
               km->hover_button == 1 ? 147 : 86, km->hover_button == 1 ? 197 : 96,
               km->hover_button == 1 ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, BTN_RESET_X + 8, BTN_RESET_Y + 8, 2, "Reset defaults");

    fill_rect(ren, BTN_CLOSE_X, BTN_CLOSE_Y, BTN_CLOSE_W, BTN_CLOSE_H,
              km->hover_button == 2 ? 37 : 45, km->hover_button == 2 ? 99 : 50,
              km->hover_button == 2 ? 235 : 60);
    frame_rect(ren, BTN_CLOSE_X, BTN_CLOSE_Y, BTN_CLOSE_W, BTN_CLOSE_H,
               km->hover_button == 2 ? 147 : 86, km->hover_button == 2 ? 197 : 96,
               km->hover_button == 2 ? 253 : 112);
    SDL_SetRenderDrawColor(ren, 241, 245, 249, 255);
    draw_text(ren, BTN_CLOSE_X + 10, BTN_CLOSE_Y + 8, 2, "Close");

    SDL_SetRenderDrawColor(ren, 148, 163, 184, 255);
    SDL_strlcpy(line1, "Click a Keyboard or Gamepad cell, then press the new key or button.",
                sizeof line1);
    draw_text(ren, 284, BTN_RESET_Y + 2, 1, line1);
    if (km->status[0]) {
        SDL_SetRenderDrawColor(ren, 147, 197, 253, 255);
        SDL_strlcpy(line2, km->status, sizeof line2);
    } else {
        SDL_strlcpy(line2, "Right-click clears a cell. Esc cancels capture or closes.",
                    sizeof line2);
    }
    draw_text(ren, 284, BTN_RESET_Y + 16, 1, line2);

    SDL_RenderPresent(ren);
}
