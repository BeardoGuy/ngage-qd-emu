/* N-GAGE-QD-emu: SDL3 host (window, input, real-time pacing). */
#ifndef NG_HOST_H
#define NG_HOST_H

#include "cardslot.h"
#include "filter.h"
#include "keymap.h"
#include "machine.h"

#define NG_HOST_CARD_TOGGLES 16
#define NG_HOST_PRESSES 32
#define NG_HOST_PRESS_US 100000u

typedef struct NgHostOptions
{
    int headless;                  /* no window: run flat out for max_cycles */
    unsigned long long max_cycles; /* 0 = unlimited */
    int scale;
    int fullscreen; /* start fullscreen (F11 toggles) */
    int lcd_only;   /* show only the 176x208 LCD, no bezel (integer scale) */
    int lcd_fit;    /* like lcd_only, stretched to fill the display (letterboxed) */
    NgScreenFilter filter; /* screen scaling filter */
    const char *wav; /* also write the phone's sound to this WAV file; NULL: none */
    /* Headless/scripted MMC hot swap: toggle (eject or insert) the card at
     * these CPU cycles, in order. */
    int card_toggles;
    unsigned long long card_toggle_at[NG_HOST_CARD_TOGGLES];
    /* Headless only: keys pressed at a CPU cycle and held for
     * NG_HOST_PRESS_US, in the order given. */
    int presses;
    unsigned long long press_at[NG_HOST_PRESSES];
    int press_key[NG_HOST_PRESSES];
    /* The card slot, for F9 hot swap and runtime card attachment. */
    NgCardSlot *card_slot;
    /* Keyboard/gamepad mapping (NULL uses the built-in defaults). */
    const NgKeyMap *keymap;
} NgHostOptions;

/* Returns the process exit code. */
int ng_host_run(NgMachine *m, const NgHostOptions *opt);

#endif
