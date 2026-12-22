/* N-GAGE-QD-emu: keyboard and gamepad input, mapped to the N-Gage's keys. */
#ifndef NG_INPUT_H
#define NG_INPUT_H

#include "keys.h"
#include "ng_types.h"

#include <SDL3/SDL.h>

#define NG_INPUT_MAX_PADS 4

typedef struct NgInputPad
{
    SDL_JoystickID id;
    SDL_Gamepad *pad;
    u32 analog; /* stick/trigger directions past threshold */
} NgInputPad;

typedef struct NgInput
{
    unsigned char held[SDL_SCANCODE_COUNT]; /* keyboard keys down */
    NgInputPad pads[NG_INPUT_MAX_PADS];
} NgInput;

void ng_input_init(NgInput *in);
void ng_input_quit(NgInput *in);

/* Feeds one SDL event (keys, gamepad buttons and hot-plugging, focus). */
void ng_input_event(NgInput *in, const SDL_Event *ev);

/* The N-Gage keys held right now, as NG_KEY_BIT() flags. */
u32 ng_input_keys(NgInput *in);

/* Mapping, for the key list and tests. NG_KEY_COUNT = not mapped. */
NgKey ng_input_scancode_key(SDL_Scancode sc);
NgKey ng_input_button_key(SDL_GamepadButton b);

/* Analog stick to digital direction, with hysteresis: a direction turns on
 * past 50% deflection and off below 37.5%, so a stick resting near the
 * threshold does not chatter. `was` is the previous state (0/1). */
int ng_input_axis_on(Sint16 value, int positive, int was);

/* Prints the key layout to stdout. */
void ng_input_print_layout(void);

#endif
