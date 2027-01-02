/* N-GAGE-QD-emu: ARM920T core: state, modes, exceptions, memory path, run loop. */
#include "arm920t.h"
#include "arm_jit.h"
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

/* The ROM's libraries run in both modes, so the two get entries apart. */
static inline ArmFastPage *fast_entry(ArmFastPage *t, u32 va, int user)
{
    return &t[((va >> 10) ^ (user ? ARM_FAST_PAGES / 2u : 0u)) & (ARM_FAST_PAGES - 1u)];
}

static u32 fast_key(u32 va, int user)
{
    return (va & ~0x3FFu) | (user ? 1u : 0u);
}

/* Remembers that va (user) translated to pa; free_ is what the full path
 * passes as "no cycles". */
static void fast_fill(ArmCpu *c, ArmFastPage *t, u32 va, int user, u32 pa, int write, int attr)
{
    ArmFastPage *e = fast_entry(t, va, user);
    u32 avail = 0, page = pa & ~0x3FFu;
    if (write) {
        u8 *host = ng_bus_direct(c->bus, page, 1, &avail, &e->region);
        e->host.wr = avail < 0x400u ? NULL : host;
    } else {
        u8 *host = ng_bus_direct(c->bus, page, 0, &avail, &e->region);
        /* Not the on-chip ROM's page: arm_run emulates its routines before
         * a fetch, and only off the inline fetch path. */
        int routines = t == c->fast_fetch && (va & ~0xFFFu) == 0x58000000u;
        e->host.rd = avail < 0x400u || routines ? NULL : host;
    }
    e->attr = attr;
    e->gen = c->bus->gen;
    e->key = fast_key(va, user);
    e->pa = page;
}

static void fast_forget(ArmFastPage *t, u32 va)
{
    int user;
    for (user = 0; user < 2; user++) {
        ArmFastPage *e = fast_entry(t, va, user);
        if (e->key == fast_key(va, user)) {
            e->gen = 0;
        }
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
    if (c->jit) {
        arm_jit_page_gone(c, fetch, mva, mask);
    }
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
 * more from flash. Both caches hold their lines' contents: stale reads after
 * DMA and self-modifying code delays are modelled (the two instructions
 * after a store are prefetched into the I-cache first). A D-cache read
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
#define MEM_IFILL_SDRAM     17  /* [DEV] instruction fetch: 16.3-17.7 a line */
#define MEM_WRITE_BACK      33  /* [DEV] a dirty victim before a fill */
#define MEM_SDRAM_READ      13  /* [DEV] uncached word; 14 with the LDR */
#define MEM_SDRAM_READ_SUB  12  /* [DEV] uncached byte or halfword */
#define MEM_SDRAM_ROW_READ  8   /* [DEV] row change on a read */
#define MEM_SDRAM_WRITE     610 /* [DEV] word store drain, 1/100 cycles */
#define MEM_SDRAM_WRITE_SUB 508 /* [DEV] byte or halfword, 1/100 cycles */
#define MEM_SDRAM_ROW_WRITE 11  /* [DEV] row change on a write */
#define MEM_FLASH_READ      27  /* [DEV] uncached word; 28.4 with the LDR */
#define MEM_FLASH_READ_SUB  24  /* [DEV] uncached byte or halfword */
#define MEM_CLEAN_DIRTY     7   /* [DEV] a clean operation writing a line back */
/* [DEV] when the core goes on after a peripheral access: IO_SYNC cycles
 * of its own clock after an edge this many ticks before the last. */
#define IO_READ_EARLY  3
#define IO_WRITE_EARLY 2
#define IO_SYNC        8u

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

/* A peripheral-bus access that may start at `from`: when the core goes on. */
static u64 io_access(ArmCpu *c, const NgRegion *r, u32 pa, int write, u64 from)
{
    ArmMem *m = &c->mem;
    u64 start = from > m->io_free ? from : m->io_free;
    u64 k = (start * 256u + m->tick_fp - 1u) / m->tick_fp;
    int n = region_ticks(r, pa, write), early = write ? IO_WRITE_EARLY : IO_READ_EARLY;
    int rest = (write ? 2 : 1) + (m->tick_fp <= 3u * 256u);
    u64 go = (k + (u64)(n > early ? n - early : 0)) * m->tick_fp / 256u + IO_SYNC;
    c->io_used = 1;
    m->io_free = ((k + (u64)(n + rest)) * m->tick_fp + 255u) / 256u;
    return go > from ? go : from + 1u;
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
    /* [DEV] the peripheral bus takes a read a cycle after the write buffer
     * is empty. */
    u64 drained = c->mem.wb_last > mem_now(c) ? c->mem.wb_last + 1u : 0;
    wb_wait(c);
    switch (r->kind) {
    case NG_MEM_SDRAM:
        c->insn_cycles += (size == 4 ? MEM_SDRAM_READ : MEM_SDRAM_READ_SUB) +
                          (sdram_row(&c->mem, pa) ? MEM_SDRAM_ROW_READ : 0);
        break;
    case NG_MEM_TICKS:
        mem_stall_until(c, io_access(c, r, pa, 0, drained ? drained : mem_now(c)));
        break;
    case NG_MEM_FLASH:
        c->insn_cycles += size == 4 ? MEM_FLASH_READ : MEM_FLASH_READ_SUB;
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
        if (c->mem.io_free < mem_now(c) + 2u) {
            c->mem.io_free = mem_now(c) + 2u;
        }
    }
    return c->insn_cycles - before;
}

/* A line fill from r (a cache miss): the write buffer first, then
 * `victim_dirty` lines written back, then the line. */
static void line_fill(ArmCpu *c, const NgRegion *r, u32 pa, int victim_dirty, int insn)
{
    wb_wait(c);
    c->bus->effects++; /* the next pass of the idle loop is quicker */
    if (victim_dirty) {
        c->insn_cycles += MEM_WRITE_BACK;
    }
    switch (r->kind) {
    case NG_MEM_SDRAM:
        c->insn_cycles += (insn ? MEM_IFILL_SDRAM : MEM_LINE_FILL_SDRAM) +
                          (sdram_row(&c->mem, pa) ? MEM_SDRAM_ROW_READ : 0);
        break;
    case NG_MEM_FLASH:
        c->insn_cycles += insn ? r->ifill : r->fill;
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

/* Writes a dirty line's contents to memory; it is clean then.  Costs are
 * charged by the caller. */
static void dline_to_memory(ArmCpu *c, u32 set, u32 way)
{
    ArmMem *m = &c->mem;
    const u8 *line = m->ddata[way][set];
    u32 pa = m->dpa[set][way], avail = 0, i;
    const NgRegion *r;
    u8 *host = ng_bus_direct(c->bus, pa, 1, &avail, &r);
    m->dtag[set][way] &= ~2u;
    m->dirty--;
    c->bus->effects++;
    if (host && avail >= 16u) {
        memcpy(host, line, 16);
        return;
    }
    for (i = 0; i < 16u; i += 4u) {
        ng_bus_write(c->bus, pa + i, ng_rd32le(line + i), 4, NULL);
    }
    if (c->bus->fault) {
        if (c->strict) {
            c->stop = ARM_STOP_BUS_FAULT;
        }
        c->bus->fault = 0;
    }
}

/* A cacheable read: on a miss, the line fill.  Returns the byte for pa in
 * the cache line, or NULL on a bus fault during the fill. */
static inline u8 *dcache_read(ArmCpu *c, const NgRegion *r, u32 va, u32 pa, const u8 *host)
{
    ArmMem *m = &c->mem;
    u32 mva = mem_mva(c, va), set = (mva >> 4) & (ARM_DC_SETS - 1u), i;
    int way = dcache_way(m, mva);
    if (way < 0) {
        u32 *t;
        u8 *line;
        int dirty;
        way = m->dvictim[set];
        t = &m->dtag[set][way];
        line = m->ddata[way][set];
        dirty = (*t & 3u) == 3u;
        m->dvictim[set] ^= 1u;
        if (dirty) {
            dline_to_memory(c, set, (u32)way);
        }
        if (c->jit) {
            arm_jit_dline_gone(c, *t & ~15u);
        }
        *t = 0;
        line_fill(c, r, pa, dirty, 0);
        if (host) {
            memcpy(line, host - (pa & 15u), 16);
        } else {
            for (i = 0; i < 16u; i += 4u) {
                u32 v = ng_bus_read(c->bus, (pa & ~15u) + i, 4, NULL);
                if (c->bus->fault) {
                    return NULL;
                }
                ng_wr32le(line + i, v);
            }
        }
        m->dpa[set][way] = pa & ~15u;
        *t = (mva & ~15u) | 1u;
    }
    return m->ddata[way][set] + (pa & 15u);
}

/* A store: a hit in a write-back page dirties the line and returns its
 * byte in the cache (memory is not written yet); anything else goes to the
 * write buffer, or straight to memory if unbuffered (NULL). */
static inline u8 *dcache_write(ArmCpu *c, const NgRegion *r, u32 va, u32 pa, u32 value, int size, int attr)
{
    if (attr & ARM_MEM_CACHED) {
        ArmMem *m = &c->mem;
        u32 mva = mem_mva(c, va);
        int way = dcache_way(m, mva);
        if (way >= 0) {
            u32 set = (mva >> 4) & (ARM_DC_SETS - 1u), *t = &m->dtag[set][way];
            u8 *line = m->ddata[way][set];
            wr_host(line + (pa & 15u), value, size);
            if (attr & ARM_MEM_BUFFERED) {
                if (!(*t & 2u)) {
                    *t |= 2u;
                    m->dirty++;
                }
                return line + (pa & 15u);
            }
        }
        /* write-through: hit or miss, buffered [TRM] */
        wb_push(c, r, pa, size);
        return NULL;
    }
    if (attr & ARM_MEM_BUFFERED) {
        wb_push(c, r, pa, size);
    } else {
        uncached_write(c, r, pa, size);
    }
    return NULL;
}

/* An instruction fetch from a cacheable page: the line in the I-cache,
 * filled first on a miss from `host` if not NULL else over the bus. */
static inline const u8 *icache_fetch(ArmCpu *c, const NgRegion *r, u32 va, u32 pa, const u8 *host)
{
    ArmMem *m = &c->mem;
    u32 mva = mem_mva(c, va), tag = (mva & ~15u) | 1u, set, way, i;
    u32 *t;
    u8 *line;
    if (tag == m->iline) {
        return m->idata[m->iset][m->iway];
    }
    set = (mva >> 4) & (ARM_IC_SETS - 1u);
    t = m->itag[set];
    if (t[0] == tag || t[1] == tag) {
        way = t[0] == tag ? 0u : 1u;
    } else {
        way = m->ivictim[set];
        line = m->idata[set][way];
        t[way] = 0;
        m->iline = 0; /* it may be the line replaced */
        if (c->jit) {
            arm_jit_line_filled(c, set, way);
        }
        line_fill(c, r, pa, 0, 1);
        if (host) {
            memcpy(line, host - (pa & 15u), 16);
        } else {
            for (i = 0; i < 16u; i += 4u) {
                u32 v = ng_bus_read(c->bus, (pa & ~15u) + i, 4, NULL);
                if (c->bus->fault) {
                    return NULL;
                }
                ng_wr32le(line + i, v);
            }
        }
        t[way] = tag;
        m->ivictim[set] ^= 1u;
    }
    m->iline = tag;
    m->iset = set;
    m->iway = way;
    return m->idata[set][way];
}

/* With the MMU off every fetch is cacheable when the I-cache is on. */
static int fetch_attr(const ArmCpu *c, u8 cb)
{
    return ((c->cp15.control & CR_I) && (!(c->cp15.control & CR_M) || (cb & 2))) ? ARM_MEM_CACHED : 0;
}

const ArmFastPage *arm_fetch_page(ArmCpu *c, u32 va, int user)
{
    const ArmFastPage *e = fast_entry(c->fast_fetch, va, user);
    u32 mask;
    if ((e->gen != c->bus->gen || e->key != fast_key(va, user)) && (mask = cp15_itlb_mask(c, va)) != 0) {
        u32 pa;
        u8 cb;
        if (!cp15_translate(c, va, 2, user, &pa, &cb)) { /* a hit: no cost */
            c->miss_fetch++;
            fast_fill(c, c->fast_fetch, va, user, pa, 0, fetch_attr(c, cb));
            if (c->jit && e->host.rd && (e->attr & ARM_MEM_CACHED)) {
                arm_jit_page_back(c, va, user, mask);
            }
        }
    }
    return e->host.rd && e->gen == c->bus->gen && e->key == fast_key(va, user) && (e->attr & ARM_MEM_CACHED) ? e : NULL;
}

void arm_fetch_line(ArmCpu *c, const ArmFastPage *e, u32 va)
{
    (void)icache_fetch(c, e->region, va, e->pa | (va & 0x3FFu),
                       e->host.rd ? e->host.rd + (va & 0x3FFu) : NULL);
}

/* A clean (and optionally invalidate) of one D-cache line: its cycles. */
static int dcache_clean(ArmCpu *c, u32 set, u32 way, int invalidate)
{
    u32 *t = &c->mem.dtag[set][way];
    int cyc = 8; /* [DEV] */
    if ((*t & 3u) == 3u) {
        dline_to_memory(c, set, way);
        cyc += MEM_CLEAN_DIRTY;
    }
    if (c->jit) {
        if (invalidate) {
            arm_jit_dline_gone(c, *t & ~15u);
        } else {
            arm_jit_dline_clean(c, *t & ~15u);
        }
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
        if (c->jit) {
            arm_jit_lines_gone(c);
        }
        m->iline = 0;
        return 6;
    case 0x51: /* invalidate I-cache line (MVA) [HYP] 5 */
        set = (mva >> 4) & (ARM_IC_SETS - 1u);
        for (i = 0; i < 2; i++) {
            if (m->itag[set][i] == (mva | 1u)) {
                m->itag[set][i] = 0;
                if (c->jit) {
                    arm_jit_line_filled(c, set, i);
                }
            }
        }
        m->iline = 0;
        return 5;
    case 0x60: /* invalidate D-cache [HYP] as the I-cache's */
        memset(m->dtag, 0, sizeof m->dtag);
        if (c->jit) {
            arm_jit_dlines_gone(c);
        }
        m->dirty = 0;
        return 5;
    case 0x70: /* invalidate both [HYP] */
        memset(m->itag, 0, sizeof m->itag);
        if (c->jit) {
            arm_jit_lines_gone(c);
        }
        memset(m->dtag, 0, sizeof m->dtag);
        if (c->jit) {
            arm_jit_dlines_gone(c);
        }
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
            if (c->jit) {
                arm_jit_dline_gone(c, mva);
            }
        }
        return 5;
    case 0xA0: /* clean the whole D-cache (TI) [DEV] 8, and 8 a dirty line */
    {
        int cyc = 8 + 8 * m->dirty;
        for (set = 0; set < ARM_DC_SETS && m->dirty; set++) {
            for (way = 0; way < 2; way++) {
                if (m->dtag[set][way] & 2u) {
                    dline_to_memory(c, set, (u32)way);
                }
            }
        }
        if (c->jit) {
            arm_jit_dlines_clean(c);
        }
        return cyc;
    }
    case 0xA1: /* clean D-cache line (MVA) [DEV] */
    case 0xE1: /* clean and invalidate D-cache line (MVA) */
        way = dcache_way(m, mva);
        if (way < 0) {
            return 8;
        }
        return dcache_clean(c, (mva >> 4) & (ARM_DC_SETS - 1u), (u32)way, crm == 14);
    case 0xA2: /* clean D-cache line (index: set 11:4, way 31) [HYP] */
    case 0xE2: /* clean and invalidate D-cache line (index) [DEV] */
        return dcache_clean(c, (v >> 4) & (ARM_DC_SETS - 1u), v >> 31, crm == 14);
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

void arm_set_clock(ArmCpu *c, u32 bus_div)
{
    c->mem.tick_fp = bus_div ? bus_div * 256u : 256u;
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
    /* User mode's own accesses are checked as user accesses too. */
    user |= (c->cpsr & 0x1Fu) == ARM_MODE_USR;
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
    e = fast_entry(c->fast_read, va, user);
    if (e->gen == c->bus->gen && e->key == fast_key(va, user)) {
        pa = (e->pa | (va & 0x3FFu)) & ~(u32)(size - 1);
        if (e->host.rd) {
            if (e->attr & ARM_MEM_CACHED) {
                u8 *p = dcache_read(c, e->region, va, pa, e->host.rd + (pa & 0x3FFu));
                if (!p) {
                    if (c->strict) {
                        c->stop = ARM_STOP_BUS_FAULT;
                    }
                    data_fault(c, va, 0x8);
                    return 0;
                }
                if (c->jit) {
                    arm_jit_dline_read(c, va, user, p - (pa & 15u) + (va & 15u));
                }
                return rd_host(p, size);
            }
            uncached_read(c, e->region, pa, size);
            return rd_host(e->host.rd + (pa & 0x3FFu), size);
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
    if (r && (attr & ARM_MEM_CACHED)) {
        const u8 *host = e->host.rd ? e->host.rd + (pa & 0x3FFu) : NULL;
        u8 *p = dcache_read(c, r, va, pa, host);
        if (!p) {
            if (c->strict) {
                c->stop = ARM_STOP_BUS_FAULT;
            }
            data_fault(c, va, 0x8);
            return 0;
        }
        v = rd_host(p, size);
    } else {
        if (r) {
            uncached_read(c, r, pa, size);
        }
        v = ng_bus_read(c->bus, pa, size, NULL);
        if (!bus_check(c)) {
            if (c->stop != ARM_STOP_BUS_FAULT) {
                data_fault(c, va, 0x8);
            }
            return 0;
        }
    }
    return v;
}

static int fetch(ArmCpu *c, u32 va, int size, u32 *out);

/* Two instructions after a store were prefetched before it reached memory,
 * so they run as they were [DEV: smc_same_line]. */
static void prefetch_ahead(ArmCpu *c)
{
    u32 step = (c->cpsr & PSR_T) ? 2u : 4u, i, insn;
    ArmStop stop = c->stop;
    for (i = 1; i <= 2; i++) {
        u32 va = c->pc + i * step, ifsr = c->cp15.ifsr;
        if (arm_fetch_page(c, va, (c->cpsr & 0x1Fu) == ARM_MODE_USR)) {
            (void)fetch(c, va, (int)step, &insn);
        }
        c->cp15.ifsr = ifsr;
    }
    c->stop = stop;
}

void arm_write(ArmCpu *c, u32 va, u32 value, int size, int user)
{
    u32 pa, fsr;
    u8 cb = 0;
    int attr;
    ArmFastPage *e;
    const NgRegion *r;
    user |= (c->cpsr & 0x1Fu) == ARM_MODE_USR;
    c->bus->effects++;
    c->st_pc = c->pc;
    if (va - c->pc < 12u) {
        prefetch_ahead(c);
    }
    if ((c->cp15.control & CR_A) && (va & (u32)(size - 1))) {
        data_fault(c, va, 0x1);
        return;
    }
    e = fast_entry(c->fast_write, va, user);
    if (e->gen == c->bus->gen && e->key == fast_key(va, user)) {
        pa = (e->pa | (va & 0x3FFu)) & ~(u32)(size - 1);
        if (e->host.wr) {
            const u8 *p = dcache_write(c, e->region, va, pa, value, size, e->attr);
            c->st_end = mem_now(c);
            if (!p) {
                wr_host(e->host.wr + (pa & 0x3FFu), value, size);
            } else if (c->jit) {
                arm_jit_dline_dirty(c, va, user, p - (pa & 15u) + (va & 15u));
            }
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
    if (r && dcache_write(c, r, va, pa, value, size, attr)) {
        c->st_end = mem_now(c);
        return;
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
    ArmFastPage *e = fast_entry(c->fast_fetch, va, user);
    const NgRegion *r;
    if (e->gen == c->bus->gen && e->key == fast_key(va, user)) {
        pa = e->pa | (va & 0x3FFu);
        if (e->host.rd) {
            if (e->attr & ARM_MEM_CACHED) {
                const u8 *line = icache_fetch(c, e->region, va, pa, e->host.rd + (pa & 0x3FFu));
                *out = line ? rd_host(line + (pa & 15u), size) : 0;
                if (!line) {
                    if (c->strict) {
                        c->stop = ARM_STOP_BUS_FAULT;
                        return -1;
                    }
                    c->cp15.ifsr = 0x8;
                    return 0;
                }
                return 1;
            }
            uncached_read(c, e->region, pa, size);
            *out = rd_host(e->host.rd + (pa & 0x3FFu), size);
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
        if (c->jit && e->host.rd && attr) {
            arm_jit_page_back(c, va, user, cp15_itlb_mask(c, va));
        }
    }
    r = ng_bus_region(c->bus, pa);
    if (attr & ARM_MEM_CACHED) {
        const u8 *host = e->host.rd ? e->host.rd + (pa & 0x3FFu) : NULL;
        const u8 *line = icache_fetch(c, r, va, pa, host);
        if (!line) {
            c->bus->fault = 0;
            if (c->strict) {
                c->stop = ARM_STOP_BUS_FAULT;
                return -1;
            }
            c->cp15.ifsr = 0x8;
            return 0;
        }
        *out = rd_host(line + (pa & 15u), size);
    } else {
        if (r) {
            uncached_read(c, r, pa, size);
        }
        *out = ng_bus_read(c->bus, pa, size, NULL);
    }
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
    struct JitState *jit = c->jit;
    u32 watch_pc = c->watch_pc;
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
    c->watch_pc = watch_pc;
    c->jit = jit;
    if (jit) {
        arm_jit_dlines_gone(c);
        arm_jit_lines_gone(c);
    }
    c->lfsr = 0xACE1u;
    c->st_pc = 1u;
    arm_set_clock(c, 1); /* the ASIC sets the bus divider */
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
        c->insn_cycles += T_MUL_BASE + alu_mul_steps(vs, 1);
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
        c->insn_cycles += T_MULL_BASE + alu_mul_steps(vs, sgn);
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
        int n, r;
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
        c->insn_cycles += (load && (list & 0x8000u)) ? n : n < T_LDM_MIN ? T_LDM_MIN : n;
        if (load) {
            u32 vals[16];
            int abort_at = -1;
            for (r = 0; r < 16; r++) {
                if (!(list & (1u << r))) {
                    continue;
                }
                vals[r] = arm_read_block(c, addr);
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
            for (r = 0; r < 15; r++) {
                if (!(list & (1u << r))) {
                    continue;
                }
                c->r[r] = vals[r];
            }
            if (w && (!(list & (1u << rn)) || n == 1 || (list >> rn) != 1u)) {
                c->r[rn] = new_base;
            }
            if (n >= 2 && !(list & 0x8000u)) {
                for (r = 14; !(list & (1u << r)); r--) {
                }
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
                v = r == 15 ? c->pc + 12u : fast_R(c, r);
                arm_write_block(c, addr, v);
                addr += 4u;
            }
            if (c->abort) {
                arm_exc_data_abort(c);
                return 2;
            }
            if (w) {
                c->r[rn] = new_base;
            }
            if (n == 1) {
                c->st_pc = 1u;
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
        if ((!pbit && w) || (i & 0x10u)) {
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
        const u8 *seq_host = NULL;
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

        if (c->jit && arm_jit_run(c, end)) {
            c->insn_cycles = 0;
            c->branched = 0;
            c->abort = 0;
            if (c->stop) {
                break;
            }
            continue;
        }

        /* On-chip ROM: emulate the routine instead of fetching (asic.c). */
        if (c->rom_hle && (c->pc & ~0xFFFu) == 0x58000000u) {
            u32 off = c->pc & 0xFFFu;
            if (((off >= 0xCF4u && off <= 0xF38u) || off == 0x908u) &&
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
            int user = (c->cpsr & 0x1Fu) == ARM_MODE_USR;
            ArmFastPage *e = fast_entry(c->fast_fetch, va, user);
            if (e->host.rd && e->gen == c->bus->gen &&
                e->key == fast_key(va, user)) {
                u32 pa = e->pa | (va & 0x3FFu);
                if (e->attr & ARM_MEM_CACHED) {
                    const u8 *line = icache_fetch(c, e->region, va, pa, e->host.rd + (pa & 0x3FFu));
                    insn = line ? rd_host(line + (pa & 15u), thumb ? 2 : 4) : 0;
                } else {
                    uncached_read(c, e->region, pa, thumb ? 2 : 4);
                    insn = rd_host(e->host.rd + (pa & 0x3FFu), thumb ? 2 : 4);
                }
                f = 1;
                seq_ok = 1;
                seq_host = e->host.rd;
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
        if (0 && !c->trace && f == 1 && seq_ok && c->cycles < end && !c->branched &&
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
                        const u8 *line = icache_fetch(c, seq_e->region, npc, pa,
                                                      seq_host + (pa & 0x3FFu));
                        insn = line ? rd_host(line + (pa & 15u), 2) : 0;
                    } else {
                        uncached_read(c, seq_e->region, pa, 2);
                        insn = rd_host(seq_host + (npc & 0x3FFu), 2);
                    }
                    seq_pa = pa;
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
                        const u8 *line = icache_fetch(c, seq_e->region, npc, pa,
                                                      seq_host + (pa & 0x3FFu));
                        insn = line ? rd_host(line + (pa & 15u), 4) : 0;
                    } else {
                        uncached_read(c, seq_e->region, pa, 4);
                        insn = ng_rd32le(seq_host + (npc & 0x3FFu));
                    }
                    seq_pa = pa;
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


