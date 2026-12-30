/* N-GAGE-QD-emu: remappable keyboard and gamepad bindings.
 *
 * Each N-Gage key can have several keyboard bindings and several gamepad
 * bindings (buttons or analog stick/trigger directions). The default table
 * is the layout documented by "N-GAGE-QD-emu keys"; the launcher keymapper
 * edits it and saves it as keymap.cfg in the active data directory. */
#ifndef NG_KEYMAP_H
#define NG_KEYMAP_H

#include "keys.h"
#include "ng_types.h"

#include <SDL3/SDL.h>

#include <stddef.h>

#define NG_KEYMAP_MAX_KEYBOARD 8
#define NG_KEYMAP_MAX_GAMEPAD 8

enum
{
    NG_PAD_BIND_BUTTON = 0,
    NG_PAD_BIND_AXIS = 1
};

typedef struct NgPadBind
{
    int type;      /* NG_PAD_BIND_BUTTON or NG_PAD_BIND_AXIS */
    int code;      /* SDL_GamepadButton or SDL_GamepadAxis */
    int positive;  /* axis direction: 1 positive, 0 negative */
} NgPadBind;

typedef struct NgKeyMap
{
    int kbd_count[NG_KEY_COUNT];
    SDL_Scancode kbd[NG_KEY_COUNT][NG_KEYMAP_MAX_KEYBOARD];
    int pad_count[NG_KEY_COUNT];
    NgPadBind pad[NG_KEY_COUNT][NG_KEYMAP_MAX_GAMEPAD];
} NgKeyMap;

/* Fill map with the built-in keyboard and gamepad layout. */
void ng_keymap_defaults(NgKeyMap *map);

/* Load keymap.cfg from dir (trailing separator expected). If the file does
 * not exist or has no valid bindings, defaults are used. */
void ng_keymap_load(NgKeyMap *map, const char *dir);

/* Save map to keymap.cfg in dir. Returns 1 on success. */
int ng_keymap_save(const NgKeyMap *map, const char *dir);

/* Look up the N-Gage key a host input triggers; NG_KEY_COUNT if unmapped. */
NgKey ng_keymap_find_key(const NgKeyMap *map, SDL_Scancode sc);
NgKey ng_keymap_find_button(const NgKeyMap *map, SDL_GamepadButton b);
NgKey ng_keymap_find_axis(const NgKeyMap *map, SDL_GamepadAxis axis, int positive);

/* Replace a key's keyboard bindings with one scancode (removing that
 * scancode from any other N-Gage key). */
void ng_keymap_set_key(NgKeyMap *map, NgKey key, SDL_Scancode sc);
void ng_keymap_clear_keys(NgKeyMap *map, NgKey key);

/* Replace a key's gamepad bindings with one button or one axis direction
 * (removing the same host input from any other N-Gage key). */
void ng_keymap_set_button(NgKeyMap *map, NgKey key, SDL_GamepadButton b);
void ng_keymap_set_axis(NgKeyMap *map, NgKey key, SDL_GamepadAxis axis, int positive);
void ng_keymap_clear_pad(NgKeyMap *map, NgKey key);

/* Human-readable binding lists for the "keys" command and keymapper UI. */
void ng_keymap_format_keys(const NgKeyMap *map, NgKey key, char *out, size_t cap);
void ng_keymap_format_pad(const NgKeyMap *map, NgKey key, char *out, size_t cap);

const char *ng_keymap_scancode_label(SDL_Scancode sc, char *scratch, size_t cap);
const char *ng_keymap_button_label(SDL_GamepadButton b);
const char *ng_keymap_axis_label(SDL_GamepadAxis axis, int positive);

#endif
