/* The audio DSP's peripherals (C5509 I/O space): register reset values,
 * the PLL's lock, the timers, the DMA controller, the McBSP transmitter and
 * the strict refusals. */
#include "c5509.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

/* Data space for the DMA: words 0-1FFFFh. */
static u16 mem[0x20000];

static int mem_read(void *ctx, u32 w, u16 *v)
{
    (void)ctx;
    if (w >= 0x20000) {
        return 0;
    }
    *v = mem[w];
    return 1;
}

static int mem_write(void *ctx, u32 w, u16 v)
{
    (void)ctx;
    if (w >= 0x20000) {
        return 0;
    }
    mem[w] = v;
    return 1;
}

static void dma_reset(NgC5509 *p)
{
    c5509_reset(p);
    p->mem_read = mem_read;
    p->mem_write = mem_write;
    memset(mem, 0, sizeof mem);
}

/* Writes a channel's registers: CSDP, CICR, start addresses (bytes), CEN,
 * CFN, then CCR. */
static int dma_setup(NgC5509 *p, int ch, u16 csdp, u16 cicr, u32 src, u32 dst, u16 cen, u16 cfn,
                     u16 ccr, u64 now, char *why)
{
    u16 b = (u16)(0x0C00 + 0x20 * ch);
    c5509_write(p, b, csdp, now, why, 160);
    c5509_write(p, (u16)(b + 2), cicr, now, why, 160);
    c5509_write(p, (u16)(b + 4), (u16)src, now, why, 160);
    c5509_write(p, (u16)(b + 5), (u16)(src >> 16), now, why, 160);
    c5509_write(p, (u16)(b + 6), (u16)dst, now, why, 160);
    c5509_write(p, (u16)(b + 7), (u16)(dst >> 16), now, why, 160);
    c5509_write(p, (u16)(b + 8), cen, now, why, 160);
    c5509_write(p, (u16)(b + 9), cfn, now, why, 160);
    return c5509_write(p, (u16)(b + 1), ccr, now, why, 160);
}

static void test_dma(NgC5509 *p, char *why)
{
    u16 v = 0;
    int k;

    /* unsynchronized, SARAM to SARAM, 16-bit, both post-increment: two
     * frames of three elements, one every 2 cycles; channel 1 */
    dma_reset(p);
    for (k = 0; k < 6; k++) {
        mem[0x10000 + k] = (u16)(0x1110 * (k + 1));
    }
    CHECK_EQ("unsynchronized channel starts",
             dma_setup(p, 1, 0x0001, 0x0028, 0x20000, 0x20100, 3, 2, 0x5080, 100, why), C5509_OK);
    CHECK_EQ("first element in 2", c5509_sync(p, 100), 2);
    c5509_sync(p, 111);
    CHECK_EQ("five elements by cycle 111", mem[0x10084] == 0x5550 && mem[0x10085] == 0, 1);
    c5509_read(p, 0x0C2D, 111, &v, why, 160);
    CHECK_EQ("DMA_CDAC follows", v, 0x010A);
    CHECK_EQ("no interrupt but FRAME yet", c5509_take_irqs(p), 1u << 9);
    c5509_sync(p, 112);
    CHECK_EQ("sixth element", mem[0x10085], 0x6660);
    CHECK_EQ("block: DMAC1 is vector 9", c5509_take_irqs(p), 1u << 9);
    c5509_read(p, 0x0C21, 112, &v, why, 160);
    CHECK_EQ("EN cleared after the block", v, 0x5000);
    c5509_read(p, 0x0C23, 112, &v, why, 160);
    CHECK_EQ("DMA_CSR: BLOCK and FRAME", v, 0x0028);
    c5509_read(p, 0x0C23, 112, &v, why, 160);
    CHECK_EQ("a read clears DMA_CSR", v, 0);
    CHECK_EQ("nothing left to do", c5509_sync(p, 113) == ~(u64)0, 1);

    /* McBSP1 transmitter fed by channel 2 on XEVT1: 32-bit elements from
     * DARAM to DXR2_1/DXR1_1 (byte 5804h); the clock comes from the pin */
    dma_reset(p);
    mem[0x0800] = 0x0002;
    mem[0x0801] = 0x2222;
    mem[0x0802] = 0x0003;
    mem[0x0803] = 0x3333;
    c5509_write(p, 0x2C12, 0x4905, 0, why, 160); /* PCR1: CLKX from the pin */
    c5509_write(p, 0x2C0A, 0x2000, 0, why, 160); /* SRGR2: FSGM 0 */
    CHECK_EQ("channel waits for XEVT1",
             dma_setup(p, 2, 0x0606, 0x0008, 0x1000, 0x5804, 4, 1, 0x1086, 200, why), C5509_OK);
    CHECK_EQ("nothing to do before the event", c5509_sync(p, 205) == ~(u64)0, 1);
    CHECK_EQ("transmitter out of reset", c5509_write(p, 0x2C04, 0x0001, 210, why, 160), C5509_OK);
    c5509_read(p, 0x2C04, 210, &v, why, 160);
    CHECK_EQ("ready and empty", v, 0x0003);
    CHECK_EQ("XEVT1: element in 2", c5509_sync(p, 210), 2);
    CHECK_EQ("XINT1 is vector 7", c5509_take_irqs(p), 1u << 7);
    c5509_sync(p, 220);
    c5509_read(p, 0x2C03, 220, &v, why, 160);
    CHECK_EQ("second word waits in DXR1", v, 0x3333);
    c5509_read(p, 0x2C02, 220, &v, why, 160);
    CHECK_EQ("DXR2 first", v, 0x0003);
    c5509_read(p, 0x2C04, 220, &v, why, 160);
    CHECK_EQ("not ready, shift register full", v, 0x0005);
    c5509_read(p, 0x0C4C, 220, &v, why, 160);
    CHECK_EQ("DMA_CSAC after two elements", v, 0x1008);
    CHECK_EQ("waits for the transmit clock", c5509_sync(p, 221) == ~(u64)0, 1);
    CHECK_EQ("sample rate generator", c5509_write(p, 0x2C04, 0x00C1, 230, why, 160), C5509_OK);
    CHECK_EQ("transmitting on its own clock refused",
             c5509_write(p, 0x2C12, 0x4B05, 230, why, 160), C5509_UNMODELLED);

    /* a dropped event: channel 3 on timer 0, which fires every cycle */
    dma_reset(p);
    mem[0x10000] = 0xBEEF;
    dma_setup(p, 3, 0x0001, 0x0002, 0x20000, 0x20200, 4, 1, 0x008D, 300, why);
    c5509_write(p, 0x1001, 0, 300, why, 160);
    c5509_write(p, 0x1002, 0x0430, 300, why, 160);
    c5509_write(p, 0x1002, 0x0020, 300, why, 160);
    c5509_sync(p, 301);
    c5509_sync(p, 302);
    c5509_sync(p, 303);
    CHECK_EQ("the element before the drop", mem[0x10100], 0xBEEF);
    c5509_read(p, 0x0C61, 303, &v, why, 160);
    CHECK_EQ("drop stops the channel", v & 0x80, 0);
    c5509_read(p, 0x0C63, 303, &v, why, 160);
    CHECK_EQ("DMA_CSR: DROP", v & 0x02, 0x02);
    CHECK_EQ("DMAC3 is vector 21", (c5509_take_irqs(p) >> 21) & 1, 1);

    /* refused: 8-bit elements */
    dma_reset(p);
    CHECK_EQ("8-bit elements refused",
             dma_setup(p, 0, 0x0000, 0, 0x20000, 0x20100, 1, 1, 0x0080, 0, why), C5509_UNMODELLED);
}

void test_c5509(void)
{
    NgC5509 *p = (NgC5509 *)malloc(sizeof *p);
    char why[160];
    u16 v = 0;
    if (!p) {
        CHECK_EQ("allocates", 0, 1);
        return;
    }
    c5509_reset(p);

    /* reset values from the data manual */
    CHECK_EQ("CLKMD reset", c5509_read(p, 0x1C00, 0, &v, why, sizeof why), C5509_OK);
    CHECK_EQ("CLKMD = 2002h", v, 0x2002);
    c5509_read(p, 0x1002, 0, &v, why, sizeof why);
    CHECK_EQ("TCR0 = 0010h (stopped)", v, 0x0010);
    c5509_read(p, 0x3C02, 0, &v, why, sizeof why);
    CHECK_EQ("I2CSTR = 0100h", v, 0x0100);
    c5509_read(p, 0x6C00, 0, &v, why, sizeof why);
    CHECK_EQ("EBSR = 0003h", v, 0x0003);
    CHECK_EQ("register name", c5509_name(0x0C01)[4], 'C'); /* DMA_CCR0 */
    CHECK_EQ("no register", c5509_read(p, 0x5000, 0, &v, why, sizeof why), C5509_NO_REGISTER);

    /* the PLL: x5 from 12 MHz, locked 100 us of the 12 MHz input later */
    CHECK_EQ("CLKMD write", c5509_write(p, 0x1C00, 0x0290, 100, why, sizeof why), C5509_OK);
    c5509_read(p, 0x1C00, 1299, &v, why, sizeof why);
    CHECK_EQ("locking: LOCK 0, BREAKLN kept", v, 0x0292);
    CHECK_EQ("bypass clock while locking", c5509_cpu_hz(p), 12000000u);
    c5509_read(p, 0x1C00, 1300, &v, why, sizeof why);
    CHECK_EQ("locked", v, 0x0293);
    CHECK_EQ("PLL clock", c5509_cpu_hz(p), 60000000u);

    /* timer 0: TDDR 1, PRD 9: TINT every 20 cycles, auto-reloaded */
    c5509_write(p, 0x1003, 0x0001, 0, why, sizeof why);
    c5509_write(p, 0x1001, 9, 0, why, sizeof why);
    c5509_write(p, 0x1002, 0x0430, 0, why, sizeof why); /* TLB, ARB, stopped */
    c5509_read(p, 0x1000, 0, &v, why, sizeof why);
    CHECK_EQ("TLB loads TIM", v, 9);
    CHECK_EQ("start", c5509_write(p, 0x1002, 0x0020, 0, why, sizeof why), C5509_OK);
    CHECK_EQ("first TINT in 20", c5509_sync(p, 0), 20);
    c5509_sync(p, 19);
    CHECK_EQ("no TINT yet", c5509_take_irqs(p), 0);
    c5509_sync(p, 20);
    CHECK_EQ("TINT0 is vector 4", c5509_take_irqs(p), 1u << 4);
    c5509_read(p, 0x1000, 23, &v, why, sizeof why);
    CHECK_EQ("TIM counts after the reload", v, 8);
    c5509_read(p, 0x1003, 23, &v, why, sizeof why);
    CHECK_EQ("PSC counts", (v >> 6) & 15, 0);
    CHECK_EQ("next TINT", c5509_sync(p, 23), 17);
    c5509_sync(p, 23 + 17 + 40);
    CHECK_EQ("several periods: one flag", c5509_take_irqs(p), 1u << 4);
    CHECK_EQ("TIM is read only", c5509_write(p, 0x1000, 3, 80, why, sizeof why), C5509_OK);
    c5509_read(p, 0x1000, 80, &v, why, sizeof why);
    CHECK_EQ("TIM kept", v, 9);
    CHECK_EQ("timer without auto-reload refused", c5509_write(p, 0x2402, 0x0000, 80, why, sizeof why),
             C5509_UNMODELLED);

    /* McBSP: the receiver waits for a clock */
    CHECK_EQ("McBSP receiver", c5509_write(p, 0x2C05, 0x0001, 80, why, sizeof why), C5509_OK);

    /* peripherals not modelled yet */
    CHECK_EQ("RTC refused", c5509_read(p, 0x1800, 80, &v, why, sizeof why), C5509_UNMODELLED);
    CHECK_EQ("USB clock refused", c5509_write(p, 0x1E00, 0, 80, why, sizeof why), C5509_UNMODELLED);

    test_dma(p, why);
    free(p);
}
