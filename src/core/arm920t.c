/* N-GAGE-QD-emu: ARM920T core: state, modes, exceptions, memory path, run loop. */
#include "arm920t.h"
#include "alu.h"
#include "log.h"
#include "timing.h"

#include <string.h>

#if defined(_MSC_VER)
#define NG_FAST_INLINE __forceinline
#elif defined(__GNUC__)
#define NG_FAST_INLINE inline __attribute__((always_inline))
#else
#define NG_FAST_INLINE inline
#endif

static int bank_of(u32 mode)
{
    switch (mode & 0x1Fu) {
    case ARM_MODE_USR:
    case ARM_MODE_SYS:
        return 0;
    case ARM_MODE_FIQ:
        return 1;
    case ARM_MODE_IRQ:
        return 2;
    case ARM_MODE_SVC:
        return 3;
    case ARM_MODE_ABT:
        return 4;
    case ARM_MODE_UND:
        return 5;
    default:
        return -1;
    }
}

int arm_mode_has_spsr(u32 cpsr)
{
    return bank_of(cpsr) > 0;
}

void arm_switch_mode(ArmCpu *c, u32 mode)
{
    int ob = bank_of(c->cpsr), nb = bank_of(mode);
    int i;
    if (nb < 0) {
        /* Reserved mode encodings are UNPREDICTABLE. Record and keep the
         * register bank of the old mode. */
        ng_log(NG_LOG_WARN, "cpu: switch to reserved mode %02X at %08X", mode & 0x1F, c->pc);
        nb = ob < 0 ? 0 : ob;
    }
    if (ob < 0) {
        ob = 0;
    }
    if (ob != nb) {
        if (ob == 1) {
            for (i = 0; i < 5; i++) {
                c->fiq_r8_12[i] = c->r[8 + i];
                c->r[8 + i] = c->usr_r8_12[i];
            }
        }
        c->bank_r13[ob] = c->r[13];
        c->bank_r14[ob] = c->r[14];
        c->bank_spsr[ob] = c->spsr;
        if (nb == 1) {
            for (i = 0; i < 5; i++) {
                c->usr_r8_12[i] = c->r[8 + i];
                c->r[8 + i] = c->fiq_r8_12[i];
            }
        }
        c->r[13] = c->bank_r13[nb];
        c->r[14] = c->bank_r14[nb];
        c->spsr = c->bank_spsr[nb];
    }
    c->cpsr = (c->cpsr & ~0x1Fu) | (mode & 0x1Fu);
}

void arm_set_cpsr(ArmCpu *c, u32 value)
{
    arm_switch_mode(c, value & 0x1Fu);
    c->cpsr = value;
}

u32 arm_get_user_reg(ArmCpu *c, int n)
{
    int b = bank_of(c->cpsr);
    if (n >= 8 && n <= 12 && b == 1) {
        return c->usr_r8_12[n - 8];
    }
    if ((n == 13 || n == 14) && b > 0) {
        return n == 13 ? c->bank_r13[0] : c->bank_r14[0];
    }
    return c->r[n];
}

void arm_set_user_reg(ArmCpu *c, int n, u32 v)
{
    int b = bank_of(c->cpsr);
    if (n >= 8 && n <= 12 && b == 1) {
        c->usr_r8_12[n - 8] = v;
        return;
    }
    if ((n == 13 || n == 14) && b > 0) {
        if (n == 13) {
            c->bank_r13[0] = v;
        } else {
            c->bank_r14[0] = v;
        }
        return;
    }
    c->r[n] = v;
}

void arm_write_pc(ArmCpu *c, u32 addr)
{
    c->next_pc = addr;
    c->branched = 1;
}

/* ---- exceptions ---- */

static void enter_exception(ArmCpu *c, u32 vector, u32 mode, u32 lr, int mask_fiq)
{
    u32 old = c->cpsr;
    ng_log((vector == 0x04 || vector == 0x0C || vector == 0x10) ? NG_LOG_WARN : NG_LOG_TRACE,
           "exc vec=%08X mode=%02X pc=%08X lr=%08X oldcpsr=%08X r0=%08X r1=%08X r4=%08X sp=%08X oldlr=%08X",
           vector, mode, c->pc, lr, old, c->r[0], c->r[1], c->r[4], c->r[13], c->r[14]);
    if (vector == 0x0C) {
        ng_log(NG_LOG_WARN, "prefetch abort ifsr=%08X far=%08X", c->cp15.ifsr, c->cp15.far);
    } else if (vector == 0x10) {
        ng_log(NG_LOG_WARN, "data abort dfsr=%08X far=%08X", c->cp15.dfsr, c->cp15.far);
    }
    arm_switch_mode(c, mode);
    c->spsr = old;
    c->r[14] = lr;
    c->cpsr = (c->cpsr & ~(PSR_T | 0x1Fu)) | mode | PSR_I | (mask_fiq ? PSR_F : 0u);
    arm_write_pc(c, ((c->cp15.control & CR_V) ? 0xFFFF0000u : 0u) + vector);
    c->insn_cycles += T_EXCEPTION;
}

void arm_exc_undefined(ArmCpu *c)
{
    u32 lr = c->pc + ((c->cpsr & PSR_T) ? 2u : 4u);
    enter_exception(c, 0x04, ARM_MODE_UND, lr, 0);
}

void arm_exc_swi(ArmCpu *c)
{
    u32 lr = c->pc + ((c->cpsr & PSR_T) ? 2u : 4u);
    enter_exception(c, 0x08, ARM_MODE_SVC, lr, 0);
}

static void exc_prefetch_abort(ArmCpu *c)
{
    enter_exception(c, 0x0C, ARM_MODE_ABT, c->pc + 4u, 0);
}

void arm_exc_data_abort(ArmCpu *c)
{
    if (c->stop == ARM_STOP_BUS_FAULT) {
        /* Strict mode: the instruction is abandoned and will re-execute
         * when the machine resumes. No architectural state changed. */
        c->next_pc = c->pc;
        c->branched = 1;
        return;
    }
    enter_exception(c, 0x10, ARM_MODE_ABT, c->pc + 8u, 0);
}

/* ---- memory path ---- */

static void data_fault(ArmCpu *c, u32 va, u32 fsr)
{
    if (c->abort) {
        return; /* only the first fault is recorded */
    }
    c->abort = 1;
    c->cp15.dfsr = fsr;
    c->cp15.far = cp15_mva(c, va);
}

/* ---- fast paths ----
 *
 * A TLB hit has no side effects, so remembering its result per 1 KB page
 * (with the region's costs and, for plain memory, a host pointer) and
 * reusing it while NgBus.gen is unchanged gives the same translation, the
 * same data and the same cycles as the full path. Only successful
 * translations are remembered; faults always take the full path. */

static ArmFastPage *fast_entry(ArmFastPage *t, u32 va)
{
    return &t[(va >> 10) & (ARM_FAST_PAGES - 1u)];
}

static u32 fast_key(u32 va, int user)
{
    return (va & ~0x3FFu) | (user ? 1u : 0u);
}

/* Remembers that va (user) translated to pa; free_ is what the full path
 * passes as "no cycles". */
static void fast_fill(ArmCpu *c, ArmFastPage *t, u32 va, int user, u32 pa, int write, int attr)
{
    ArmFastPage *e = fast_entry(t, va);
    u32 avail = 0, page = pa & ~0x3FFu;
    u8 *host = ng_bus_direct(c->bus, page, write, &avail, &e->region);
    if (!host || avail < 0x400u) {
        host = NULL;
    }
    e->attr = attr;
    if (t == c->fast_fetch && (va & ~0xFFFu) == 0x58000000u) {
        /* The on-chip ROM's page: arm_run emulates its routines before
         * a fetch, and only off the inline fetch path. */
        host = NULL;
    }
    e->gen = c->bus->gen;
    e->key = fast_key(va, user);
    e->pa = page;
    e->host = host;
}

static void fast_forget(ArmFastPage *t, u32 va)
{
    ArmFastPage *e = fast_entry(t, va);
    if ((e->key & ~1u) == (va & ~0x3FFu)) {
        e->gen = 0;
    }
}

/* Forgets every page of table t whose modified virtual address lies in
 * mva/mask. Live entries were all filled under the current process ID
 * (a change to it moves NgBus.gen), so cp15_mva maps them as it did. */
static void fast_scan(ArmCpu *c, ArmFastPage *t, u32 mva, u32 mask)
{
    u32 n;
    for (n = 0; n < ARM_FAST_PAGES; n++) {
        if ((cp15_mva(c, t[n].key & ~0x3FFu) & mask) == mva) {
            t[n].gen = 0;
        }
    }
}

void arm_fast_drop(ArmCpu *c, int fetch, u32 mva, u32 mask)
{
    u32 pages = (~mask >> 10) + 1u, n;
    if (pages > 64u) {
        /* A section, say: look through the tables instead. */
        if (fetch) {
            fast_scan(c, c->fast_fetch, mva, mask);
        } else {
            fast_scan(c, c->fast_read, mva, mask);
            fast_scan(c, c->fast_write, mva, mask);
        }
        return;
    }
    for (n = 0; n < pages; n++) {
        /* The virtual pages that reach this modified virtual page: itself,
         * and its offset in the bottom 32 MB if the process ID moves that
         * there (cp15_mva). */
        u32 m = mva + (n << 10), va[2];
        int k;
        va[0] = m;
        va[1] = m & 0x01FFFFFFu;
        for (k = 0; k < 2; k++) {
            if ((k == 1 && va[1] == m) || cp15_mva(c, va[k]) != m) {
                continue;
            }
            if (fetch) {
                fast_forget(c->fast_fetch, va[k]);
            } else {
                fast_forget(c->fast_read, va[k]);
                fast_forget(c->fast_write, va[k]);
            }
        }
    }
}

static inline u32 rd_host(const u8 *p, int size)
{
    switch (size) {
    case 1:
        return p[0];
    case 2:
        return (u32)p[0] | ((u32)p[1] << 8);
    default:
        return ng_rd32le(p);
    }
}

static inline void wr_host(u8 *p, u32 v, int size)
{
    switch (size) {
    case 1:
        p[0] = (u8)v;
        break;
    case 2:
        p[0] = (u8)v;
        p[1] = (u8)(v >> 8);
        break;
    default:
        ng_wr32le(p, v);
        break;
    }
}

/* ---- memory timing ----
 *
 * What a memory access costs beyond its instruction's own cycles, as
 * measured on a phone with device/ngbench (docs/HARDWARE.md, "CPU and
 * memory timing"; [HYP] where noted).
 *
 * Caches [DEV]: 16 KB I and 8 KB D, 2-way, 16-byte lines, tagged by
 * modified virtual address as on any ARM9. CP15 selects random
 * replacement (RR clear), but the phone's fetch sweeps through 24 and 32 KB
 * fit neither random nor round-robin victims; [HYP] round robin in each
 * set, which matches the 32 KB sweep and code run cold (random with
 * 19-cycle fills matched no better). Instruction fetch misses cost less than data ones from SDRAM and
 * more from flash (MEM_IFILL_*). Only
 * the tags are kept: memory always holds the newest data, so stale cache
 * contents (self-modifying code, DMA) are not modelled. A D-cache read
 * miss fills the line, waiting first for the write buffer and for the
 * write-back of a dirty victim; the rest of the line is then a hit (no
 * critical-word-first gain was measurable). Stores never allocate: a hit
 * in a write-back page dirties the line, a hit in a write-through page
 * and every buffered miss go to the write buffer.
 *
 * Write buffer [DEV]: 16 stores deep; each drains in turn (SDRAM: a word
 * 6 cycles, a byte or halfword 5, 11 more when it opens another row). A
 * store that finds it full waits for its oldest entry. Uncached reads,
 * unbuffered writes, line fills and the drain operation wait until it is
 * empty.
 *
 * SDRAM [DEV]: 1 KB rows; an access to another row of a bank costs the
 * row change (reads 8, writes 11). An uncached word read takes 13, a
 * halfword or byte 12 (no burst for LDM), a line fill 20. Banks [HYP]:
 * physical address bits 23:22, each with its own open row (stores and the
 * page directory's uncached reads did not disturb each other's rows).
 *
 * Flash [DEV]: a line fill takes 46; [HYP] an uncached access cost_n,
 * cost_s when sequential.
 *
 * The peripheral bus [DEV]: accesses start on a tick of the 26 MHz clock
 * and take a number of ticks by block (the region's or io_ticks); a write
 * keeps the bus busy past one more edge. */
#define MEM_LINE_FILL_SDRAM 20  /* [DEV] 21.2 with the LDR's own cycle */
#define MEM_LINE_FILL_FLASH 46  /* [DEV] 47 with the LDR's own cycle */
#define MEM_IFILL_SDRAM     17  /* [DEV] instruction fetch: 16.3-17.7 a line */
#define MEM_IFILL_FLASH     67  /* [DEV] instruction fetch from the ROM: 68 a line */
#define MEM_WRITE_BACK      33  /* [DEV] a dirty victim before a fill */
#define MEM_SDRAM_READ      13  /* [DEV] uncached word; 14 with the LDR */
#define MEM_SDRAM_READ_SUB  12  /* [DEV] uncached byte or halfword */
#define MEM_SDRAM_ROW_READ  8   /* [DEV] row change on a read */
#define MEM_SDRAM_WRITE     610 /* [DEV] word store drain, 1/100 cycles */
#define MEM_SDRAM_WRITE_SUB 508 /* [DEV] byte or halfword, 1/100 cycles */
#define MEM_SDRAM_ROW_WRITE 11  /* [DEV] row change on a write */
#define MEM_CLEAN_DIRTY     7   /* [DEV] a clean operation writing a line back */

static inline u64 mem_now(const ArmCpu *c) { return c->cycles + (u64)c->insn_cycles; }

static inline void mem_stall_until(ArmCpu *c, u64 t)
{
    u64 n = mem_now(c);
    if (t > n) {
        c->insn_cycles += (int)(t - n);
    }
}

static inline u32 mem_mva(const ArmCpu *c, u32 va)
{
    return (va < 0x02000000u) ? (va | c->cp15.fcse_pid) : va;
}

/* Opens pa's SDRAM row; returns 1 if that changed the bank's row. */
static int sdram_row(ArmMem *m, u32 pa)
{
    u32 bank = (pa >> 22) & (ARM_SDRAM_BANKS - 1u), row = (pa & ~0x3FFu) | 1u;
    if (m->row[bank] == row) {
        return 0;
    }
    m->row[bank] = row;
    return 1;
}

static int region_ticks(const NgRegion *r, u32 pa, int write)
{
    if (r->io_ticks) {
        return r->io_ticks(r->io_ctx, pa - r->base, write);
    }
    return write ? r->cost_s : r->cost_n;
}

/* A peripheral-bus access that may start at `from`: when it ends. */
static u64 io_access(ArmCpu *c, const NgRegion *r, u32 pa, int write, u64 from)
{
    ArmMem *m = &c->mem;
    u64 start = from > m->io_free ? from : m->io_free;
    u64 k = (start * 256u + m->tick_fp - 1u) / m->tick_fp;
    u64 n = (u64)region_ticks(r, pa, write);
    u64 end = ((k + n) * m->tick_fp + 255u) / 256u;
    u64 tick = (m->tick_fp + 255u) / 256u;
    c->io_used = 1;
    /* [DEV] after a write the bus needs another tick: an access right
     * after it starts on the second edge from its end */
    if (write) {
        m->io_free = end + tick + 1u;
        return end;
    }
    /* [DEV] a read's data reaches the core a cycle before the access's
     * last edge (a load and 8 NOPs repeat every 10 ticks of on-chip RAM),
     * and the bus then rests a tick (back-to-back loads and each word of
     * an LDM take 9) */
    m->io_free = end + tick;
    return end - 1u > from ? end - 1u : from + 1u;
}

/* Cycles a write to r takes once it reaches the bus at `from`. */
static u64 write_cost(ArmCpu *c, const NgRegion *r, u32 pa, int size, u64 from)
{
    switch (r->kind) {
    case NG_MEM_SDRAM:
    {
        ArmMem *m = &c->mem;
        int t = m->wb_frac + (size == 4 ? MEM_SDRAM_WRITE : MEM_SDRAM_WRITE_SUB);
        m->wb_frac = t % 100;
        return (u64)(t / 100 + (sdram_row(m, pa) ? MEM_SDRAM_ROW_WRITE : 0));
    }
    case NG_MEM_TICKS:
        return io_access(c, r, pa, 1, from) - from;
    default:
    {
        int cyc = 0;
        ng_bus_charge(c->bus, pa, r->cost_n, r->cost_s, &cyc);
        return (u64)cyc;
    }
    }
}

static void wb_wait(ArmCpu *c)
{
    mem_stall_until(c, c->mem.wb_last);
    c->mem.wb_count = 0;
}

/* A store into the write buffer. */
static void wb_push(ArmCpu *c, const NgRegion *r, u32 pa, int size)
{
    ArmMem *m = &c->mem;
    u64 t = mem_now(c), start;
    while (m->wb_count && m->wb_done[m->wb_head] <= t) {
        m->wb_head = (m->wb_head + 1) % ARM_WB_DEPTH;
        m->wb_count--;
    }
    if (m->wb_count == ARM_WB_DEPTH) {
        mem_stall_until(c, m->wb_done[m->wb_head]);
        m->wb_head = (m->wb_head + 1) % ARM_WB_DEPTH;
        m->wb_count--;
        t = mem_now(c);
    }
    start = t > m->wb_last ? t : m->wb_last;
    m->wb_issue = start;
    m->wb_last = start + write_cost(c, r, pa, size, start);
    m->wb_done[(m->wb_head + m->wb_count) % ARM_WB_DEPTH] = m->wb_last;
    m->wb_count++;
}

/* An uncached read of r: waits for the write buffer, then the access. */
static void uncached_read(ArmCpu *c, const NgRegion *r, u32 pa, int size)
{
    wb_wait(c);
    switch (r->kind) {
    case NG_MEM_SDRAM:
        c->insn_cycles += (size == 4 ? MEM_SDRAM_READ : MEM_SDRAM_READ_SUB) +
                          (sdram_row(&c->mem, pa) ? MEM_SDRAM_ROW_READ : 0);
        break;
    case NG_MEM_TICKS:
        mem_stall_until(c, io_access(c, r, pa, 0, mem_now(c)));
        break;
    default:
        ng_bus_charge(c->bus, pa, r->cost_n, r->cost_s, &c->insn_cycles);
        break;
    }
}

/* An unbuffered write to r: waits for the write buffer, then the access. */
static void uncached_write(ArmCpu *c, const NgRegion *r, u32 pa, int size)
{
    u64 t;
    wb_wait(c);
    t = mem_now(c);
    mem_stall_until(c, t + write_cost(c, r, pa, size, t));
}

int arm_walk_cost(ArmCpu *c, u32 pa)
{
    const NgRegion *r = ng_bus_region(c->bus, pa);
    int before = c->insn_cycles;
    if (r) {
        uncached_read(c, r, pa, 4);
    }
    return c->insn_cycles - before;
}

/* A line fill from r (a cache miss): the write buffer first, then
 * `victim_dirty` lines written back, then the line. */
static void line_fill(ArmCpu *c, const NgRegion *r, u32 pa, int victim_dirty, int insn)
{
    wb_wait(c);
    if (victim_dirty) {
        c->insn_cycles += MEM_WRITE_BACK;
    }
    switch (r->kind) {
    case NG_MEM_SDRAM:
        c->insn_cycles += (insn ? MEM_IFILL_SDRAM : MEM_LINE_FILL_SDRAM) +
                          (sdram_row(&c->mem, pa) ? MEM_SDRAM_ROW_READ : 0);
        break;
    case NG_MEM_FLASH:
        c->insn_cycles += insn ? MEM_IFILL_FLASH : MEM_LINE_FILL_FLASH;
        break;
    default:
    {
        /* [HYP] four uncached words. */
        int i;
        for (i = 0; i < 4; i++) {
            uncached_read(c, r, (pa & ~15u) + 4u * (u32)i, 4);
        }
        (void)insn;
        break;
    }
    }
}

/* The D-cache way holding mva's line, or -1. */
static inline int dcache_way(const ArmMem *m, u32 mva)
{
    u32 set = (mva >> 4) & (ARM_DC_SETS - 1u), tag = (mva & ~15u) | 1u;
    if ((m->dtag[set][0] & ~2u) == tag) {
        return 0;
    }
    if ((m->dtag[set][1] & ~2u) == tag) {
        return 1;
    }
    return -1;
}

/* A cacheable read: on a miss, the line fill. */
static inline void dcache_read(ArmCpu *c, const NgRegion *r, u32 va, u32 pa)
{
    ArmMem *m = &c->mem;
    u32 mva = mem_mva(c, va);
    if (dcache_way(m, mva) < 0) {
        u32 set = (mva >> 4) & (ARM_DC_SETS - 1u);
        u32 *t = &m->dtag[set][m->dvictim[set]];
        int dirty = (*t & 3u) == 3u;
        m->dvictim[set] ^= 1u;
        if (dirty) {
            m->dirty--;
        }
        *t = (mva & ~15u) | 1u;
        line_fill(c, r, pa, dirty, 0);
    }
}

/* A store: a hit in a write-back page dirties the line; anything else
 * goes to the write buffer, or straight to memory if unbuffered. */
static inline void dcache_write(ArmCpu *c, const NgRegion *r, u32 va, u32 pa, int size, int attr)
{
    if (attr & ARM_MEM_CACHED) {
        ArmMem *m = &c->mem;
        u32 mva = mem_mva(c, va);
        int way = dcache_way(m, mva);
        if (way >= 0 && (attr & ARM_MEM_BUFFERED)) {
            u32 *t = &m->dtag[(mva >> 4) & (ARM_DC_SETS - 1u)][way];
            if (!(*t & 2u)) {
                *t |= 2u;
                m->dirty++;
            }
            return;
        }
        /* write-through: hit or miss, buffered [TRM] */
        wb_push(c, r, pa, size);
        return;
    }
    if (attr & ARM_MEM_BUFFERED) {
        wb_push(c, r, pa, size);
    } else {
        uncached_write(c, r, pa, size);
    }
}

/* An instruction fetch from a cacheable page: on a miss, the line fill.
 * The line the last fetch hit stays in the cache until an I-cache miss or
 * operation, so fetches within it skip the lookup. */
static inline void icache_fetch(ArmCpu *c, const NgRegion *r, u32 va, u32 pa)
{
    ArmMem *m = &c->mem;
    u32 mva = mem_mva(c, va), tag = (mva & ~15u) | 1u, set;
    u32 *t;
    if (tag == m->iline) {
        return;
    }
    m->iline = tag;
    set = (mva >> 4) & (ARM_IC_SETS - 1u);
    t = m->itag[set];
    if (t[0] == tag || t[1] == tag) {
        return;
    }
    t[m->ivictim[set]] = tag;
    m->ivictim[set] ^= 1u;
    line_fill(c, r, pa, 0, 1);
}

static void mem_read_cost(ArmCpu *c, const NgRegion *r, u32 va, u32 pa, int size, int attr)
{
    if (attr & ARM_MEM_CACHED) {
        dcache_read(c, r, va, pa);
    } else {
        uncached_read(c, r, pa, size);
    }
}

static void fetch_cost(ArmCpu *c, const NgRegion *r, u32 va, u32 pa, int size, int attr)
{
    if (attr & ARM_MEM_CACHED) {
        icache_fetch(c, r, va, pa);
    } else {
        uncached_read(c, r, pa, size);
    }
}

/* A clean of D-cache line *t: its cycles. */
static int dcache_clean(ArmMem *m, u32 *t, int invalidate)
{
    int cyc = 8; /* [DEV] */
    if ((*t & 3u) == 3u) {
        m->dirty--;
        cyc += MEM_CLEAN_DIRTY;
    }
    *t = invalidate ? 0u : (*t & ~2u);
    return cyc;
}

int arm_cache_op(ArmCpu *c, int crm, int opc2, u32 v)
{
    ArmMem *m = &c->mem;
    u32 mva = v & ~15u, set, i;
    int way;
    switch ((crm << 4) | opc2) {
    case 0x50: /* invalidate I-cache [DEV] 24.5 with the refill the next
                * instruction needs */
        memset(m->itag, 0, sizeof m->itag);
        m->iline = 0;
        return 6;
    case 0x51: /* invalidate I-cache line (MVA) [HYP] 5 */
        set = (mva >> 4) & (ARM_IC_SETS - 1u);
        for (i = 0; i < 2; i++) {
            if (m->itag[set][i] == (mva | 1u)) {
                m->itag[set][i] = 0;
            }
        }
        m->iline = 0;
        return 5;
    case 0x60: /* invalidate D-cache [HYP] as the I-cache's */
        memset(m->dtag, 0, sizeof m->dtag);
        m->dirty = 0;
        return 5;
    case 0x70: /* invalidate both [HYP] */
        memset(m->itag, 0, sizeof m->itag);
        memset(m->dtag, 0, sizeof m->dtag);
        m->iline = 0;
        m->dirty = 0;
        return 5;
    case 0x61: /* invalidate D-cache line (MVA) [DEV] 5 */
        way = dcache_way(m, mva);
        if (way >= 0) {
            u32 *t = &m->dtag[(mva >> 4) & (ARM_DC_SETS - 1u)][way];
            if (*t & 2u) {
                m->dirty--;
            }
            *t = 0;
        }
        return 5;
    case 0xA0: /* clean the whole D-cache (TI) [DEV] 8, and 8 a dirty line */
    {
        int cyc = 8 + 8 * m->dirty;
        for (set = 0; set < ARM_DC_SETS; set++) {
            m->dtag[set][0] &= ~2u;
            m->dtag[set][1] &= ~2u;
        }
        m->dirty = 0;
        return cyc;
    }
    case 0xA1: /* clean D-cache line (MVA) [DEV] */
    case 0xE1: /* clean and invalidate D-cache line (MVA) [HYP] as by index */
        way = dcache_way(m, mva);
        if (way < 0) {
            return 8;
        }
        return dcache_clean(m, &m->dtag[(mva >> 4) & (ARM_DC_SETS - 1u)][way], opc2 == 1 && crm == 14);
    case 0xA2: /* clean D-cache line (index: set 11:4, way 31) [HYP] */
    case 0xE2: /* clean and invalidate D-cache line (index) [DEV] */
        return dcache_clean(m, &m->dtag[(v >> 4) & (ARM_DC_SETS - 1u)][v >> 31], crm == 14);
    case 0xA4: /* drain the write buffer [DEV] at least 5 */
    {
        /* [DEV] waits until the buffer has started its last write, not
         * for that write to end: a loop of 4 stores and a drain runs in
         * 24.4 cycles, 5 fewer than waiting for the last write's end would
         * take. [HYP] a cycle after the start. */
        int before = c->insn_cycles, cyc;
        u64 until = m->wb_issue + 1u < m->wb_last ? m->wb_issue + 1u : m->wb_last;
        mem_stall_until(c, until);
        cyc = c->insn_cycles - before;
        c->insn_cycles = before;
        return cyc > 5 ? cyc : 5;
    }
    case 0xD1: /* prefetch I-cache line [HYP] no effect */
        return 5;
    default:
        return -1;
    }
}

void arm_set_clock(ArmCpu *c, u32 hz)
{
    c->mem.tick_fp = (u32)(((u64)hz * 256u + 13000000u) / 26000000u);
    if (!c->mem.tick_fp) {
        c->mem.tick_fp = 1;
    }
}

static int bus_check(ArmCpu *c)
{
    if (!c->bus->fault) {
        return 1;
    }
    c->bus->fault = 0;
    if (c->strict) {
        c->stop = ARM_STOP_BUS_FAULT;
        c->abort = 1;
        return 0;
    }
    return 0;
}

u32 arm_read(ArmCpu *c, u32 va, int size, int user)
{
    u32 pa, fsr, v;
    u8 cb = 0;
    int attr;
    ArmFastPage *e;
    const NgRegion *r;
    /* [DEV] a load right after a store loses a cycle (LDR, LDM; hit or
     * miss, any address); one with an instruction between does not. */
    if (c->pc - c->st_pc == ((c->cpsr & PSR_T) ? 2u : 4u) && c->cycles - c->st_end <= 8u) {
        c->insn_cycles++;
        c->st_pc = 1u;
    }
    if ((c->cp15.control & CR_A) && (va & (u32)(size - 1))) {
        data_fault(c, va, 0x1);
        return 0;
    }
    e = fast_entry(c->fast_read, va);
    if (e->gen == c->bus->gen && e->key == fast_key(va, user)) {
        pa = (e->pa | (va & 0x3FFu)) & ~(u32)(size - 1);
        if (e->host) {
            mem_read_cost(c, e->region, va, pa, size, e->attr);
            return rd_host(e->host + (pa & 0x3FFu), size);
        }
        attr = e->attr;
    } else {
        c->miss_read++;
        fsr = cp15_translate(c, va, 0, user, &pa, &cb);
        if (fsr) {
            data_fault(c, va, fsr);
            return 0;
        }
        attr = (c->cp15.control & CR_M) ? (((c->cp15.control & CR_C) ? (cb & 2) : 0) | (cb & 1)) : 0;
        fast_fill(c, c->fast_read, va, user, pa, 0, attr);
        pa &= ~(u32)(size - 1);
    }
    r = ng_bus_region(c->bus, pa);
    if (r) {
        mem_read_cost(c, r, va, pa, size, attr);
    }
    v = ng_bus_read(c->bus, pa, size, NULL);
    if (!bus_check(c)) {
        if (c->stop != ARM_STOP_BUS_FAULT) {
            data_fault(c, va, 0x8);
        }
        return 0;
    }
    return v;
}

void arm_write(ArmCpu *c, u32 va, u32 value, int size, int user)
{
    u32 pa, fsr;
    u8 cb = 0;
    int attr;
    ArmFastPage *e;
    const NgRegion *r;
    c->bus->effects++;
    c->st_pc = c->pc;
    if ((c->cp15.control & CR_A) && (va & (u32)(size - 1))) {
        data_fault(c, va, 0x1);
        return;
    }
    e = fast_entry(c->fast_write, va);
    if (e->gen == c->bus->gen && e->key == fast_key(va, user)) {
        pa = (e->pa | (va & 0x3FFu)) & ~(u32)(size - 1);
        if (e->host) {
            dcache_write(c, e->region, va, pa, size, e->attr);
            c->st_end = mem_now(c);
            wr_host(e->host + (pa & 0x3FFu), value, size);
            return;
        }
        attr = e->attr;
    } else {
        c->miss_write++;
        fsr = cp15_translate(c, va, 1, user, &pa, &cb);
        if (fsr) {
            data_fault(c, va, fsr);
            return;
        }
        attr = (c->cp15.control & CR_M) ? (((c->cp15.control & CR_C) ? (cb & 2) : 0) | (cb & 1)) : 0;
        fast_fill(c, c->fast_write, va, user, pa, 1, attr);
        pa &= ~(u32)(size - 1);
    }
    r = ng_bus_region(c->bus, pa);
    if (r) {
        dcache_write(c, r, va, pa, size, attr);
    }
    c->st_end = mem_now(c);
    ng_bus_write(c->bus, pa, value, size, NULL);
    if (!bus_check(c)) {
        if (c->stop != ARM_STOP_BUS_FAULT) {
            data_fault(c, va, 0x8);
        }
        return;
    }
}

/* Returns 0 on a prefetch abort (IFSR set). */
static int fetch(ArmCpu *c, u32 va, int size, u32 *out)
{
    u32 pa, fsr;
    u8 cb = 0;
    int attr, user = (c->cpsr & 0x1Fu) == ARM_MODE_USR;
    ArmFastPage *e = fast_entry(c->fast_fetch, va);
    const NgRegion *r;
    if (e->gen == c->bus->gen && e->key == fast_key(va, user)) {
        pa = e->pa | (va & 0x3FFu);
        if (e->host) {
            fetch_cost(c, e->region, va, pa, size, e->attr);
            *out = rd_host(e->host + (pa & 0x3FFu), size);
            return 1;
        }
        attr = e->attr;
    } else {
        c->miss_fetch++;
        fsr = cp15_translate(c, va, 2, user, &pa, &cb);
        if (fsr) {
            c->cp15.ifsr = fsr;
            return 0;
        }
        /* With the MMU off every fetch is cacheable when the I-cache is on. */
        attr = ((c->cp15.control & CR_I) && (!(c->cp15.control & CR_M) || (cb & 2))) ? ARM_MEM_CACHED : 0;
        fast_fill(c, c->fast_fetch, va, user, pa, 0, attr);
    }
    r = ng_bus_region(c->bus, pa);
    if (r) {
        fetch_cost(c, r, va, pa, size, attr);
    }
    *out = ng_bus_read(c->bus, pa, size, NULL);
    if (c->bus->fault) {
        c->bus->fault = 0;
        if (c->strict) {
            c->stop = ARM_STOP_BUS_FAULT;
            return -1;
        }
        c->cp15.ifsr = 0x8;
        return 0;
    }
    return 1;
}

/* ---- lifecycle ---- */

void arm_init(ArmCpu *c, NgBus *bus)
{
    arm_decode_init();
    memset(c, 0, sizeof *c);
    c->bus = bus;
    c->strict = 1;
    bus->pc_for_log = &c->pc;
    arm_reset(c);
}

void arm_reset(ArmCpu *c)
{
    NgBus *bus = c->bus;
    int strict = c->strict, trace = c->trace;
    u64 trace_from = c->trace_from;
    u64 cycles = c->cycles;
    int (*rom_hle)(struct ArmCpu *, void *, u32) = c->rom_hle;
    void *rom_hle_ctx = c->rom_hle_ctx;
    u32 fw_hook_pc = c->fw_hook_pc;
    int (*fw_hook)(struct ArmCpu *, void *) = c->fw_hook;
    void *fw_hook_ctx = c->fw_hook_ctx;
    u32 idle_pc = c->idle_pc;
    memset(c, 0, sizeof *c);
    c->bus = bus;
    c->strict = strict;
    c->trace = trace;
    c->trace_from = trace_from;
    c->cycles = cycles;
    c->rom_hle = rom_hle;
    c->rom_hle_ctx = rom_hle_ctx;
    c->fw_hook_pc = fw_hook_pc;
    c->fw_hook = fw_hook;
    c->fw_hook_ctx = fw_hook_ctx;
    c->idle_pc = idle_pc;
    c->lfsr = 0xACE1u;
    c->st_pc = 1u;
    arm_set_clock(c, 26000000u); /* the reference clock until the DPLL locks */
    /* Registers other than CPSR are UNPREDICTABLE after reset; zero them
     * so runs are deterministic. CPSR: SVC, IRQ and FIQ masked, ARM. */
    c->cpsr = ARM_MODE_SVC | PSR_I | PSR_F;
    cp15_reset(c);
    c->next_pc = (c->cp15.control & CR_V) ? 0xFFFF0000u : 0u;
}

void arm_set_irq(ArmCpu *c, int level) { c->irq_line = level; }
void arm_set_fiq(ArmCpu *c, int level) { c->fiq_line = level; }

/* Fast paths for the common ARM instruction shapes. They preserve the
 * generic decoder's results and cycle accounting exactly; anything unusual
 * falls back to arm_exec_arm(). Return 0 when the instruction was not
 * handled, 1 when it ran (next instruction follows), 2 when it changed
 * control flow (the straight-line fast loop must stop). */
static NG_FAST_INLINE u32 fast_R(ArmCpu *c, int n)
{
    arm_use_reg(c, n);
    return c->r[n];
}

static NG_FAST_INLINE int arm_fast_arm(ArmCpu *c, u32 i)
{
    u32 cond = i >> 28;
    if (!arm_cond(c->cpsr, cond)) {
        c->insn_cycles += 1;
        return 1;
    }
    /* Data processing: immediate or immediate-shift operand, rd != PC,
     * excluding the MRS/MSR/multiply/swap spaces. Bit 20 (S) is allowed;
     * opcodes 8-11 with S=1 are TST/TEQ/CMP/CMN. */
    if ((i & 0x0C000010u) == 0u && ((i >> 12) & 15u) != 15u) {
        int op = (int)((i >> 21) & 15u), s = (int)((i >> 20) & 1u), imm = (int)((i >> 25) & 1u);
        int rn = (int)((i >> 16) & 15u), rd = (int)((i >> 12) & 15u), rm = (int)(i & 15u);
        u32 a, b, res = 0, f = c->cpsr;
        int cin = (c->cpsr & PSR_C) != 0, sc = cin, write = 1, logical = 0;
        if (op >= 8 && op <= 11 && !s) {
            return 0; /* MRS/MSR space */
        }
        if (imm) {
            u32 rot = ((i >> 8) & 15u) * 2u;
            b = ng_ror32(i & 0xFFu, rot);
            if (rot) {
                sc = (int)(b >> 31);
            }
        } else if ((i & 0xFF0u) == 0u) {
            arm_use_reg(c, rm);
            b = c->r[rm];
        } else {
            arm_use_reg(c, rm);
            if (((i >> 5) & 3u) == 3u && ((i >> 7) & 31u) == 0u) {
                sc = cin; /* RRX */
            }
            b = alu_shift_imm((int)((i >> 5) & 3u), c->r[rm], (i >> 7) & 31u, cin, &sc);
        }
        if (rn == 15) {
            a = c->r[15];
        } else {
            arm_use_reg(c, rn);
            a = c->r[rn];
        }
        if (!s) {
            if (op == 13) res = b;
            else if (op == 4) res = a + b;
            else if (op == 2) res = a - b;
            else if (op == 12) res = a | b;
            else if (op == 1) res = a ^ b;
            else if (op == 15) res = ~b;
            else if (op == 0) res = a & b;
            else if (op == 14) res = a & ~b;
            else if (op == 3) res = b - a;
            else if (op == 5) res = a + b + (u32)cin;
            else if (op == 6) res = a - b - (u32)!cin;
            else if (op == 7) res = b - a - (u32)!cin;
            else { return 0; } /* MRS/MSR */
            c->insn_cycles += T_DP;
            c->r[rd] = res;
            return 1;
        }
        if (op == 13) { res = b; logical = 1; }
        else if (op == 4) { res = alu_add(&f, a, b, 0); }
        else if (op == 10) { res = alu_sub(&f, a, b, 1); write = 0; }
        else if (op == 2) { res = alu_sub(&f, a, b, 1); }
        else if (op == 12) { res = a | b; logical = 1; }
        else if (op == 1) { res = a ^ b; logical = 1; }
        else if (op == 15) { res = ~b; logical = 1; }
        else if (op == 0) { res = a & b; logical = 1; }
        else if (op == 8) { res = a & b; logical = 1; write = 0; }
        else if (op == 14) { res = a & ~b; logical = 1; }
        else if (op == 3) { res = alu_sub(&f, b, a, 1); }
        else if (op == 5) { res = alu_add(&f, a, b, (u32)cin); }
        else if (op == 6) { res = alu_sub(&f, a, b, (u32)cin); }
        else if (op == 7) { res = alu_sub(&f, b, a, (u32)cin); }
        else if (op == 9) { res = a ^ b; logical = 1; write = 0; }
        else { res = alu_add(&f, a, b, 0); write = 0; } /* CMN */
        if (logical) {
            f = alu_nz(f, res);
            f = (f & ~PSR_C) | (sc ? PSR_C : 0u);
        }
        c->insn_cycles += T_DP;
        if (write) {
            c->r[rd] = res;
        }
        if (s) {
            c->cpsr = f;
        }
        return 1;
    }
    /* Single transfer with an immediate offset. */
    if ((i & 0x0E000000u) == 0x04000000u && !(i & 0x02000000u)) {
        int p = (i >> 24) & 1u, u = (i >> 23) & 1u, byte = (i >> 22) & 1u;
        int w = (i >> 21) & 1u, load = (i >> 20) & 1u;
        int rn = (int)((i >> 16) & 15u), rd = (int)((i >> 12) & 15u);
        u32 off = i & 0xFFFu, base, addr, ea, v;
        if (!p && w) {
            return 0; /* LDRT/STRT: user-mode permission path */
        }
        if (rn == 15) {
            base = c->r[15];
        } else {
            arm_use_reg(c, rn);
            base = c->r[rn];
        }
        addr = u ? base + off : base - off;
        ea = p ? addr : base;
        if (load) {
            c->insn_cycles += T_LDR;
            if (byte) {
                v = arm_read(c, ea, 1, 0);
            } else {
                v = ng_ror32(arm_read(c, ea, 4, 0), (ea & 3u) * 8u);
            }
            if (c->abort) {
                arm_exc_data_abort(c);
                return 1;
            }
            if ((!p || w) && rn != 15) {
                c->r[rn] = addr;
            }
            if (rd == 15) {
                arm_write_pc(c, v & ~3u);
                c->insn_cycles += T_LDR_PC - T_LDR;
                return 2;
            }
            c->r[rd] = v;
            arm_loaded_reg(c, rd, byte ? T_LOAD_LAT_SUB : T_LOAD_LAT);
        } else {
            v = (rd == 15) ? c->pc + 12u : fast_R(c, rd);
            c->insn_cycles += T_STR;
            arm_write(c, ea, byte ? (v & 0xFFu) : v, byte ? 1 : 4, 0);
            if (c->abort) {
                arm_exc_data_abort(c);
                return 1;
            }
            if ((!p || w) && rn != 15) {
                c->r[rn] = addr;
            }
        }
        return 1;
    }
    /* B, BL */
    if ((i & 0x0E000000u) == 0x0A000000u) {
        u32 off = (i & 0x00FFFFFFu) << 2;
        if (off & 0x02000000u) {
            off |= 0xFC000000u;
        }
        if (i & (1u << 24)) {
            c->r[14] = c->pc + 4u;
        }
        arm_write_pc(c, c->pc + 8u + off);
        c->insn_cycles += T_BRANCH;
        return 2;
    }
    /* BX */
    if ((i & 0x0FFFFFF0u) == 0x012FFF10u) {
        u32 t = fast_R(c, (int)(i & 15u));
        if (t & 1u) {
            c->cpsr |= PSR_T;
            arm_write_pc(c, t & ~1u);
        } else {
            c->cpsr &= ~PSR_T;
            arm_write_pc(c, t & ~3u);
        }
        c->insn_cycles += T_BRANCH;
        return 2;
    }
    return 0;
}



/* Extra direct fast paths for instructions that would otherwise go through
 * the table decoder: multiplies, block transfers, halfword/signed transfers
 * and register-offset single transfers. Kept out of line so the hot loop's
 * code stays small. Return 0 not handled, 1 straight-line, 2 control flow. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int arm_fast_arm_extra(ArmCpu *c, u32 i)
{
    /* MUL, MLA */
    if ((i & 0x0FC000F0u) == 0x00000090u) {
        int acc = (int)((i >> 21) & 1u), s = (int)((i >> 20) & 1u);
        int rd = (int)((i >> 16) & 15u), rn = (int)((i >> 12) & 15u);
        int rs = (int)((i >> 8) & 15u), rm = (int)(i & 15u);
        u32 vs = fast_R(c, rs), res;
        if (rd == 15 || rd == rm) {
            return 0;
        }
        res = fast_R(c, rm) * vs;
        if (acc) {
            res += fast_R(c, rn);
        }
        c->insn_cycles += T_MUL_BASE + alu_mul_steps(vs, 1) - 1 + acc;
        c->r[rd] = res;
        if (s) {
            c->cpsr = alu_nz(c->cpsr, res);
        }
        return 1;
    }
    /* UMULL, UMLAL, SMULL, SMLAL */
    if ((i & 0x0F8000F0u) == 0x00800090u) {
        int sgn = (int)((i >> 22) & 1u), acc = (int)((i >> 21) & 1u), s = (int)((i >> 20) & 1u);
        int rdhi = (int)((i >> 16) & 15u), rdlo = (int)((i >> 12) & 15u);
        int rs = (int)((i >> 8) & 15u), rm = (int)(i & 15u);
        u32 vs = fast_R(c, rs), vm = fast_R(c, rm);
        u64 res;
        if (sgn) {
            res = (u64)((s64)(s32)vm * (s64)(s32)vs);
        } else {
            res = (u64)vm * (u64)vs;
        }
        if (acc) {
            res += ((u64)fast_R(c, rdhi) << 32) | fast_R(c, rdlo);
        }
        c->insn_cycles += T_MULL_BASE + alu_mul_steps(vs, sgn) - 1 + acc;
        c->r[rdlo] = (u32)res;
        c->r[rdhi] = (u32)(res >> 32);
        if (s) {
            u32 f = c->cpsr & ~(PSR_N | PSR_Z);
            if (res >> 63) {
                f |= PSR_N;
            }
            if (res == 0) {
                f |= PSR_Z;
            }
            c->cpsr = f;
        }
        return 1;
    }
    /* LDM, STM (no user-bank S form) */
    if ((i & 0x0E000000u) == 0x08000000u) {
        int pbit = (int)((i >> 24) & 1u), u = (int)((i >> 23) & 1u), s = (int)((i >> 22) & 1u);
        int w = (int)((i >> 21) & 1u), load = (int)((i >> 20) & 1u), rn = (int)((i >> 16) & 15u);
        u32 list = i & 0xFFFFu, base, addr, new_base;
        int n, r, first = 1;
        if (s) {
            return 0;
        }
        n = ng_popcount16(list);
        if (n == 0) {
            return 0;
        }
        base = fast_R(c, rn);
        new_base = u ? base + 4u * (u32)n : base - 4u * (u32)n;
        if (u) {
            addr = pbit ? base + 4u : base;
        } else {
            addr = pbit ? new_base : new_base + 4u;
        }
        c->insn_cycles += n < T_LDM_MIN ? T_LDM_MIN : n;
        if (load) {
            u32 vals[16];
            int abort_at = -1;
            for (r = 0; r < 16; r++) {
                if (!(list & (1u << r))) {
                    continue;
                }
                vals[r] = arm_read(c, addr, 4, 0);
                if (c->abort && abort_at < 0) {
                    abort_at = r;
                }
                addr += 4u;
            }
            if (abort_at >= 0) {
                for (r = 0; r < abort_at; r++) {
                    if ((list & (1u << r)) && r != rn && r != 15) {
                        c->r[r] = vals[r];
                    }
                }
                arm_exc_data_abort(c);
                return 2;
            }
            if (w) {
                c->r[rn] = new_base;
            }
            for (r = 0; r < 15; r++) {
                if (!(list & (1u << r))) {
                    continue;
                }
                c->r[r] = vals[r];
                arm_loaded_reg(c, r, T_LOAD_LAT);
            }
            if (list & 0x8000u) {
                arm_write_pc(c, vals[15] & ((c->cpsr & PSR_T) ? ~1u : ~3u));
                c->insn_cycles += T_LDM_PC;
                return 2;
            }
            return 1;
        } else {
            for (r = 0; r < 16; r++) {
                u32 v;
                if (!(list & (1u << r))) {
                    continue;
                }
                if (r == 15) {
                    v = c->pc + 12u;
                } else if (r == rn && w && !first) {
                    v = new_base;
                } else {
                    v = fast_R(c, r);
                }
                arm_write(c, addr, v, 4, 0);
                addr += 4u;
                first = 0;
            }
            if (c->abort) {
                arm_exc_data_abort(c);
                return 2;
            }
            if (w) {
                c->r[rn] = new_base;
            }
            return 1;
        }
    }
    /* Halfword and signed byte/halfword transfers */
    if ((i & 0x0E000090u) == 0x00000090u && (i & 0x60u) != 0u) {
        int pbit = (int)((i >> 24) & 1u), u = (int)((i >> 23) & 1u), imm = (int)((i >> 22) & 1u);
        int w = (int)((i >> 21) & 1u), load = (int)((i >> 20) & 1u), sh = (int)((i >> 5) & 3u);
        int rn = (int)((i >> 16) & 15u), rd = (int)((i >> 12) & 15u);
        u32 off, base, addr, ea, v;
        if ((!load && sh != 1) || (!pbit && w)) {
            return 0;
        }
        off = imm ? (((i >> 4) & 0xF0u) | (i & 0xFu)) : fast_R(c, (int)(i & 15u));
        base = (rn == 15) ? c->r[15] : fast_R(c, rn);
        addr = u ? base + off : base - off;
        ea = pbit ? addr : base;
        if (load) {
            c->insn_cycles += T_LDR;
            if (sh == 1) {
                v = arm_read(c, ea, 2, 0);
            } else if (sh == 2) {
                v = (u32)(s32)(int8_t)(u8)arm_read(c, ea, 1, 0);
            } else {
                v = (u32)(s32)(int16_t)(u16)arm_read(c, ea, 2, 0);
            }
            if (c->abort) {
                arm_exc_data_abort(c);
                return 2;
            }
            if ((!pbit || w) && rn != 15) {
                c->r[rn] = addr;
            }
            if (rd == 15) {
                arm_write_pc(c, v & ~3u);
                c->insn_cycles += T_LDR_PC - T_LDR;
                return 2;
            }
            c->r[rd] = v;
            arm_loaded_reg(c, rd, T_LOAD_LAT_SUB);
        } else {
            v = (rd == 15) ? c->pc + 12u : fast_R(c, rd);
            c->insn_cycles += T_STR;
            arm_write(c, ea, v & 0xFFFFu, 2, 0);
            if (c->abort) {
                arm_exc_data_abort(c);
                return 2;
            }
            if ((!pbit || w) && rn != 15) {
                c->r[rn] = addr;
            }
        }
        return 1;
    }
    /* Single transfer with a register-specified (shifted) offset */
    if ((i & 0x0E000000u) == 0x06000000u) {
        int pbit = (int)((i >> 24) & 1u), u = (int)((i >> 23) & 1u), byte = (int)((i >> 22) & 1u);
        int w = (int)((i >> 21) & 1u), load = (int)((i >> 20) & 1u);
        int rn = (int)((i >> 16) & 15u), rd = (int)((i >> 12) & 15u);
        u32 off, base, addr, ea, v;
        int sc = (c->cpsr & PSR_C) != 0;
        if (!pbit && w) {
            return 0;
        }
        off = alu_shift_imm((int)((i >> 5) & 3u), fast_R(c, (int)(i & 15u)), (i >> 7) & 31u,
                            (c->cpsr & PSR_C) != 0, &sc);
        base = (rn == 15) ? c->r[15] : fast_R(c, rn);
        addr = u ? base + off : base - off;
        ea = pbit ? addr : base;
        if (load) {
            c->insn_cycles += T_LDR;
            if (byte) {
                v = arm_read(c, ea, 1, 0);
            } else {
                v = ng_ror32(arm_read(c, ea, 4, 0), (ea & 3u) * 8u);
            }
            if (c->abort) {
                arm_exc_data_abort(c);
                return 2;
            }
            if ((!pbit || w) && rn != 15) {
                c->r[rn] = addr;
            }
            if (rd == 15) {
                arm_write_pc(c, v & ~3u);
                c->insn_cycles += T_LDR_PC - T_LDR;
                return 2;
            }
            c->r[rd] = v;
            arm_loaded_reg(c, rd, byte ? T_LOAD_LAT_SUB : T_LOAD_LAT);
        } else {
            v = (rd == 15) ? c->pc + 12u : fast_R(c, rd);
            c->insn_cycles += T_STR;
            arm_write(c, ea, byte ? (v & 0xFFu) : v, byte ? 1 : 4, 0);
            if (c->abort) {
                arm_exc_data_abort(c);
                return 2;
            }
            if ((!pbit || w) && rn != 15) {
                c->r[rn] = addr;
            }
        }
        return 1;
    }
    return 0;
}

ArmStop arm_run(ArmCpu *c, u64 budget)
{
    u64 end = c->cycles + budget;
    c->stop = ARM_STOP_NONE;
    while (c->cycles < end && !c->stop) {
        u32 insn = 0;
        int f, thumb, seq_ok = 0;
        u32 seq_pa = 0;
        u8 *seq_host = NULL;
        ArmFastPage *seq_e = NULL;

        if (c->wfi) {
            /* nIRQ/nFIQ wake the core regardless of the CPSR masks. */
            if (c->irq_line || c->fiq_line) {
                c->wfi = 0;
            } else {
                c->cycles = end;
                break;
            }
        }

        c->pc = c->next_pc;
        c->insn_cycles = 0;
        c->branched = 0;
        c->abort = 0;

        if (c->fiq_line && !(c->cpsr & PSR_F)) {
            c->pc = c->next_pc;
            enter_exception(c, 0x1C, ARM_MODE_FIQ, c->next_pc + 4u, 1);
            c->cycles += (u64)c->insn_cycles;
            continue;
        }
        if (c->irq_line && !(c->cpsr & PSR_I)) {
            enter_exception(c, 0x18, ARM_MODE_IRQ, c->next_pc + 4u, 0);
            c->cycles += (u64)c->insn_cycles;
            continue;
        }
        /* ENOS's idle loop just polls the INTC source registers; with no
         * enabled source pending every poll reads zero and it branches back,
         * so let the core wait here as with WFI instead of interpreting it. */
        if (c->idle_pc && c->pc == c->idle_pc && !c->irq_line && !c->fiq_line) {
            c->wfi = 1;
            continue;
        }

        if (c->fw_hook && c->pc == c->fw_hook_pc && c->fw_hook(c, c->fw_hook_ctx)) {
            c->cycles += 1u;
            continue;
        }

        /* On-chip ROM: emulate the routine instead of fetching (asic.c). */
        if (c->rom_hle && (c->pc & ~0xFFFu) == 0x58000000u) {
            u32 off = c->pc & 0xFFFu;
            if (off >= 0xCF4u && off <= 0xF38u &&
                c->rom_hle(c, c->rom_hle_ctx, off)) {
                c->cycles += (u64)(c->insn_cycles > 0 ? c->insn_cycles : 1);
                if (c->stop) {
                    break;
                }
                continue;
            }
        }

        thumb = (c->cpsr & PSR_T) != 0;
        {
            /* The fetch fast path's hit case, inline (see fetch). */
            u32 va = c->pc;
            ArmFastPage *e = fast_entry(c->fast_fetch, va);
            if (e->host && e->gen == c->bus->gen &&
                e->key == fast_key(va, (c->cpsr & 0x1Fu) == ARM_MODE_USR)) {
                u32 pa = e->pa | (va & 0x3FFu);
                if (e->attr & ARM_MEM_CACHED) {
                    icache_fetch(c, e->region, va, pa);
                } else {
                    uncached_read(c, e->region, pa, thumb ? 2 : 4);
                }
                insn = rd_host(e->host + (pa & 0x3FFu), thumb ? 2 : 4);
                f = 1;
                seq_ok = 1;
                seq_host = e->host;
                seq_pa = pa;
                seq_e = e;
            } else {
                f = fetch(c, va, thumb ? 2 : 4, &insn);
            }
        }
        if (thumb) {
            c->next_pc = c->pc + 2u;
            c->r[15] = c->pc + 4u;
        } else {
            c->next_pc = c->pc + 4u;
            c->r[15] = c->pc + 8u;
        }
        if (f < 0) {
            c->next_pc = c->pc;
            break;
        }
        if (f == 0) {
            exc_prefetch_abort(c);
        } else {
            if (c->trace && c->cycles >= c->trace_from) {
                ng_log(NG_LOG_TRACE, "%08X: %0*X  cpsr=%08X", c->pc,
                       (c->cpsr & PSR_T) ? 4 : 8, insn, c->cpsr);
            }
            if (thumb) {
                arm_exec_thumb(c, insn);
            } else {
                int r = arm_fast_arm(c, insn);
                if (!r) {
                    r = arm_fast_arm_extra(c, insn);
                }
                if (!r) {
                    arm_exec_arm(c, insn);
                }
            }
        }
        c->cycles += (u64)(c->insn_cycles > 0 ? c->insn_cycles : 1);
        if (c->stop) {
            break;
        }
        if (!c->trace && f == 1 && seq_ok && c->cycles < end && !c->branched &&
            (thumb ? (c->cpsr & PSR_T) != 0 : (c->cpsr & PSR_T) == 0)) {
            /* Straight-line fast loop: keep fetching and executing the next
             * instructions of the page without the full outer preamble. */
            for (;;) {
                u32 npc = c->next_pc, r = 0;
                if ((npc & 0x3FFu) == 0u) {
                    break;
                }
                if (c->fw_hook && npc == c->fw_hook_pc) {
                    break;
                }
                if (c->rom_hle && (npc & ~0xFFFu) == 0x58000000u) {
                    break;
                }
                c->pc = npc;
                c->insn_cycles = 0;
                c->branched = 0;
                c->abort = 0;
                if (thumb) {
                    u32 pa = seq_pa + 2u;
                    if (seq_e->attr & ARM_MEM_CACHED) {
                        icache_fetch(c, seq_e->region, npc, pa);
                    } else {
                        uncached_read(c, seq_e->region, pa, 2);
                    }
                    seq_pa = pa;
                    insn = rd_host(seq_host + (npc & 0x3FFu), 2);
                    c->next_pc = npc + 2u;
                    c->r[15] = npc + 4u;
                    arm_exec_thumb(c, insn);
                    c->cycles += (u64)(c->insn_cycles > 0 ? c->insn_cycles : 1);
                    if (c->cycles >= end || c->stop || c->branched ||
                        !(c->cpsr & PSR_T)) {
                        break;
                    }
                    continue;
                }
                {
                    u32 pa = seq_pa + 4u;
                    if (seq_e->attr & ARM_MEM_CACHED) {
                        icache_fetch(c, seq_e->region, npc, pa);
                    } else {
                        uncached_read(c, seq_e->region, pa, 4);
                    }
                    seq_pa = pa;
                    insn = ng_rd32le(seq_host + (npc & 0x3FFu));
                }
                c->next_pc = npc + 4u;
                c->r[15] = npc + 8u;
                r = arm_fast_arm(c, insn);
                if (!r) {
                    r = arm_fast_arm_extra(c, insn);
                }
                if (r) {
                    c->cycles += (u64)(c->insn_cycles > 0 ? c->insn_cycles : 1);
                    if (c->cycles >= end || c->stop || r == 2 || c->branched) {
                        break;
                    }
                    continue;
                }
                arm_exec_arm(c, insn);
                c->cycles += (u64)(c->insn_cycles > 0 ? c->insn_cycles : 1);
                break;
            }
        }
    }
    if (!c->stop && c->cycles >= end) {
        c->stop = ARM_STOP_BUDGET;
    }
    return c->stop;
}

void arm_dump(const ArmCpu *c)
{
    int i;
    for (i = 0; i < 16; i += 4) {
        ng_log(NG_LOG_INFO, "r%-2d=%08X r%-2d=%08X r%-2d=%08X r%-2d=%08X",
               i, c->r[i], i + 1, c->r[i + 1], i + 2, c->r[i + 2], i + 3, c->r[i + 3]);
    }
    ng_log(NG_LOG_INFO, "pc=%08X cpsr=%08X spsr=%08X cycles=%llu",
           c->pc, c->cpsr, c->spsr, (unsigned long long)c->cycles);
    ng_log(NG_LOG_INFO, "cp15: ctrl=%08X ttb=%08X dacr=%08X dfsr=%08X ifsr=%08X far=%08X pid=%08X",
           c->cp15.control, c->cp15.ttb, c->cp15.dacr, c->cp15.dfsr,
           c->cp15.ifsr, c->cp15.far, c->cp15.fcse_pid);
}


