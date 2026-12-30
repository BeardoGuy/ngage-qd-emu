/* N-GAGE-QD-emu launcher: separate keymapper window. */
#ifndef NG_KEYMAPPER_H
#define NG_KEYMAPPER_H

#include <SDL3/SDL.h>

typedef struct NgKeymapper NgKeymapper;

/* Opens the Keymap window, loading keymap.cfg from data_dir. NULL on error. */
NgKeymapper *ng_keymapper_open(const char *data_dir);
void ng_keymapper_close(NgKeymapper *km);

SDL_WindowID ng_keymapper_window_id(const NgKeymapper *km);

/* Handles events for the Keymap window. Returns 1 when the event belonged
 * to the Keymap window and was consumed. */
int ng_keymapper_handle_event(NgKeymapper *km, const SDL_Event *ev);

/* True after Close was clicked or Escape was pressed outside capture. */
int ng_keymapper_wants_close(const NgKeymapper *km);

void ng_keymapper_render(NgKeymapper *km);

#endif
