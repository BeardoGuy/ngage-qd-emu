/* N-GAGE-QD-emu: remappable keyboard and gamepad bindings. */
#include "keymap.h"

#include <stdio.h>
#include <string.h>

#define KEYMAP_FILE "keymap.cfg"
#define KEYMAP_HEADER "# N-GAGE-QD-emu keymap v1\n" \
                      "# kbd <key> <scancode> | padb <key> <button> | pada <key> <axis> <dir>\n"

static void add_kbd(NgKeyMap *m, NgKey k, SDL_Scancode sc)
{
    if (m->kbd_count[k] < NG_KEYMAP_MAX_KEYBOARD) {
        m->kbd[k][m->kbd_count[k]++] = sc;
    }
}

static void add_button(NgKeyMap *m, NgKey k, SDL_GamepadButton b)
{
    if (m->pad_count[k] < NG_KEYMAP_MAX_GAMEPAD) {
        NgPadBind *p = &m->pad[k][m->pad_count[k]++];
        p->type = NG_PAD_BIND_BUTTON;
        p->code = (int)b;
        p->positive = 0;
    }
}

static void add_axis(NgKeyMap *m, NgKey k, SDL_GamepadAxis a, int positive)
{
    if (m->pad_count[k] < NG_KEYMAP_MAX_GAMEPAD) {
        NgPadBind *p = &m->pad[k][m->pad_count[k]++];
        p->type = NG_PAD_BIND_AXIS;
        p->code = (int)a;
        p->positive = positive != 0;
    }
}

void ng_keymap_defaults(NgKeyMap *m)
{
    memset(m, 0, sizeof *m);

    /* Navigation */
    add_kbd(m, NG_KEY_UP, SDL_SCANCODE_W);
    add_kbd(m, NG_KEY_UP, SDL_SCANCODE_UP);
    add_kbd(m, NG_KEY_DOWN, SDL_SCANCODE_S);
    add_kbd(m, NG_KEY_DOWN, SDL_SCANCODE_DOWN);
    add_kbd(m, NG_KEY_LEFT, SDL_SCANCODE_A);
    add_kbd(m, NG_KEY_LEFT, SDL_SCANCODE_LEFT);
    add_kbd(m, NG_KEY_RIGHT, SDL_SCANCODE_D);
    add_kbd(m, NG_KEY_RIGHT, SDL_SCANCODE_RIGHT);
    add_kbd(m, NG_KEY_SELECT, SDL_SCANCODE_SPACE);
    add_kbd(m, NG_KEY_SELECT, SDL_SCANCODE_RETURN);
    add_kbd(m, NG_KEY_SELECT, SDL_SCANCODE_KP_ENTER);

    add_kbd(m, NG_KEY_LSOFT, SDL_SCANCODE_Q);
    add_kbd(m, NG_KEY_LSOFT, SDL_SCANCODE_F1);
    add_kbd(m, NG_KEY_RSOFT, SDL_SCANCODE_E);
    add_kbd(m, NG_KEY_RSOFT, SDL_SCANCODE_F2);
    add_kbd(m, NG_KEY_SEND, SDL_SCANCODE_F3);
    add_kbd(m, NG_KEY_END, SDL_SCANCODE_F4);
    add_kbd(m, NG_KEY_END, SDL_SCANCODE_ESCAPE);
    add_kbd(m, NG_KEY_MENU, SDL_SCANCODE_TAB);
    add_kbd(m, NG_KEY_CLEAR, SDL_SCANCODE_BACKSPACE);
    add_kbd(m, NG_KEY_EDIT, SDL_SCANCODE_LSHIFT);
    add_kbd(m, NG_KEY_EDIT, SDL_SCANCODE_RSHIFT);
    add_kbd(m, NG_KEY_POWER, SDL_SCANCODE_F12);

    /* Numpad, flipped vertically into the phone's order. */
    add_kbd(m, NG_KEY_1, SDL_SCANCODE_KP_7);
    add_kbd(m, NG_KEY_2, SDL_SCANCODE_KP_8);
    add_kbd(m, NG_KEY_3, SDL_SCANCODE_KP_9);
    add_kbd(m, NG_KEY_4, SDL_SCANCODE_KP_4);
    add_kbd(m, NG_KEY_5, SDL_SCANCODE_KP_5);
    add_kbd(m, NG_KEY_6, SDL_SCANCODE_KP_6);
    add_kbd(m, NG_KEY_7, SDL_SCANCODE_KP_1);
    add_kbd(m, NG_KEY_8, SDL_SCANCODE_KP_2);
    add_kbd(m, NG_KEY_9, SDL_SCANCODE_KP_3);
    add_kbd(m, NG_KEY_0, SDL_SCANCODE_KP_0);
    add_kbd(m, NG_KEY_STAR, SDL_SCANCODE_KP_DIVIDE);
    add_kbd(m, NG_KEY_HASH, SDL_SCANCODE_KP_MULTIPLY);

    /* Number row, for keyboards without a numpad. */
    add_kbd(m, NG_KEY_1, SDL_SCANCODE_1);
    add_kbd(m, NG_KEY_2, SDL_SCANCODE_2);
    add_kbd(m, NG_KEY_3, SDL_SCANCODE_3);
    add_kbd(m, NG_KEY_4, SDL_SCANCODE_4);
    add_kbd(m, NG_KEY_5, SDL_SCANCODE_5);
    add_kbd(m, NG_KEY_6, SDL_SCANCODE_6);
    add_kbd(m, NG_KEY_7, SDL_SCANCODE_7);
    add_kbd(m, NG_KEY_8, SDL_SCANCODE_8);
    add_kbd(m, NG_KEY_9, SDL_SCANCODE_9);
    add_kbd(m, NG_KEY_0, SDL_SCANCODE_0);

    /* Gamepad buttons */
    add_button(m, NG_KEY_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
    add_button(m, NG_KEY_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    add_button(m, NG_KEY_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    add_button(m, NG_KEY_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    add_button(m, NG_KEY_5, SDL_GAMEPAD_BUTTON_SOUTH);
    add_button(m, NG_KEY_7, SDL_GAMEPAD_BUTTON_EAST);
    add_button(m, NG_KEY_SELECT, SDL_GAMEPAD_BUTTON_WEST);
    add_button(m, NG_KEY_0, SDL_GAMEPAD_BUTTON_NORTH);
    add_button(m, NG_KEY_SELECT, SDL_GAMEPAD_BUTTON_LEFT_STICK);
    add_button(m, NG_KEY_LSOFT, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    add_button(m, NG_KEY_RSOFT, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    add_button(m, NG_KEY_LSOFT, SDL_GAMEPAD_BUTTON_START);
    add_button(m, NG_KEY_CLEAR, SDL_GAMEPAD_BUTTON_BACK);
    add_button(m, NG_KEY_MENU, SDL_GAMEPAD_BUTTON_GUIDE);

    /* Gamepad analog directions */
    add_axis(m, NG_KEY_UP, SDL_GAMEPAD_AXIS_LEFTY, 0);
    add_axis(m, NG_KEY_DOWN, SDL_GAMEPAD_AXIS_LEFTY, 1);
    add_axis(m, NG_KEY_LEFT, SDL_GAMEPAD_AXIS_LEFTX, 0);
    add_axis(m, NG_KEY_RIGHT, SDL_GAMEPAD_AXIS_LEFTX, 1);
    add_axis(m, NG_KEY_2, SDL_GAMEPAD_AXIS_RIGHTY, 0);
    add_axis(m, NG_KEY_8, SDL_GAMEPAD_AXIS_RIGHTY, 1);
    add_axis(m, NG_KEY_4, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    add_axis(m, NG_KEY_6, SDL_GAMEPAD_AXIS_RIGHTX, 1);
    add_axis(m, NG_KEY_STAR, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1);
    add_axis(m, NG_KEY_HASH, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1);
}

NgKey ng_keymap_find_key(const NgKeyMap *m, SDL_Scancode sc)
{
    int k, i;
    for (k = 0; k < NG_KEY_COUNT; k++) {
        for (i = 0; i < m->kbd_count[k]; i++) {
            if (m->kbd[k][i] == sc) {
                return (NgKey)k;
            }
        }
    }
    return NG_KEY_COUNT;
}

NgKey ng_keymap_find_button(const NgKeyMap *m, SDL_GamepadButton b)
{
    int k, i;
    for (k = 0; k < NG_KEY_COUNT; k++) {
        for (i = 0; i < m->pad_count[k]; i++) {
            const NgPadBind *p = &m->pad[k][i];
            if (p->type == NG_PAD_BIND_BUTTON && p->code == (int)b) {
                return (NgKey)k;
            }
        }
    }
    return NG_KEY_COUNT;
}

NgKey ng_keymap_find_axis(const NgKeyMap *m, SDL_GamepadAxis axis, int positive)
{
    int k, i;
    for (k = 0; k < NG_KEY_COUNT; k++) {
        for (i = 0; i < m->pad_count[k]; i++) {
            const NgPadBind *p = &m->pad[k][i];
            if (p->type == NG_PAD_BIND_AXIS && p->code == (int)axis &&
                p->positive == (positive != 0)) {
                return (NgKey)k;
            }
        }
    }
    return NG_KEY_COUNT;
}

static void remove_key_everywhere(NgKeyMap *m, SDL_Scancode sc)
{
    int k, i, w;
    for (k = 0; k < NG_KEY_COUNT; k++) {
        for (i = w = 0; i < m->kbd_count[k]; i++) {
            if (m->kbd[k][i] != sc) {
                m->kbd[k][w++] = m->kbd[k][i];
            }
        }
        m->kbd_count[k] = w;
    }
}

static void remove_pad_everywhere(NgKeyMap *m, int type, int code, int positive)
{
    int k, i, w;
    for (k = 0; k < NG_KEY_COUNT; k++) {
        for (i = w = 0; i < m->pad_count[k]; i++) {
            const NgPadBind *p = &m->pad[k][i];
            int same = p->type == type && p->code == code;
            if (same && type == NG_PAD_BIND_AXIS) {
                same = p->positive == (positive != 0);
            }
            if (!same) {
                m->pad[k][w++] = *p;
            }
        }
        m->pad_count[k] = w;
    }
}

void ng_keymap_set_key(NgKeyMap *m, NgKey key, SDL_Scancode sc)
{
    remove_key_everywhere(m, sc);
    m->kbd_count[key] = 0;
    add_kbd(m, key, sc);
}

void ng_keymap_clear_keys(NgKeyMap *m, NgKey key)
{
    m->kbd_count[key] = 0;
}

void ng_keymap_set_button(NgKeyMap *m, NgKey key, SDL_GamepadButton b)
{
    remove_pad_everywhere(m, NG_PAD_BIND_BUTTON, (int)b, 0);
    m->pad_count[key] = 0;
    add_button(m, key, b);
}

void ng_keymap_set_axis(NgKeyMap *m, NgKey key, SDL_GamepadAxis axis, int positive)
{
    remove_pad_everywhere(m, NG_PAD_BIND_AXIS, (int)axis, positive);
    m->pad_count[key] = 0;
    add_axis(m, key, axis, positive);
}

void ng_keymap_clear_pad(NgKeyMap *m, NgKey key)
{
    m->pad_count[key] = 0;
}

static void append_text(char *out, size_t cap, const char *text)
{
    size_t len;
    if (!out || cap == 0) {
        return;
    }
    len = strlen(out);
    if (len < cap - 1) {
        SDL_strlcpy(out + len, text, cap - len);
    }
}

const char *ng_keymap_scancode_label(SDL_Scancode sc, char *scratch, size_t cap)
{
    const char *name = SDL_GetScancodeName(sc);
    if (!name || !*name) {
        name = "?";
    }
    if (!strncmp(name, "Keypad ", 7)) {
        SDL_snprintf(scratch, cap, "KP %s", name + 7);
        return scratch;
    }
    SDL_strlcpy(scratch, name, cap);
    return scratch;
}

const char *ng_keymap_button_label(SDL_GamepadButton b)
{
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "South (A/Cross)";
    case SDL_GAMEPAD_BUTTON_EAST: return "East (B/Circle)";
    case SDL_GAMEPAD_BUTTON_WEST: return "West (X/Square)";
    case SDL_GAMEPAD_BUTTON_NORTH: return "North (Y/Triangle)";
    case SDL_GAMEPAD_BUTTON_BACK: return "Back / Select";
    case SDL_GAMEPAD_BUTTON_GUIDE: return "Guide / Home";
    case SDL_GAMEPAD_BUTTON_START: return "Start";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "L stick click";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "R stick click";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "Left shoulder";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "Right shoulder";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "D-pad up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "D-pad down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "D-pad left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "D-pad right";
    case SDL_GAMEPAD_BUTTON_MISC1: return "Misc 1";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return "Right paddle 1";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return "Left paddle 1";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return "Right paddle 2";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return "Left paddle 2";
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "Touchpad";
    case SDL_GAMEPAD_BUTTON_MISC2: return "Misc 2";
    case SDL_GAMEPAD_BUTTON_MISC3: return "Misc 3";
    case SDL_GAMEPAD_BUTTON_MISC4: return "Misc 4";
    case SDL_GAMEPAD_BUTTON_MISC5: return "Misc 5";
    case SDL_GAMEPAD_BUTTON_MISC6: return "Misc 6";
    default: return "Button ?";
    }
}

const char *ng_keymap_axis_label(SDL_GamepadAxis axis, int positive)
{
    switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX: return positive ? "Left stick right" : "Left stick left";
    case SDL_GAMEPAD_AXIS_LEFTY: return positive ? "Left stick down" : "Left stick up";
    case SDL_GAMEPAD_AXIS_RIGHTX: return positive ? "Right stick right" : "Right stick left";
    case SDL_GAMEPAD_AXIS_RIGHTY: return positive ? "Right stick down" : "Right stick up";
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: return positive ? "Left trigger" : "Left trigger -";
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return positive ? "Right trigger" : "Right trigger -";
    default: return "Stick";
    }
}

void ng_keymap_format_keys(const NgKeyMap *m, NgKey key, char *out, size_t cap)
{
    char scratch[64];
    int i;
    if (!out || cap == 0) {
        return;
    }
    out[0] = 0;
    for (i = 0; i < m->kbd_count[key]; i++) {
        if (i) {
            append_text(out, cap, ", ");
        }
        append_text(out, cap, ng_keymap_scancode_label(m->kbd[key][i], scratch, sizeof scratch));
    }
}

void ng_keymap_format_pad(const NgKeyMap *m, NgKey key, char *out, size_t cap)
{
    int i;
    if (!out || cap == 0) {
        return;
    }
    out[0] = 0;
    for (i = 0; i < m->pad_count[key]; i++) {
        const NgPadBind *p = &m->pad[key][i];
        const char *label;
        if (i) {
            append_text(out, cap, ", ");
        }
        if (p->type == NG_PAD_BIND_BUTTON) {
            label = ng_keymap_button_label((SDL_GamepadButton)p->code);
        } else {
            label = ng_keymap_axis_label((SDL_GamepadAxis)p->code, p->positive);
        }
        append_text(out, cap, label);
    }
}

void ng_keymap_load(NgKeyMap *m, const char *dir)
{
    char path[1024];
    char *data;
    size_t size = 0;
    char *line, *next;
    NgKeyMap loaded;
    int any = 0, versioned = 0;

    ng_keymap_defaults(m);
    if (!dir || !*dir) {
        return;
    }
    SDL_snprintf(path, sizeof path, "%s%s", dir, KEYMAP_FILE);
    data = (char *)SDL_LoadFile(path, &size);
    if (!data) {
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
    memset(&loaded, 0, sizeof loaded);
    line = data;
    while (line && *line) {
        int k, a, d;
        next = strchr(line, '\n');
        if (next) {
            *next++ = 0;
        }
        {
            size_t n = strlen(line);
            while (n && (line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t')) {
                line[--n] = 0;
            }
        }
        if (!strncmp(line, "# N-GAGE-QD-emu keymap", 22)) {
            versioned = 1;
        }
        if (line[0] && line[0] != '#') {
            if (sscanf(line, "kbd %d %d", &k, &a) == 2 &&
                k >= 0 && k < NG_KEY_COUNT && a >= 0 && a < SDL_SCANCODE_COUNT) {
                add_kbd(&loaded, (NgKey)k, (SDL_Scancode)a);
                any = 1;
            } else if (sscanf(line, "padb %d %d", &k, &a) == 2 &&
                       k >= 0 && k < NG_KEY_COUNT && a >= 0 && a < SDL_GAMEPAD_BUTTON_COUNT) {
                add_button(&loaded, (NgKey)k, (SDL_GamepadButton)a);
                any = 1;
            } else if (sscanf(line, "pada %d %d %d", &k, &a, &d) == 3 &&
                       k >= 0 && k < NG_KEY_COUNT && a >= 0 && a < SDL_GAMEPAD_AXIS_COUNT) {
                add_axis(&loaded, (NgKey)k, (SDL_GamepadAxis)a, d >= 0);
                any = 1;
            }
        }
        line = next;
    }
    SDL_free(data);
    if (any || versioned) {
        *m = loaded;
    }
}

int ng_keymap_save(const NgKeyMap *m, const char *dir)
{
    char path[1024], line[96];
    SDL_IOStream *io;
    int k, i;

    if (!dir || !*dir) {
        return 0;
    }
    SDL_snprintf(path, sizeof path, "%s%s", dir, KEYMAP_FILE);
    io = SDL_IOFromFile(path, "wb");
    if (!io) {
        return 0;
    }
    SDL_WriteIO(io, KEYMAP_HEADER, strlen(KEYMAP_HEADER));
    for (k = 0; k < NG_KEY_COUNT; k++) {
        for (i = 0; i < m->kbd_count[k]; i++) {
            int n = SDL_snprintf(line, sizeof line, "kbd %d %d\n", k, (int)m->kbd[k][i]);
            SDL_WriteIO(io, line, (size_t)n);
        }
        for (i = 0; i < m->pad_count[k]; i++) {
            const NgPadBind *p = &m->pad[k][i];
            int n;
            if (p->type == NG_PAD_BIND_BUTTON) {
                n = SDL_snprintf(line, sizeof line, "padb %d %d\n", k, p->code);
            } else {
                n = SDL_snprintf(line, sizeof line, "pada %d %d %d\n", k, p->code,
                                 p->positive ? 1 : -1);
            }
            SDL_WriteIO(io, line, (size_t)n);
        }
    }
    return SDL_CloseIO(io);
}
