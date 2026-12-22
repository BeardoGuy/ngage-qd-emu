/* N-GAGE-QD-emu: NOR flash chip (AMD Am29BDS643G command interface).
 *
 * The NEM-4 carries three AMD Am29N643GT70MVAI parts (marking "N643G7MI"),
 * the multiplexed-bus member of the Am29BDS643G family:
 * 64 Mbit, 4M x 16, 1.8 V, burst, multiplexed address/data bus. The
 * array is read directly; writes go to the chip's command state machine.
 * Only the commands seen so far are modelled; any other command stops
 * the machine in strict mode. */
#ifndef NG_FLASH_H
#define NG_FLASH_H

#include "bus.h"
#include "nokiafw.h"

typedef struct NgFlash
{
    NgBus *bus;
    const char *name;
    u32 base;        /* physical address of the part */
    const u8 *array; /* initial contents (little-endian 16-bit words) */
    u8 *ram;         /* writable overlay, allocated on first program/erase */
    u32 size;        /* bytes of array present */
    int model;       /* NgModel: selects autoselect identity */
    int chip_index;  /* 0, 1, ... within the model's flash topology */
    int cycle;       /* position in a command sequence */
    int autoselect;  /* 1 while in autoselect (ID) mode */
    u32 config;      /* burst configuration register (A12-A19) */
    int status;      /* 1 while reads return the Intel ready status */
    int lock_setup;  /* 1 after an Intel 0x60 lock/config setup */
    /* Embedded sector erase in progress (see flash.c). */
    const u64 *now;   /* CPU cycle counter; NULL = erase is instant */
    const u32 *hz;    /* CPU clock, to turn erase time into cycles */
    int erasing;      /* 1 from the 0x30 command until the erase ends */
    int suspended;    /* 1 while the erase is suspended (0xB0) */
    u32 erase_sector; /* byte offset of the sector being erased */
    u64 erase_end;    /* cycle the erase finishes (while not suspended) */
    u64 erase_left;   /* cycles still to go while suspended */
    u16 toggle;       /* DQ6/DQ2 toggle-bit state */
    /* Embedded word program in progress (see flash.c). */
    int programming; /* 1 from the data cycle until the word is written */
    u32 prog_off;    /* byte offset of the word */
    u16 prog_data;   /* the value written to it */
    u64 prog_end;    /* cycle the program finishes */
} NgFlash;

/* Sector erase time in microseconds (default 400000, data-sheet typical).
 * The headless test harness can shorten this for faster iteration. */
extern u32 ng_flash_erase_us;

/* Maps the part at `base` with room for 8 MB; `array` may be shorter (the
 * rest reads as erased, 0xFFFF). */
void ng_flash_map(NgFlash *f, NgBus *bus, const char *name, u32 base,
                  const u8 *array, u32 size, int cost_n, int cost_s);
void ng_flash_map_model(NgFlash *f, NgBus *bus, const char *name, u32 base,
                        const u8 *array, u32 size, int cost_n, int cost_s,
                        NgModel model, int chip_index);
void ng_flash_reset(NgFlash *f);
/* Gives the part a clock so a sector erase takes its real time; without
 * one an erase finishes at once. */
void ng_flash_set_clock(NgFlash *f, const u64 *cycles, const u32 *hz);
/* Frees the writable overlay, if any. */
void ng_flash_free(NgFlash *f);

#endif
