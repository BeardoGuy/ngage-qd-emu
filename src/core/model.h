/* N-GAGE-QD-emu: per-model N-Gage (NEM-4) and N-Gage QD (RH-29)
 * hardware facts, ported from the measured values in ngagesdk/ngage-emu's
 * model.c and docs/HARDWARE.md.
 *
 * The two phones share the N-Gage name and most of the UPP_WD2, but differ
 * in flash geometry and timing, panel, clock divider, DMA controller and
 * several reset/idle register values.  Everything here is selected from the
 * detected model, never by hand. */
#ifndef NG_MODEL_H
#define NG_MODEL_H

#include "nokiafw.h"
#include "ng_types.h"

#define NG_MODEL_MAX_CHIPS 3

/* One flash chip: its last 64 KB are boot sectors, the rest 64 KB sectors. */
typedef struct NgFlashPartInfo
{
    const char *name;
    u32 base;                            /* physical address */
    u32 size;                            /* bytes */
    u32 image;                           /* offset in the 24 MB flash image */
    u32 bank;                            /* bytes per simultaneous bank */
    u32 boot;                            /* bytes per boot sector (top 64 KB) */
    u32 erase_us, boot_us, erase_max_us; /* typical sector / boot / max times */
    int fill, ifill;                     /* D- and I-cache line-fill cycles */
    int protects;                        /* sectors locked at power-on */
    u16 id[5];                           /* autoselect words 00,01,0E,0F,03 */
} NgFlashPartInfo;

/* A device time: bus ticks plus extra CPU cycles. */
typedef struct NgBusTime
{
    u8 ticks;
    u8 cycles;
} NgBusTime;

/* DMA timing: see docs/HARDWARE.md "DMA controller" and "N-Gage QD". */
typedef struct NgDmaSpeed
{
    NgBusTime word, write, read, flash_read;
    u8 row, flash, lcd, later;
} NgDmaSpeed;

typedef struct NgModelHw
{
    NgModel id;
    const char *name;
    const char *type;
    int chips;
    NgFlashPartInfo chip[NG_MODEL_MAX_CHIPS];
    u32 pmm;            /* image offset of ENOS's 64 KB PMM catalogue */
    u32 cdrive;         /* image offset of C: (4 MB) */
    int has_adsp;       /* separate TI audio DSP and its flash */
    int lcd_bits;       /* panel colour bits: 12 (4:4:4) or 16 (5:6:5) */
    u16 lcd_id;         /* first byte the RH-29 panel returns to command 0x04 */
    u16 chip_rev;       /* 0x0C14B000 chip revision register */
    u16 genio[2];       /* idle levels of GENIO inputs, ports A and B */
    const char *battery;
    int battery_mah;
    u16 zocus_id;       /* Zocus serial-bus register 0x80 */
    u16 zocus_97;
    u16 zocus_ref, zocus_sample;
    u16 pins;           /* 0x0C14F000 reset value */
    u32 memctl[3];      /* memory controller +0C, +2C, +4C values */
    u32 gpio_in;        /* externally pulled-up GPIO input bits */
    NgDmaSpeed dma;
    u32 key_hold;       /* 32 kHz cycles the power key stays latched */
    u16 adc[14];        /* UEM ADC channels 0-13, raw */
    const char *files;
} NgModelHw;

const NgModelHw *ng_model_hw(NgModel model);

#endif
