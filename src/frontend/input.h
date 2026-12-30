/* N-GAGE-QD-emu: keyboard and gamepad input, mapped to the N-Gage's keys. */
#ifndef NG_INPUT_H
#define NG_INPUT_H

#include "keys.h"
#include "keymap.h"
#include "ng_types.h"

#include <SDL3/SDL.h>

#define NG_INPUT_MAX_PADS 4

typedef struct NgInputPad
{
    SDL_JoystickID id;
    SDL_Gamepad *pad;
    unsigned char axis_on[SDL_GAMEPAD_AXIS_COUNT][2]; /* hysteresis state [axis][positive] */
} NgInputPad;

typedef struct NgInput
{
    unsigned char held[SDL_SCANCODE_COUNT]; /* keyboard keys down */
    NgKeyMap map;                           /* active keyboard/gamepad mapping */
    NgInputPad pads[NG_INPUT_MAX_PADS];
} NgInput;

/* Starts with the built-in default keymap. */
void ng_input_init(NgInput *in);
void ng_input_quit(NgInput *in);

/* Use this mapping for subsequent ng_input_keys() calls. */
void ng_input_set_keymap(NgInput *in, const NgKeyMap *map);

/* Feeds one SDL event (keys, gamepad buttons and hot-plugging, focus). */
void ng_input_event(NgInput *in, const SDL_Event *ev);

/* The N-Gage keys held right now, as NG_KEY_BIT() flags. */
u32 ng_input_keys(NgInput *in);

/* Default mapping, for compatibility and tests. NG_KEY_COUNT = not mapped. */
NgKey ng_input_scancode_key(SDL_Scancode sc);
NgKey ng_input_button_key(SDL_GamepadButton b);

/* Analog stick to digital direction, with hysteresis: a direction turns on
 * past 50% deflection and off below 37.5%, so a stick resting near the
 * threshold does not chatter. `was` is the previous state (0/1). */
int ng_input_axis_on(Sint16 value, int positive, int was);

/* Prints the given key layout to stdout. */
void ng_input_print_layout(const NgKeyMap *map);

#endif
