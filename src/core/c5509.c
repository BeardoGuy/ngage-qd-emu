/* The audio DSP's peripherals (C5509 I/O space), see c5509.h.
 *
 * Modelled:
 * - registers of the EMIF, DMA, clock generator (CLKMD), timers, McBSPs,
 *   GPIO, I2C, external bus selection and idle control, with their reset
 *   values [SPRS205K 3.x]; bits the manual leaves undefined reset to 0
 *   [HYP];
 * - CLKMD [SPRU317K 3]: LOCK and BREAKLN are read only; enabling the PLL
 *   starts its phase-locking sequence, and LOCK reads 1 once it is done,
 *   after 100 us of the input clock (TI's rule of thumb, [HYP] for the
 *   real lock time); the CLKMD pin is taken to be low (reset 2002h, DIV1)
 *   [HYP];
 * - timers 0 and 1 [SPRU595C 1]: counted from the CPU clock (one cycle
 *   of the core, see c55x.c): PSC counts TDDR..0, then TIM counts down;
 *   one count after TIM is 0 TINT is raised (vectors 4 and 22, SPRS205K
 *   Table 3-40) and with ARB both reload; TLB loads them while set; TIM
 *   and PSC are read only;
 * - GPIO inputs read 0 [HYP].
 * - the DMA controller [SPRU587E]: six channels with working registers
 *   copied from the configuration registers on enable and, with AUTOINIT,
 *   between blocks (REPEAT, ENDPROG); synchronization events (McBSP
 *   transmit and receive, timers) with element or frame synchronization,
 *   latched while the channel is off, dropped while one still waits;
 *   16- and 32-bit elements (32-bit: the even word first) between the
 *   memory ports and the peripheral port; constant, post-increment,
 *   single- and double-index addressing; the HALF, FRAME, LAST, BLOCK and
 *   DROP events with their interrupts (DMAC0-5, vectors 18, 9, 20, 21, 14,
 *   15, SPRS205K Table 3-40); DMA_CSR cleared by a read (SYNC stays: it is
 *   the request's state [HYP]); DMA_CSAC and DMA_CDAC. An element is moved
 *   2 cycles after its event, or after the previous element: one cycle to
 *   read and one to write, TI's best case (SPRU587E 12) [HYP for the
 *   peripheral port and the EMIF]; the channels do not compete for ports
 *   [HYP];
 * - a McBSP transmitter [SPRU592E 4.5]: out of reset it is ready (XRDY)
 *   and empty (XEMPTY = 0); a word written to DXR1 goes to the empty shift
 *   register at once and XRDY is set again; the next word waits in DXR1
 *   for the transmit clock, which no device drives yet [HYP]. Each time
 *   XRDY is set the McBSP sends XEVT to the DMA and, with XINTM = 0, XINT;
 * - a McBSP receiver can leave reset and waits for its clock and frame
 *   sync; the sample rate generator and frame sync generator can run.
 *   A side whose clock or frame sync comes from a pin waits for the device
 *   on the other end, which is not modelled yet [HYP];
 * Refused (strict): a timer started without auto-reload (what it does at 0
 * is not documented), a timer clocked from its pin, a McBSP side that
 * would shift data on its own clock and frame sync, digital loopback, an
 * I2C start or stop, the
 * watchdog enabled, any access to the RTC, watchdog, MMC/SD, USB, ADC and
 * revision registers and the USB clock registers, which are not modelled
 * yet; 8-bit DMA elements, a DMA address outside its port (a time-out on
 * the chip), a DMA access to a register the DMA cannot reach (SPRU587E
 * Table 13) or to the CPU's memory-mapped registers. */
#include "c5509.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct Reg
{
    u16 port;
    u8 periph;
    const char *name;
    u16 reset, undef;
} Reg;

static const Reg regs[] = {
#include "c5509_regs.h"
};

#define NREGS ((int)(sizeof regs / sizeof regs[0]))

#define CLKMD       0x1C00u
#define CLKMD_LOCK  (1u << 0)
#define CLKMD_BRKLN (1u << 1)
#define CLKMD_PLLEN (1u << 4)
#define LOCK_US     100u

static int find(u16 port)
{
    int lo = 0, hi = NREGS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (regs[mid].port == port) {
            return mid;
        }
        if (regs[mid].port < port) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return -1;
}

const char *c5509_name(u16 port)
{
    int i = find(port);
    return i < 0 ? NULL : regs[i].name;
}

void c5509_reset(NgC5509 *p)
{
    int i;
    memset(p, 0, sizeof *p);
    for (i = 0; i < NREGS; i++) {
        p->reg[regs[i].port] = regs[i].reset;
        p->periph[regs[i].port] = regs[i].periph;
    }
}

static u32 bypass_div(u16 clkmd)
{
    u32 d = (clkmd >> 2) & 3;
    return d == 0 ? 1 : d == 1 ? 2
                               : 4;
}

u32 c5509_cpu_hz(const NgC5509 *p)
{
    u16 m = p->reg[CLKMD];
    if (m & CLKMD_LOCK) {
        u32 mult = (m >> 7) & 0x1F, div = ((m >> 5) & 3) + 1;
        return (u32)((u64)C5509_CLKIN_HZ * mult / div);
    }
    return C5509_CLKIN_HZ / bypass_div(m);
}

static void clkmd_update(NgC5509 *p, u64 now)
{
    if (p->lock_at && now >= p->lock_at) {
        p->reg[CLKMD] |= CLKMD_LOCK;
        p->lock_at = 0;
    }
}

static void dma_event(NgC5509 *p, int sync, u64 at);

/* ---- timers ---- */

static const u16 timer_base[2] = { 0x1000, 0x2400 };
static const int timer_vec[2] = { 4, 22 };
#define TCR_TSS (1u << 4)
#define TCR_ARB (1u << 5)
#define TCR_TLB (1u << 10)

static int timer_running(const NgC5509 *p, int t)
{
    return !(p->reg[timer_base[t] + 2] & TCR_TSS);
}

/* Cycles until TINT from the current counts: PSC + 1 cycles to the first
 * TIM step, TDDR + 1 for each next one, TIM + 1 steps to TINT. */
static u64 timer_left(const NgC5509 *p, int t)
{
    u16 b = timer_base[t];
    u64 psc = (p->reg[b + 3] >> 6) & 15, tddr = p->reg[b + 3] & 15, tim = p->reg[b];
    return psc + 1 + tim * (tddr + 1);
}

static void timer_count(NgC5509 *p, int t, u64 now)
{
    u16 b = timer_base[t];
    u64 n = now - p->timer_at[t];
    p->timer_at[t] = now;
    if (!timer_running(p, t)) {
        return;
    }
    while (n) {
        u64 left = timer_left(p, t), tddr = p->reg[b + 3] & 15, psc = (p->reg[b + 3] >> 6) & 15;
        u64 tim = p->reg[b];
        if (n >= left) { /* TINT, then the reload (ARB is set while running) */
            n -= left;
            p->irq |= 1u << timer_vec[t];
            dma_event(p, t ? 14 : 13, now - n); /* TINT is a DMA event too */
            p->reg[b] = p->reg[b + 1];
            p->reg[b + 3] = (u16)((p->reg[b + 3] & 15) | ((p->reg[b + 3] & 15) << 6));
            if (n >= (tddr + 1) * ((u64)p->reg[b + 1] + 1)) {
                n %= (tddr + 1) * ((u64)p->reg[b + 1] + 1); /* more periods: one flag */
            }
            continue;
        }
        if (n <= psc) {
            psc -= n;
        } else {
            n -= psc + 1;
            tim -= 1 + n / (tddr + 1);
            psc = tddr - n % (tddr + 1);
        }
        p->reg[b] = (u16)tim;
        p->reg[b + 3] = (u16)((p->reg[b + 3] & 15) | (psc << 6));
        n = 0;
    }
}

static void timer_load(NgC5509 *p, int t)
{
    u16 b = timer_base[t];
    p->reg[b] = p->reg[b + 1];
    p->reg[b + 3] = (u16)((p->reg[b + 3] & 15) | ((p->reg[b + 3] & 15) << 6));
}

/* ---- DMA ---- */

#define DMA_GSCR           0x0E02u
#define DMA_CCR_EN         (1u << 7)
#define DMA_CCR_FS         (1u << 5)
#define DMA_CCR_AUTOINIT   (1u << 8)
#define DMA_CCR_REPEAT     (1u << 9)
#define DMA_CCR_ENDPROG    (1u << 11)
#define DMA_CSR_SYNC       (1u << 6)
#define DMA_BLOCK          (1u << 5) /* the event bits of DMA_CICR and DMA_CSR */
#define DMA_LAST           (1u << 4)
#define DMA_FRAME          (1u << 3)
#define DMA_HALF           (1u << 2)
#define DMA_DROP           (1u << 1)
#define DMA_ALL            0xFFFFFFFFu /* an unsynchronized channel: no limit */
#define DMA_ELEMENT_CYCLES 2u

static const int dma_vec[6] = { 18, 9, 20, 21, 14, 15 };

static u16 dma_base(int ch)
{
    return (u16)(0x0C00u + 0x20u * (unsigned)ch);
}

static int dma_fail(NgC5509 *p, int ch, const char *fmt, ...)
{
    C5509Dma *d = &p->dma[ch];
    if (!p->failed) {
        va_list ap;
        int n = snprintf(p->why, sizeof p->why, "DMA channel %d: ", ch);
        va_start(ap, fmt);
        vsnprintf(p->why + n, sizeof p->why - (size_t)n, fmt, ap);
        va_end(ap);
        p->failed = 1;
    }
    d->running = 0;
    d->todo = 0;
    return 0;
}

static void dma_note(NgC5509 *p, int ch, u16 ev)
{
    u16 b = dma_base(ch);
    if (p->reg[b + 2] & ev) {
        p->reg[b + 3] |= ev;
        p->irq |= 1u << dma_vec[ch];
    }
}

/* Elements one event lets through: the rest of the frame with frame
 * synchronization, else one. */
static u32 dma_quota(const NgC5509 *p, int ch)
{
    const C5509Dma *d = &p->dma[ch];
    return (p->reg[dma_base(ch) + 1] & DMA_CCR_FS) ? d->elem_left : 1;
}

static void dma_serve(NgC5509 *p, int ch, u64 at)
{
    C5509Dma *d = &p->dma[ch];
    if (d->running && !d->endprog && !d->todo && d->sync) {
        d->todo = dma_quota(p, ch);
        d->due = at + DMA_ELEMENT_CYCLES;
    }
}

/* Copy the configuration registers to the working registers. */
static int dma_load(NgC5509 *p, int ch, u64 at)
{
    C5509Dma *d = &p->dma[ch];
    u16 b = dma_base(ch), csdp = p->reg[b];
    int sport = (csdp >> 2) & 15, dport = (csdp >> 9) & 15, enh = p->reg[DMA_GSCR] & 1;
    d->csdp = csdp;
    d->src = ((u32)(p->reg[b + 5] & (sport == 3 ? 1 : 0xFF)) << 16) | p->reg[b + 4];
    d->dst = ((u32)(p->reg[b + 7] & (dport == 3 ? 1 : 0xFF)) << 16) | p->reg[b + 6];
    d->cen = d->elem_left = p->reg[b + 8];
    d->frame_left = p->reg[b + 9];
    d->sfi = (s16)p->reg[b + 10];
    d->sei = (s16)p->reg[b + 11];
    d->dei = enh ? (s16)p->reg[b + 14] : d->sei;
    d->dfi = enh ? (s16)p->reg[b + 15] : d->sfi;
    d->endprog = 0;
    d->drop = 0;
    p->reg[b + 1] = (u16)(p->reg[b + 1] & ~DMA_CCR_ENDPROG);
    d->running = 1;
    d->todo = 0;
    if (!d->elem_left || !d->frame_left) {
        return dma_fail(p, ch, "a block of no elements or no frames not modelled");
    }
    if ((csdp & 3) != 1 && (csdp & 3) != 2) {
        return dma_fail(p, ch, "%s (DMA_CSDP %04X) not modelled",
                        (csdp & 3) ? "a reserved data type" : "8-bit elements", (unsigned)csdp);
    }
    if (sport > 3 || dport > 3) {
        return dma_fail(p, ch, "a reserved port (DMA_CSDP %04X) not modelled", (unsigned)csdp);
    }
    if (!(p->reg[b + 1] & 0x1F)) {
        d->todo = DMA_ALL;
        d->due = at + DMA_ELEMENT_CYCLES;
    }
    dma_serve(p, ch, at);
    return 1;
}

static void dma_stop(NgC5509 *p, int ch)
{
    C5509Dma *d = &p->dma[ch];
    d->running = 0;
    d->todo = 0;
    d->endprog = 0;
    p->reg[dma_base(ch) + 1] = (u16)(p->reg[dma_base(ch) + 1] & ~DMA_CCR_EN);
}

/* A synchronization event (DMA_CCR SYNC code) at cycle at. */
static void dma_event(NgC5509 *p, int sync, u64 at)
{
    int ch;
    for (ch = 0; ch < 6; ch++) {
        C5509Dma *d = &p->dma[ch];
        u16 b = dma_base(ch);
        if ((p->reg[b + 1] & 0x1F) != sync) {
            continue;
        }
        if (d->sync && d->running) {
            d->drop = 1; /* the previous one is not served yet [SPRU587E 10.3] */
            continue;
        }
        d->sync = 1; /* latched while the channel is off [SPRU587E 10] */
        p->reg[b + 3] |= DMA_CSR_SYNC;
        dma_serve(p, ch, at);
    }
}

/* One port access of a 16-bit word at byte address a. */
static int dma_access(NgC5509 *p, int ch, int port, u32 a, u16 *v, int write, u64 at)
{
    if (port == 3) {
        u16 io = (u16)(a >> 1);
        u8 per = p->periph[io];
        char why[160];
        int r;
        if (per == C5509_NONE || per == C5509_TIMER || per == C5509_EMIF || per == C5509_CLKGEN ||
            per == C5509_DMA || per == C5509_EBSR) {
            return dma_fail(p, ch, "access to port %04X, which the DMA cannot reach, not modelled",
                            (unsigned)io);
        }
        r = write ? c5509_write(p, io, *v, at, why, (int)sizeof why)
                  : c5509_read(p, io, at, v, why, (int)sizeof why);
        if (r != C5509_OK) {
            return dma_fail(p, ch, "%s", why);
        }
        return 1;
    }
    if (port == 1 ? a >= 0x10000 : port == 0 ? a < 0x10000 || a >= 0x40000
                                             : a < 0x40000) {
        return dma_fail(p, ch, "byte address %06X not on its port (a time-out) not modelled",
                        (unsigned)a);
    }
    if (a < 0xC0) {
        return dma_fail(p, ch, "access to the CPU's register at byte %06X not modelled",
                        (unsigned)a);
    }
    if (!(write ? p->mem_write && p->mem_write(p->mem_ctx, a >> 1, *v)
                : p->mem_read && p->mem_read(p->mem_ctx, a >> 1, v))) {
        return dma_fail(p, ch, "byte address %06X outside the modelled memory", (unsigned)a);
    }
    return 1;
}

/* The address after an element [SPRU587E 8, Table 10]: the indexes count
 * from the element's last byte. */
static u32 dma_next(u32 a, int mode, int size, s16 ei, s16 fi, int frame_end, u32 mask)
{
    switch (mode) {
    case 0:
        return a;
    case 1:
        return (a + (u32)size) & mask;
    case 2:
        return (u32)(a + (u32)size - 1 + (u32)(s32)ei) & mask;
    default:
        return (u32)(a + (u32)size - 1 + (u32)(s32)(frame_end ? fi : ei)) & mask;
    }
}

static void dma_element(NgC5509 *p, int ch)
{
    C5509Dma *d = &p->dma[ch];
    u16 b = dma_base(ch), ccr = p->reg[b + 1], buf[2];
    int size = (d->csdp & 3) == 2 ? 4 : 2, k, frame_end, done;
    int sport = (d->csdp >> 2) & 15, dport = (d->csdp >> 9) & 15;
    u64 at = d->due;
    if ((d->src | d->dst) & (u32)(size - 1)) {
        dma_fail(p, ch, "unaligned element at byte %06X not modelled",
                 (unsigned)((d->src & (u32)(size - 1)) ? d->src : d->dst));
        return;
    }
    if (d->elem_left == d->cen && d->frame_left == 1) {
        dma_note(p, ch, DMA_LAST); /* the last frame starts */
    }
    for (k = 0; k < size / 2; k++) {
        if (!dma_access(p, ch, sport, d->src + 2u * (u32)k, &buf[k], 0, at)) {
            return;
        }
    }
    d->sync = 0; /* cleared by the first read [SPRU587E 10.2] */
    p->reg[b + 3] = (u16)(p->reg[b + 3] & ~DMA_CSR_SYNC);
    for (k = 0; k < size / 2; k++) {
        if (!dma_access(p, ch, dport, d->dst + 2u * (u32)k, &buf[k], 1, at)) {
            return;
        }
    }
    d->elem_left--;
    frame_end = d->elem_left == 0;
    d->src = dma_next(d->src, (ccr >> 12) & 3, size, d->sei, d->sfi, frame_end,
                      sport == 3 ? 0x1FFFFu : 0xFFFFFFu);
    d->dst = dma_next(d->dst, (ccr >> 14) & 3, size, d->dei, d->dfi, frame_end,
                      dport == 3 ? 0x1FFFFu : 0xFFFFFFu);
    p->reg[b + 12] = (u16)d->src;
    p->reg[b + 13] = (u16)d->dst;
    done = d->cen - d->elem_left;
    if (done > d->elem_left && done - 1 <= d->elem_left + 1) {
        dma_note(p, ch, DMA_HALF); /* more moved than left [SPRU587E Table 5] */
    }
    if (d->todo != DMA_ALL) {
        d->todo--;
    }
    d->due = at + DMA_ELEMENT_CYCLES;
    if (frame_end) {
        dma_note(p, ch, DMA_FRAME);
        if (d->todo != DMA_ALL) {
            d->todo = 0;
        }
        if (--d->frame_left == 0) {
            dma_note(p, ch, DMA_BLOCK);
            ccr = p->reg[b + 1];
            if (!(ccr & DMA_CCR_AUTOINIT)) {
                dma_stop(p, ch);
            } else if ((ccr & DMA_CCR_REPEAT) || (ccr & DMA_CCR_ENDPROG)) {
                dma_load(p, ch, at);
            } else {
                d->endprog = 1;
                d->todo = 0;
            }
        } else {
            d->elem_left = d->cen;
        }
    }
    if (d->drop) {
        dma_note(p, ch, DMA_DROP);
        dma_stop(p, ch); /* after the current element [SPRU587E 10.3] */
        return;
    }
    dma_serve(p, ch, at);
}

static void dma_run(NgC5509 *p, u64 now)
{
    while (!p->failed) {
        int ch, best = -1;
        for (ch = 0; ch < 6; ch++) {
            const C5509Dma *d = &p->dma[ch];
            if (d->running && d->todo && d->due <= now && (best < 0 || d->due < p->dma[best].due)) {
                best = ch;
            }
        }
        if (best < 0) {
            return;
        }
        dma_element(p, best);
    }
}

/* ---- McBSP transmitters ---- */

#define SPCR2_XRST   (1u << 0)
#define SPCR2_XRDY   (1u << 1)
#define SPCR2_XEMPTY (1u << 2) /* 0: empty */

static const int xevt_sync[3] = { 2, 6, 10 }; /* SPRS205K Table 3-4 */
static const int xint_vec[3] = { 17, 7, 13 }; /* SPRS205K Table 3-40 */

static u16 mcbsp_base(int n)
{
    return (u16)(0x2800u + 0x400u * (unsigned)n);
}

/* XRDY set: XEVT to the DMA and, with XINTM = 0, XINT [SPRU592E 4.4.2]. */
static void mcbsp_xrdy(NgC5509 *p, int n, u64 at)
{
    u16 spcr2 = (u16)(mcbsp_base(n) + 4);
    p->reg[spcr2] |= SPCR2_XRDY;
    if (!((p->reg[spcr2] >> 4) & 3)) {
        p->irq |= 1u << xint_vec[n];
    }
    dma_event(p, xevt_sync[n], at);
}

/* DXR1 written: an empty shift register takes the word at once [HYP: no
 * clock edge needed]; otherwise it waits for the transmit clock. */
static void mcbsp_dxr1(NgC5509 *p, int n, u64 at)
{
    u16 spcr2 = (u16)(mcbsp_base(n) + 4);
    if (!(p->reg[spcr2] & SPCR2_XRST)) {
        return;
    }
    p->reg[spcr2] = (u16)(p->reg[spcr2] & ~SPCR2_XRDY);
    if (!p->xsr_full[n]) {
        p->xsr_full[n] = 1;
        p->reg[spcr2] |= SPCR2_XEMPTY;
        mcbsp_xrdy(p, n, at);
    }
}

/* Whether McBSP n would shift data with what it has: a side shifts once
 * it is out of reset and has a clock and a frame sync. A clock or frame
 * sync from a pin needs the device on the other end, which is not
 * modelled, so that side waits; the sample rate generator (GRST, FRST)
 * drives a side whose PCR bits select it [SPRU592E 3]. PCR: CLKRM 8, CLKXM
 * 9, FSRM 10, FSXM 11; SRGR2: FSGM 12; SPCR1: DLB 15. Returns what is not
 * modelled, NULL for nothing. */
static const char *mcbsp_shifts(const NgC5509 *p, int n)
{
    u16 b = mcbsp_base(n), spcr1 = p->reg[b + 5], spcr2 = p->reg[b + 4];
    u16 pcr = p->reg[b + 0x12], srgr2 = p->reg[b + 0x0A];
    int grst = (spcr2 >> 6) & 1, fsg = grst && ((spcr2 >> 7) & 1);
    int rx_clk = (pcr >> 8) & 1 ? grst : 0, rx_fs = (pcr >> 10) & 1 ? fsg : 0;
    int tx_clk = (pcr >> 9) & 1 ? grst : 0;
    int tx_fs = (pcr >> 11) & 1 ? ((srgr2 >> 12) & 1 ? fsg : 1) : 0; /* FSGM 0: on DXR copy */
    if (spcr1 & 0x8000) {
        return "a McBSP in digital loopback";
    }
    if ((spcr1 & 1) && rx_clk && rx_fs) {
        return "a McBSP receiving on its own clock and frame sync";
    }
    if ((spcr2 & 1) && tx_clk && tx_fs) {
        return "a McBSP transmitting on its own clock";
    }
    return NULL;
}

/* A CPU write to a DMA register (already stored). */
static void dma_write(NgC5509 *p, u16 port, u16 old, u64 now)
{
    int ch = (port - 0x0C00) >> 5, off = port & 0x1F;
    u16 v = p->reg[port];
    if (port >= 0x0E00) {
        return;
    }
    switch (off) {
    case 1:
        if (!(old & DMA_CCR_EN) && (v & DMA_CCR_EN)) {
            dma_load(p, ch, now);
        } else if ((old & DMA_CCR_EN) && !(v & DMA_CCR_EN)) {
            dma_stop(p, ch);
        } else if (p->dma[ch].endprog && (v & DMA_CCR_ENDPROG)) {
            dma_load(p, ch, now);
        }
        break;
    case 2:
        p->reg[port] = (u16)(v & 0x3F);
        break;
    case 3: /* DMA_CSR: read only */
        p->reg[port] = old;
        break;
    default:
        break;
    }
}

u64 c5509_sync(NgC5509 *p, u64 now)
{
    u64 next = ~(u64)0;
    int t;
    clkmd_update(p, now);
    for (t = 0; t < 2; t++) {
        timer_count(p, t, now);
        if (timer_running(p, t) && timer_left(p, t) < next) {
            next = timer_left(p, t);
        }
    }
    dma_run(p, now);
    for (t = 0; t < 6; t++) {
        const C5509Dma *d = &p->dma[t];
        if (d->running && d->todo && d->due > now && d->due - now < next) {
            next = d->due - now;
        }
    }
    if (p->lock_at && p->lock_at - now < next) {
        next = p->lock_at - now;
    }
    return next;
}

u32 c5509_take_irqs(NgC5509 *p)
{
    u32 v = p->irq;
    p->irq = 0;
    return v;
}

/* A write to timer t's registers (offset 0-3). */
static int timer_write(NgC5509 *p, int t, int off, u16 v, char *why, int whylen);

static int refuse(char *why, int whylen, const char *what, u16 port)
{
    const char *n = c5509_name(port);
    snprintf(why, (size_t)whylen, "%s (port %04X, %s) not modelled", what, (unsigned)port,
             n ? n : "?");
    return C5509_UNMODELLED;
}

static int modelled(u8 periph)
{
    switch (periph) {
    case C5509_IDLE:
    case C5509_EMIF:
    case C5509_DMA:
    case C5509_CLKGEN:
    case C5509_TIMER:
    case C5509_MCBSP:
    case C5509_GPIO:
    case C5509_I2C:
    case C5509_EBSR:
        return 1;
    default:
        return 0;
    }
}

int c5509_read(NgC5509 *p, u16 port, u64 now, u16 *v, char *why, int whylen)
{
    u8 per = p->periph[port];
    if (per == C5509_NONE) {
        return C5509_NO_REGISTER;
    }
    if (!modelled(per) || (per == C5509_CLKGEN && port != CLKMD)) {
        *v = p->reg[port];
        return refuse(why, whylen, "read", port);
    }
    if (port == CLKMD) {
        clkmd_update(p, now);
    }
    if (per == C5509_TIMER) {
        timer_count(p, port >= 0x2400, now);
    }
    *v = p->reg[port];
    if (port == 0x3401) { /* IODATA: inputs read 0 [HYP] */
        *v &= p->reg[0x3400];
    }
    if (per == C5509_DMA && port < 0x0E00 && (port & 0x1F) == 3) {
        p->reg[port] &= DMA_CSR_SYNC; /* a read clears the event bits [SPRU587E 14.5] */
    }
    return C5509_OK;
}

int c5509_write(NgC5509 *p, u16 port, u16 v, u64 now, char *why, int whylen)
{
    u8 per = p->periph[port];
    u16 old;
    if (per == C5509_NONE) {
        return C5509_NO_REGISTER;
    }
    if (!modelled(per) || (per == C5509_CLKGEN && port != CLKMD)) {
        p->reg[port] = v;
        return refuse(why, whylen, "write", port);
    }
    if (port == CLKMD) {
        /* bit 15 reads 0; LOCK and BREAKLN are read only */
        u16 keep = (u16)(p->reg[CLKMD] & (CLKMD_LOCK | CLKMD_BRKLN));
        v = (u16)((v & 0x7FFC) | keep);
        if (v & CLKMD_PLLEN) {
            /* (re)start the phase-locking sequence in bypass mode */
            v = (u16)(v & ~CLKMD_LOCK);
            p->lock_at = now + (u64)C5509_CLKIN_HZ / bypass_div(v) / 1000000u * LOCK_US;
            if (!p->lock_at) {
                p->lock_at = 1;
            }
        } else {
            v = (u16)(v & ~CLKMD_LOCK);
            p->lock_at = 0;
        }
        p->reg[CLKMD] = v;
        return C5509_OK;
    }
    if (per == C5509_TIMER) {
        int t = port >= 0x2400;
        timer_count(p, t, now);
        return timer_write(p, t, port & 3, v, why, whylen);
    }
    old = p->reg[port];
    p->reg[port] = v;
    switch (per) {
    case C5509_DMA:
        dma_write(p, port, old, now);
        if (p->failed) {
            p->failed = 0;
            snprintf(why, (size_t)whylen, "%s", p->why);
            return C5509_UNMODELLED;
        }
        break;
    case C5509_MCBSP:
    {
        /* SPCR1: RRDY, RFULL (1, 2) read only, RRST bit 0; SPCR2: XRDY,
         * XEMPTY (1, 2) read only, XRST bit 0, GRST bit 6, FRST bit 7
         * [SPRU592E 12] */
        int n = (port - 0x2800) >> 10, off = port & 0xFF;
        if (off == 5) {
            /* the receiver can leave reset: its clock is the pin or the
             * sample rate generator, which is refused, so it waits */
            p->reg[port] = (u16)((v & ~6u) | (old & 6u));
        } else if (off == 4) {
            p->reg[port] = (u16)((v & ~6u) | (old & 6u));
            if (!(old & SPCR2_XRST) && (v & SPCR2_XRST)) {
                /* out of reset: ready and empty [SPRU592E 4.5] */
                p->xsr_full[n] = 0;
                p->reg[port] = (u16)(p->reg[port] & ~SPCR2_XEMPTY);
                mcbsp_xrdy(p, n, now);
            } else if (!(v & SPCR2_XRST)) {
                p->xsr_full[n] = 0;
                p->reg[port] = (u16)(p->reg[port] & ~(SPCR2_XRDY | SPCR2_XEMPTY));
            }
        } else if (off == 3) {
            mcbsp_dxr1(p, n, now);
        }
        if (mcbsp_shifts(p, n)) {
            return refuse(why, whylen, mcbsp_shifts(p, n), port);
        }
        break;
    }
    case C5509_I2C:
        /* I2CMDR: STT bit 13, STP bit 11 [SPRU146] */
        if (port == 0x3C09 && (v & 0x2800)) {
            return refuse(why, whylen, "an I2C transfer", port);
        }
        break;
    default:
        break;
    }
    return C5509_OK;
}

static int timer_write(NgC5509 *p, int t, int off, u16 v, char *why, int whylen)
{
    u16 b = timer_base[t];
    switch (off) {
    case 0: /* TIM: read only */
        return C5509_OK;
    case 1:
        p->reg[b + 1] = v;
        break;
    case 2:
        /* INTEXT and ERRTIM (14, 13) and bit 0 are read only */
        p->reg[b + 2] = (u16)((v & 0x9FFE) | (p->reg[b + 2] & 0x6001));
        break;
    default: /* PRSC: TDDR only */
        p->reg[b + 3] = (u16)((p->reg[b + 3] & 0x03C0) | (v & 15));
        break;
    }
    if (p->reg[b + 2] & TCR_TLB) {
        timer_load(p, t);
    }
    if (timer_running(p, t)) {
        if (!(p->reg[b + 2] & TCR_ARB)) {
            return refuse(why, whylen, "a timer without auto-reload", (u16)(b + 2));
        }
        if (((p->reg[b + 2] >> 11) & 3) == 3) {
            return refuse(why, whylen, "a timer clocked from its pin", (u16)(b + 2));
        }
    }
    return C5509_OK;
}
