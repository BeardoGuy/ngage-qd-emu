/* The audio DSP's peripherals: the I/O space of TI's C5509 (the DA250 is
 * in its package and its firmware uses its ports, see docs/HARDWARE.md).
 *
 * Every register the C5509A data manual lists (SPRS205K Tables 3-22 to
 * 3-39) exists with its reset value. What is modelled beyond plain
 * registers is listed in c5509.c; an access that would start something not
 * modelled (a serial port clock, an I2C transfer) is refused with the
 * reason, as the rest of the emulator's strict mode does. */
#ifndef NG_C5509_H
#define NG_C5509_H

#include "ng_types.h"

enum
{
    C5509_NONE = 0,
    C5509_IDLE,
    C5509_EMIF,
    C5509_DMA,
    C5509_RTC,
    C5509_CLKGEN,
    C5509_TIMER,
    C5509_MCBSP,
    C5509_GPIO,
    C5509_REVID,
    C5509_I2C,
    C5509_WDT,
    C5509_MMC,
    C5509_USB,
    C5509_ADC,
    C5509_EBSR
};

#define C5509_CLKIN_HZ 12000000u /* the 12.000 MHz crystal next to the DSP [board] */

/* The DMA controller's access to data space, by word address; 0 when
 * nothing answers there. */
typedef int (*C5509MemRead)(void *ctx, u32 word, u16 *v);
typedef int (*C5509MemWrite)(void *ctx, u32 word, u16 v);

/* A DMA channel's working registers [SPRU587E 2]. */
typedef struct C5509Dma
{
    u32 src, dst;           /* byte addresses */
    u16 csdp, cen;          /* copies of DMA_CSDP and DMA_CEN */
    s16 sei, sfi, dei, dfi; /* element and frame indexes, in bytes */
    u16 elem_left;          /* elements left in the current frame */
    u16 frame_left;         /* frames left in the block, the current one included */
    u8 running;             /* enabled, with a block to move */
    u8 sync;                /* a synchronization event waits (DMA_CSR SYNC) */
    u8 drop;                /* an event was dropped: stop after this element */
    u8 endprog;             /* the block is done: waiting for ENDPROG */
    u32 todo;               /* elements the events so far allow, 0 = waiting */
    u64 due;                /* cycle at which the next element is moved */
} C5509Dma;

typedef struct NgC5509
{
    u16 reg[0x10000];
    u8 periph[0x10000]; /* C5509_*, C5509_NONE for no register */
    u64 lock_at;        /* cycle at which the PLL locks, 0 while not locking */
    u64 timer_at[2];    /* cycle up to which each timer's PSC and TIM are counted */
    u32 irq;            /* interrupt vectors raised since c5509_take_irqs */
    C5509Dma dma[6];
    u8 xsr_full[3]; /* a McBSP's transmit shift register holds a word */
    /* Set by the owner after c5509_reset. */
    C5509MemRead mem_read;
    C5509MemWrite mem_write;
    void *mem_ctx;
    /* A DMA transfer met something not modelled: the reason. */
    int failed;
    char why[160];
} NgC5509;

/* The access results. */
enum
{
    C5509_OK = 1,
    C5509_NO_REGISTER = 0, /* no register at the port */
    C5509_UNMODELLED = -1  /* the register took the write, but what it starts is not modelled */
};

void c5509_reset(NgC5509 *p);
/* now: the DSP's cycle count; why gets the reason when the result is not OK. */
int c5509_read(NgC5509 *p, u16 port, u64 now, u16 *v, char *why, int whylen);
int c5509_write(NgC5509 *p, u16 port, u16 v, u64 now, char *why, int whylen);
const char *c5509_name(u16 port); /* the register's name, NULL for none */
/* Bring the counters and DMA transfers up to cycle now; returns the cycles
 * until the next peripheral event (U64 max for none). When a DMA transfer
 * meets something not modelled, failed is set and why says what. */
u64 c5509_sync(NgC5509 *p, u64 now);
/* The interrupt vectors raised (bit k = vector k), cleared by the call. */
u32 c5509_take_irqs(NgC5509 *p);
/* The CPU clock CLKMD selects, in Hz. */
u32 c5509_cpu_hz(const NgC5509 *p);

#endif
