/* N-GAGE-QD-emu: NOR flash chip (AMD Am29BDS643G / Samsung K8S2815ET
 * command interface).
 *
 * The NEM-4 carries three AMD Am29N643GT70MVAI parts; the RH-29 carries a
 * 128 Mbit Samsung D311 at 0x00000000 and a 64 Mbit D312 at 0x02000000.
 * The array is read directly; writes go to the chip's command state machine.
 * Geometry, erase/program times, line-fill costs and power-on sector
 * protection come from the per-model description (model.h). */
#ifndef NG_FLASH_H
#define NG_FLASH_H

#include "bus.h"
#include "model.h"

#define NG_FLASH_SECTOR_MAX 256 /* maximum sectors with lock state (RH-29: 135) */

typedef struct NgFlash
{
    NgBus *bus;
    const char *name;
    u32 base;           /* physical address of the part */
    const u8 *array;    /* initial contents (little-endian 16-bit words) */
    u8 *ram;            /* writable overlay, allocated on first program/erase */
    u32 size;           /* bytes of array present */
    const NgFlashPartInfo *part; /* model geometry and timing */
    int model;          /* NgModel */
    int chip_index;     /* 0, 1, ... within the model's flash topology */
    int cycle;          /* position in a command sequence */
    int autoselect;     /* 1 while in autoselect (ID) mode */
    u32 id_bank;        /* bank answering autoselect */
    u32 config;         /* burst configuration register (A12-A19) */
    int status;         /* 1 while reads return the Intel ready status */
    int lock_setup;     /* 0x60 presses seen in the lock/unlock sequence */
    u8 open[NG_FLASH_SECTOR_MAX / 8]; /* RH-29 sector unlock bits */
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

/* Sector erase time in microseconds; 0 = each part's data-sheet typical
 * (the headless test harness can shorten it for faster iteration). */
extern u32 ng_flash_erase_us;

/* Maps the part at `base`; `array` may be shorter (rest reads as erased). */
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
