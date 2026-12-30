/* N-GAGE-QD-emu: keyboard and gamepad input.
 *
 * The default mapping (editable in the launcher's Keymap window and stored
 * as keymap.cfg in the active data directory):
 *
 * Keyboard (scancodes, so the layout is the same on any keyboard language):
 *   navigation     W A S D  and the arrow keys
 *   rocker press   Space, Enter, numpad Enter
 *   number keys    the numpad, turned to phone order (numpad 7 8 9 are
 *                  the phone's 1 2 3 and numpad 1 2 3 its 7 8 9); also the
 *                  number row. Numpad / and * are the phone's * and #.
 *   softkeys       Q and E (left and right of W, like on the phone), F1 F2
 *   green / red    F3 / F4, Escape is red too
 *   menu           Tab        C (clear)   Backspace
 *   edit (pencil)  Shift      power       F12
 *
 * Gamepad (SDL's standard layout; on a PlayStation pad South is Cross):
 *   navigation     D-pad, left stick       rocker press  West, left stick click
 *   5 and 7        South and East: the N-Gage's own game buttons
 *   0              North                   * and #       left / right trigger
 *   softkeys       left / right shoulder   2 4 6 8       right stick
 *   menu           Guide                   C             Back
 *   left softkey   Start (most games pause there)
 */
#include "input.h"

#include <stdio.h>
#include <string.h>

#define AXIS_ON  16384 /* 50% */
#define AXIS_OFF 12288 /* 37.5% */

NgKey ng_input_scancode_key(SDL_Scancode sc)
{
    NgKeyMap map;
    ng_keymap_defaults(&map);
    return ng_keymap_find_key(&map, sc);
}

NgKey ng_input_button_key(SDL_GamepadButton b)
{
    NgKeyMap map;
    ng_keymap_defaults(&map);
    return ng_keymap_find_button(&map, b);
}

int ng_input_axis_on(Sint16 value, int positive, int was)
{
    int v = positive ? value : -(int)value;
    return v >= (was ? AXIS_OFF : AXIS_ON);
}

void ng_input_init(NgInput *in)
{
    memset(in, 0, sizeof *in);
    ng_keymap_defaults(&in->map);
}

void ng_input_set_keymap(NgInput *in, const NgKeyMap *map)
{
    if (map) {
        in->map = *map;
    }
}

static void open_pad(NgInput *in, SDL_JoystickID id)
{
    int i;
    for (i = 0; i < NG_INPUT_MAX_PADS; i++) {
        if (in->pads[i].pad && in->pads[i].id == id) {
            return;
        }
    }
    for (i = 0; i < NG_INPUT_MAX_PADS; i++) {
        if (!in->pads[i].pad) {
            SDL_Gamepad *p = SDL_OpenGamepad(id);
            if (!p) {
                return;
            }
            in->pads[i].pad = p;
            in->pads[i].id = id;
            memset(in->pads[i].axis_on, 0, sizeof in->pads[i].axis_on);
            SDL_Log("gamepad connected: %s", SDL_GetGamepadName(p));
            return;
        }
    }
}

static void close_pad(NgInput *in, SDL_JoystickID id)
{
    int i;
    for (i = 0; i < NG_INPUT_MAX_PADS; i++) {
        if (in->pads[i].pad && in->pads[i].id == id) {
            SDL_Log("gamepad disconnected: %s", SDL_GetGamepadName(in->pads[i].pad));
            SDL_CloseGamepad(in->pads[i].pad);
            memset(&in->pads[i], 0, sizeof in->pads[i]);
        }
    }
}

void ng_input_quit(NgInput *in)
{
    int i;
    for (i = 0; i < NG_INPUT_MAX_PADS; i++) {
        if (in->pads[i].pad) {
            SDL_CloseGamepad(in->pads[i].pad);
        }
    }
    memset(in, 0, sizeof *in);
}

void ng_input_event(NgInput *in, const SDL_Event *ev)
{
    switch (ev->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        /* Auto-repeat is the guest's business, so repeats are ignored. */
        if (!ev->key.repeat && (unsigned)ev->key.scancode < SDL_SCANCODE_COUNT) {
            in->held[ev->key.scancode] = ev->type == SDL_EVENT_KEY_DOWN;
        }
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        /* Releases happening in another window would never arrive. */
        memset(in->held, 0, sizeof in->held);
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
        open_pad(in, ev->gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        close_pad(in, ev->gdevice.which);
        break;
    default:
        break;
    }
}

u32 ng_input_keys(NgInput *in)
{
    u32 keys = 0;
    int k, i, p;

    for (k = 0; k < NG_KEY_COUNT; k++) {
        for (i = 0; i < in->map.kbd_count[k]; i++) {
            SDL_Scancode sc = in->map.kbd[k][i];
            if ((unsigned)sc < SDL_SCANCODE_COUNT && in->held[sc]) {
                keys |= NG_KEY_BIT(k);
                break;
            }
        }
    }
    for (p = 0; p < NG_INPUT_MAX_PADS; p++) {
        NgInputPad *pad = &in->pads[p];
        if (!pad->pad) {
            continue;
        }
        for (k = 0; k < NG_KEY_COUNT; k++) {
            for (i = 0; i < in->map.pad_count[k]; i++) {
                const NgPadBind *b = &in->map.pad[k][i];
                if (b->type == NG_PAD_BIND_BUTTON) {
                    if (SDL_GetGamepadButton(pad->pad, (SDL_GamepadButton)b->code)) {
                        keys |= NG_KEY_BIT(k);
                    }
                } else {
                    SDL_GamepadAxis axis = (SDL_GamepadAxis)b->code;
                    int pos = b->positive ? 1 : 0;
                    int on;
                    if ((unsigned)axis >= SDL_GAMEPAD_AXIS_COUNT) {
                        continue;
                    }
                    on = ng_input_axis_on(SDL_GetGamepadAxis(pad->pad, axis),
                                          pos, pad->axis_on[axis][pos]);
                    pad->axis_on[axis][pos] = on ? 1 : 0;
                    if (on) {
                        keys |= NG_KEY_BIT(k);
                    }
                }
            }
        }
    }
    return keys;
}

static void print_key_row(const NgKeyMap *map, NgKey k)
{
    char kbd[240], pad[240];
    ng_keymap_format_keys(map, k, kbd, sizeof kbd);
    ng_keymap_format_pad(map, k, pad, sizeof pad);
    printf("  %-14s %-46s %s\n", ng_key_name(k), kbd, pad);
}

void ng_input_print_layout(const NgKeyMap *map)
{
    static const NgKey order[] = {
        NG_KEY_UP, NG_KEY_DOWN, NG_KEY_LEFT, NG_KEY_RIGHT, NG_KEY_SELECT,
        NG_KEY_LSOFT, NG_KEY_RSOFT, NG_KEY_SEND, NG_KEY_END, NG_KEY_MENU,
        NG_KEY_CLEAR, NG_KEY_EDIT, NG_KEY_POWER,
        NG_KEY_1, NG_KEY_2, NG_KEY_3, NG_KEY_4, NG_KEY_5, NG_KEY_6,
        NG_KEY_7, NG_KEY_8, NG_KEY_9, NG_KEY_STAR, NG_KEY_0, NG_KEY_HASH
    };
    size_t i;
    printf("  %-14s %-46s %s\n", "N-Gage key", "keyboard", "gamepad");
    for (i = 0; i < sizeof order / sizeof order[0]; i++) {
        print_key_row(map, order[i]);
    }
    printf("\n  Gamepad buttons go by position, so Xbox, PlayStation and Switch pads match.\n"
           "  5 and 7 are the N-Gage's own game buttons.\n"
           "  Bindings are saved in keymap.cfg in the data directory; edit them in the\n"
           "  launcher's Keymap window.\n");
}
