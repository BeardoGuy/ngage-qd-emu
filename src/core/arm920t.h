/* N-GAGE-QD-emu: ARM920T processor (ARM9TDMI core, ARMv4T, CP15 MMU).
 *
 * Instruction set: ARMv4T only. Everything that ARMv5 added (CLZ, BLX,
 * LDRD/STRD, PLD, Q-arithmetic, Thumb BLX) takes the Undefined
 * Instruction exception, as on the real chip.
 *
 * Timing: every instruction is charged in core (FCLK) cycles following
 * the ARM9TDMI pipeline: issue cycles, load-use interlocks and branch
 * refill, plus memory cycles from the bus for uncached accesses and page
 * table walks. All numbers live in timing.h with their provenance. */
#ifndef NG_ARM920T_H
#define NG_ARM920T_H

#include "bus.h"
#include "ng_types.h"

#define ARM_MODE_USR 0x10u
#define ARM_MODE_FIQ 0x11u
#define ARM_MODE_IRQ 0x12u
#define ARM_MODE_SVC 0x13u
#define ARM_MODE_ABT 0x17u
#define ARM_MODE_UND 0x1Bu
#define ARM_MODE_SYS 0x1Fu

#define PSR_N 0x80000000u
#define PSR_Z 0x40000000u
#define PSR_C 0x20000000u
#define PSR_V 0x10000000u
#define PSR_I 0x00000080u
#define PSR_F 0x00000040u
#define PSR_T 0x00000020u

/* CP15 c1 control register bits (ARM920T) */
#define CR_M  (1u << 0)  /* MMU enable */
#define CR_A  (1u << 1)  /* alignment fault checking */
#define CR_C  (1u << 2)  /* D-cache */
#define CR_B  (1u << 7)  /* big-endian */
#define CR_S  (1u << 8)  /* system protection */
#define CR_R  (1u << 9)  /* ROM protection */
#define CR_I  (1u << 12) /* I-cache */
#define CR_V  (1u << 13) /* high vectors */
#define CR_RR (1u << 14) /* round-robin cache replacement */

#define ARM_TLB_ENTRIES 64

typedef struct ArmTlbEntry
{
    u32 mva;  /* modified virtual base, aligned to the mapping size */
    u32 mask; /* address bits that select the mapping */
    u32 pa;   /* physical base */
    u8 valid;
    u8 preserve; /* loaded while the lockdown P bit was set */
    u8 domain;
    u8 cb;        /* C and B bits */
    u8 ap[4];     /* access permission per subpage */
    u8 sub_shift; /* subpage index = (mva >> sub_shift) & 3 */
} ArmTlbEntry;

typedef struct ArmTlb
{
    ArmTlbEntry e[ARM_TLB_ENTRIES];
    u32 lockdown; /* c10: base [31:26], victim [25:20], P [0] */
    u32 counting; /* once a miss took entry 63, victim counts CPU cycles */
    u64 count_from;
    u8 hint[16];  /* last matched entry per 4 KB page hash (not architectural) */
} ArmTlb;

typedef struct ArmCp15
{
    u32 control;
    u32 ttb;
    u32 dacr;
    u32 dfsr, ifsr, far;
    u32 fcse_pid;
    u32 dcache_lock, icache_lock;
    u32 c15_test;
    ArmTlb itlb, dtlb;
    /* Bit n set: a translation through domain n succeeded since the fast
     * paths last forgot everything over a domain change (cp15.c). Not
     * architectural state. */
    u32 fast_domains;
} ArmCp15;

/* Fast paths (arm920t.c): what one successful translation of a 1 KB
 * virtual page gave, so that later accesses to it skip the TLB search and
 * the bus lookup with the same result and the same cycles. Every mapping
 * and permission granule is at least 1 KB, so the whole page translates
 * alike. An entry holds only while NgBus.gen is unchanged. */
#define ARM_FAST_PAGES 256

typedef struct ArmFastPage
{
    u64 gen;  /* NgBus.gen when filled; 0 = empty */
    u32 key;  /* virtual page | 1 for user-mode permissions */
    u32 pa;   /* physical page */
    /* host memory for the page, or NULL: use the bus; wr in the table of
     * the writes, rd in the others */
    union
    {
        const u8 *rd;
        u8 *wr;
    } host;
    const NgRegion *region;
    int attr; /* ARM_MEM_CACHED | ARM_MEM_BUFFERED, as the control register allows */
} ArmFastPage;

#define ARM_MEM_CACHED   2 /* the page's C bit, with its cache on */
#define ARM_MEM_BUFFERED 1 /* the page's B bit, with the MMU on */

/* Caches, write buffer and memory timing (arm920t.c, "memory timing").
 * Both caches hold their lines' contents: code changed in memory runs as it
 * was until its line is invalidated or replaced; data a DMA channel wrote
 * stays unseen likewise, and memory does not get a store to a dirty line
 * before that line is written back. */
#define ARM_DC_SETS     256 /* 8 KB, 2-way, 16-byte lines [DEV] */
#define ARM_IC_SETS     512 /* 16 KB, 2-way, 16-byte lines [DEV] */
#define ARM_WB_DEPTH    16  /* write buffer entries (a store each) [DEV] */
#define ARM_SDRAM_BANKS 4

typedef struct ArmMem
{
    /* Line MVA | 1 when valid; D-cache: | 2 when dirty. */
    u32 dtag[ARM_DC_SETS][2];
    u32 dpa[ARM_DC_SETS][2];      /* physical address written back on eviction */
    u8 ddata[2][ARM_DC_SETS][16]; /* D-cache line contents, by way */
    u32 itag[ARM_IC_SETS][2];
    u8 idata[ARM_IC_SETS][2][16]; /* I-cache line contents, as filled */
    u32 iline;                                     /* MVA of the line the last fetch hit | 1; 0 = none */
    u32 iset, iway;                                /* its set and way */
    u8 dvictim[ARM_DC_SETS], ivictim[ARM_IC_SETS]; /* next way to replace */
    int dirty;                                     /* dirty lines in the D-cache */
    int wb_frac;                                   /* the write buffer's drain time, 1/100 cycles left over */
    /* Write buffer: when each entry will have been written, oldest
     * first, and when the newest will. */
    u64 wb_done[ARM_WB_DEPTH];
    int wb_head, wb_count;
    u64 wb_last;
    u64 wb_issue;             /* when the last write left the buffer for memory */
    u32 row[ARM_SDRAM_BANKS]; /* SDRAM row open in each bank | 1; 0 = none */
    u64 io_free;              /* the peripheral bus is free from this cycle */
    u32 tick_fp;              /* CPU cycles per 26 MHz tick, x 256 */
} ArmMem;

/* Why run() returned */
typedef enum
{
    ARM_STOP_NONE = 0,
    ARM_STOP_BUDGET,      /* cycle budget used up */
    ARM_STOP_BUS_FAULT,   /* strict mode: unmapped physical access */
    ARM_STOP_UNSUPPORTED, /* guest used a feature not yet modelled */
    ARM_STOP_BREAK,       /* debugger breakpoint */
    ARM_STOP_RESET,       /* the phone's software asked for a reset */
    ARM_STOP_POWER_OFF    /* the UEM switched the phone off */
} ArmStop;

typedef struct ArmCpu
{
    u32 r[16];
    u32 cpsr;
    u32 spsr; /* SPSR of the current mode */
    /* banked registers: index 0 usr/sys, 1 fiq, 2 irq, 3 svc, 4 abt, 5 und */
    u32 bank_r13[6], bank_r14[6], bank_spsr[6];
    u32 usr_r8_12[5], fiq_r8_12[5];

    u32 pc;       /* address of the instruction being executed */
    u32 next_pc;  /* address of the next instruction */
    int branched; /* current instruction wrote the PC */

    u64 cycles;      /* core (FCLK) cycles since reset */
    int insn_cycles; /* cycles charged to the current instruction */

    /* Load-use interlocks: the cycle at which each register's pending
     * load result becomes available to a consumer. */
    u64 reg_ready[16]; /* absolute cycle each loaded register is ready */
    u64 ready_max; /* the latest of reg_ready[], to skip the check */

    int irq_line, fiq_line; /* level-sensitive inputs from the ASIC */
    int wfi;                /* waiting for interrupt (CP15 c7, c0, 4) */
    /* Address of a guest loop that only polls for interrupts (ENOS's idle
     * wait loop, found by machine.c); while no interrupt is pending, the
     * core waits there as if it had executed WFI. 0 = none. */
    u32 idle_pc;

    int abort; /* set by memory helpers on a data abort */
    ArmStop stop;
    int strict; /* stop on unmapped physical accesses */
    /* 1: LDM/STM addresses with A1 set access halfwords (Bluetooth module's
     * processor); 0 on the phone's ARM915T. */
    int block_a1;
    int trace;
    u64 trace_from; /* with trace: first cycle to log */

    ArmCp15 cp15;
    NgBus *bus;

    u32 lfsr; /* deterministic pseudo-random source */

    ArmMem mem;
    int io_used; /* a peripheral-bus access since the idle skip last looked */
    /* The last store: its instruction's address and when it ended, for
     * the cycle a load right after a store loses [DEV]. */
    u32 st_pc;
    u64 st_end;
    /* The last MRC p15 likewise: the next one to the same register right
     * after it waits a cycle [DEV]. */
    u32 mrc_pc;
    int mrc_rd;
    u64 mrc_end;
    /* Accesses that missed the fast paths (for --profile; counted on the
     * full path only). Not architectural state. */
    u64 miss_fetch, miss_read, miss_write;
    u64 idle_skipped; /* cycles the idle skip counted instead of running */

    ArmFastPage fast_fetch[ARM_FAST_PAGES];
    ArmFastPage fast_read[ARM_FAST_PAGES];
    ArmFastPage fast_write[ARM_FAST_PAGES];

    /* High-level emulation of the UPP's on-chip ROM routines, which cannot
     * be read out of the chip (asic.c). Called before fetching an
     * instruction from the ROM's virtual page; off is pc & 0xFFF. Returns 1
     * when it has emulated the routine and set next_pc to the return. */
    int (*rom_hle)(struct ArmCpu *c, void *ctx, u32 off);
    void *rom_hle_ctx;

    /* One stand-in for a value the emulated phone lacks (machine.c):
     * called before the instruction at fw_hook_pc runs; returns 1 when it
     * has done that instruction's work and set next_pc. */
    u32 fw_hook_pc;
    int (*fw_hook)(struct ArmCpu *c, void *ctx);
    void *fw_hook_ctx;

    /* An instruction address the JIT must leave to the interpreter; 0: none. */
    u32 watch_pc;
    struct JitState *jit; /* the JIT's memory; NULL: interpreter */
} ArmCpu;

/* How arm_run executes instructions. Both give the same state in the same
 * cycle; the plain interpreter is the reference for the JIT. */
typedef enum
{
    ARM_ENGINE_INTERPRETER = 0,
    ARM_ENGINE_JIT /* machine code made from the I-cache's lines (arm_block.c) */
} ArmEngine;

void arm_init(ArmCpu *cpu, NgBus *bus);
/* Chooses the engine; a reset keeps it. Returns 0, and leaves the
 * interpreter, if there is no JIT for the host or no memory for code. */
int arm_set_engine(ArmCpu *cpu, ArmEngine engine);
void arm_reset(ArmCpu *cpu);
/* Run until at least `cycles` have elapsed or the CPU stops. */
ArmStop arm_run(ArmCpu *cpu, u64 cycles);
void arm_set_irq(ArmCpu *cpu, int level);
void arm_set_fiq(ArmCpu *cpu, int level);
void arm_dump(const ArmCpu *cpu);
/* The core clock, for the 26 MHz peripheral bus's timing. */
void arm_set_clock(ArmCpu *cpu, u32 hz);

/* ---- internal interface shared by the core's source files ---- */
void arm_set_cpsr(ArmCpu *cpu, u32 value);
void arm_switch_mode(ArmCpu *cpu, u32 mode);
int arm_mode_has_spsr(u32 cpsr);
u32 arm_get_user_reg(ArmCpu *cpu, int n);
void arm_set_user_reg(ArmCpu *cpu, int n, u32 v);
void arm_write_pc(ArmCpu *cpu, u32 addr);
void arm_exc_undefined(ArmCpu *cpu);
void arm_exc_swi(ArmCpu *cpu);
void arm_exc_data_abort(ArmCpu *cpu);
/* Forget cached fast-page translations in [mva, mva+mask] (fetch or data). */
void arm_fast_drop(ArmCpu *cpu, int fetch, u32 mva, u32 mask);

/* Data accesses through the MMU. user != 0 forces user-mode permission
 * checks (LDRT/STRT). On an abort these set cpu->abort, fill FSR/FAR and
 * return 0; the instruction must then leave its registers unchanged
 * (ARM920T base-restored abort model) and call arm_exc_data_abort. */
u32 arm_read(ArmCpu *cpu, u32 va, int size, int user);
/* CP15 c7 (cache and write-buffer operations) for cp15.c: does the
 * operation and returns its cycles, or -1 if it is not one. */
int arm_cache_op(ArmCpu *cpu, int crm, int opc2, u32 v);
/* An uncached read by the MMU's table walk: its cycles. */
int arm_walk_cost(ArmCpu *cpu, u32 pa);
void arm_write(ArmCpu *cpu, u32 va, u32 value, int size, int user);

/* A word of an LDM or STM (see block_a1). */
static inline u32 arm_read_block(ArmCpu *c, u32 addr)
{
    if (c->block_a1 && (addr & 2u)) {
        u32 lo = arm_read(c, addr, 2, 0);
        return lo | arm_read(c, addr + 2u, 2, 0) << 16;
    }
    return arm_read(c, addr, 4, 0);
}

static inline void arm_write_block(ArmCpu *c, u32 addr, u32 v)
{
    if (c->block_a1 && (addr & 2u)) {
        arm_write(c, addr, v & 0xFFFFu, 2, 0);
        arm_write(c, addr + 2u, v >> 16, 2, 0);
        return;
    }
    arm_write(c, addr, v, 4, 0);
}

/* Interlock helpers (timing.h) */
static inline void arm_use_reg(ArmCpu *c, int reg)
{
    u64 now = c->cycles + (u64)c->insn_cycles;
    if (c->ready_max > now && c->reg_ready[reg] > now) {
        c->insn_cycles += (int)(c->reg_ready[reg] - now);
    }
}

static inline void arm_loaded_reg(ArmCpu *c, int reg, int latency)
{
    u64 ready = c->cycles + (u64)c->insn_cycles + (u64)latency;
    c->reg_ready[reg] = ready;
    if (ready > c->ready_max) {
        c->ready_max = ready;
    }
}

/* Fills the ARM decoder's table (arm_exec.c); arm_init calls it. */
void arm_decode_init(void);
void arm_exec_arm(ArmCpu *cpu, u32 insn);
typedef void (*ArmHandler)(ArmCpu *cpu, u32 insn);
/* What arm_exec_arm calls for insn once its condition holds, and what
 * arm_exec_thumb calls. */
ArmHandler arm_handler_of(u32 insn);
ArmHandler arm_thumb_handler_of(u32 insn);
/* The same without the table, for the tests. */
void arm_exec_arm_full(ArmCpu *cpu, u32 insn);
void arm_exec_thumb(ArmCpu *cpu, u32 insn);
/* The same without the copies, for the tests. */
void arm_exec_thumb_full(ArmCpu *cpu, u32 insn);

/* For arm_block.c: the fetch fast path's entry for va if the I-TLB holds its
 * page, and it is cacheable and has host memory, else NULL; and the I-cache
 * line with va, filled first if need be (the cost goes to insn_cycles). */
const ArmFastPage *arm_fetch_page(ArmCpu *cpu, u32 va, int user);
void arm_fetch_line(ArmCpu *cpu, const ArmFastPage *e, u32 va);

/* cp15.c */
void cp15_reset(ArmCpu *cpu);
int cp15_mrc(ArmCpu *cpu, int opc1, int crn, int crm, int opc2, u32 *out);
int cp15_mcr(ArmCpu *cpu, int opc1, int crn, int crm, int opc2, u32 value);
/* access: 0 read, 1 write, 2 instruction fetch. Returns 0 on success or
 * the fault status (domain << 4 | status). */
u32 cp15_translate(ArmCpu *cpu, u32 va, int access, int user, u32 *pa, u8 *cb);
/* The I-TLB's entry for va (cp15_translate then costs nothing): the mask of
 * the part around va that has the same permissions. 0: none, or MMU off. */
u32 cp15_itlb_mask(ArmCpu *cpu, u32 va);
u32 cp15_mva(const ArmCpu *cpu, u32 va);

#endif
