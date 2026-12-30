/* N-GAGE-QD-emu: N-Gage physical memory map and device wiring.
 *
 * The N-Gage's Nokia ASIC is undocumented, so this map is built from the
 * ROM itself: anything the bootstrap touches that is not mapped below
 * stops the machine (strict mode) with the address and PC, and is then
 * identified and added here. Every entry records its provenance:
 *   [ROM]   derived from the ROM image or its bootstrap code
 *   [HYP]   working hypothesis, to be confirmed by tracing / hardware
 */
#include "machine.h"
#include "log.h"

#include <stdlib.h>
#include <string.h>

/* [ROM] Flash: three 8 MB AMD chips at physical 0x00000000, 0x02000000
 * and 0x04000000, the addresses Nokia's firmware files write to (see
 * nokiafw.h); the bootstrap also probes 0x06000000, which has no chip.
 * The Symbian ROM image (linked at 0x50000000) is spread over them: its
 * first 7 MB in the chip at 0, the next 4 MB at 0x02000000 and the rest at
 * 0x04000000; the MMU joins them. The language pack fills the top of the
 * chip at 0x04000000. Wait states are placeholders [CAL]. */
#define FLASH_COST_N 23
#define FLASH_COST_S 8

/* [ROM] RAM: kind-2 region at 0x0A000000, 16 MB, the size of the NEM-4's
 * 128 Mbit SDRAM. The bootstrap probes it with test patterns. */
#define SDRAM_PA 0x0A000000u

/* --- first boot: C: drive -------------------------------------------------
 *
 * [ROM] C: is a Lffs file system in the upper half of the chip at
 * 0x02000000 (flash 0x400000-0x7FFFFF of that chip, medint.pdd). The
 * service files do not fill it, so an installed image has it erased.
 * EStart (0x503EEB40) mounts Lffs on C:; when that fails it asks ENOS for
 * the "AUX start-up reason" and formats C: (0x503EE990) only for 105;
 * for any other value it puts a RAM drive on C:, and Starter then stops
 * because C: is not flash (0x5096D24C). ENOS keeps the reason in its
 * permanent memory (PMM, item 0xD4/3, read at 0x516689D4) and, when the
 * item is missing ("EKIF: AUX startup reason not found from PMM"), uses
 * 100 (0x516689FC: movs r0, #100, after the lookup answered 0x11).
 * [HYP] Stand-in until the PMM area is understood or dumped: while C: is
 * still erased, that default reads 105, so the phone's own code formats
 * C: as a phone does after a service format of its user area. */
#define AUX_START_PC     0x516689FCu /* NEM-4: movs r0, #100 (Thumb) */
#define AUX_START_INSN   0x2064u
#define AUX_START_FORMAT 105u
/* RH-29 retail EStart (0x503E9BCE): cmp r0, #0x69 (Thumb), after the failed
 * Lffs mount and HelperDrv query.  The Handoff's EStart replay shows 0x69
 * selects the phone's own C: format-helper call at 0x503E98A0; forcing this
 * first-boot result is the RH-29 analogue of the NEM-4 AUX-reason stand-in. */
#define AUX_START_INSN_RH29 0x2869u
#define AUX_START_FORMAT_RH29 0x69u
/* EStart's `cmp r0, #0x69` address differs between RH-29 firmware versions
 * (v3.15, v4.00, v4.10, v4.60, v5.00 and prototypes); find the Thumb test
 * `movs r4,#0; ldrsh r0,[r5,r4]; cmp r0,#0x69; beq ...` in the ROM. */
#define CDRIVE_CHIP      1
#define CDRIVE_OFFSET    0x00400000u
#define CDRIVE_SIZE      0x00400000u

static u32 rh29_find_cdrive_format_pc(const NgMachine *m)
{
    size_t i, end = 0x400000u - 8u;
    for (i = 0; i < end; i++) {
        if (m->rom[i] == 0x00 && m->rom[i + 1] == 0x24 &&
            m->rom[i + 2] == 0x28 && m->rom[i + 3] == 0x5f &&
            m->rom[i + 4] == 0x69 && m->rom[i + 5] == 0x28 &&
            (m->rom[i + 7] & 0xF0u) == 0xD0u) {
            return 0x50000000u + (u32)i + 4u;
        }
    }
    return 0;
}

static int aux_start_hook(ArmCpu *c, void *ctx)
{
    (void)ctx;
    if (!(c->cpsr & PSR_T)) {
        return 0;
    }
    c->r[0] = AUX_START_FORMAT;
    c->next_pc = c->pc + 2u;
    ng_log(NG_LOG_INFO, "C: is erased: AUX start-up reason %u, so the phone formats C: [HYP]",
           AUX_START_FORMAT);
    return 1;
}

static int rh29_cdrive_format_hook(ArmCpu *c, void *ctx)
{
    (void)ctx;
    if (!(c->cpsr & PSR_T)) {
        return 0;
    }
    c->r[0] = AUX_START_FORMAT_RH29;
    c->next_pc = c->pc + 2u;
    ng_log(NG_LOG_INFO, "C: is erased: RH-29 HelperDrv result forced to 0x69 at cycle %llu, so the phone formats C: [HYP]",
           (unsigned long long)c->cycles);
    return 1;
}

/* Installs the first-boot C: stand-in when C: is erased and the firmware has
 * the expected instruction there. */
static void cdrive_first_boot(NgMachine *m)
{
    size_t cbase = m->model == NG_MODEL_RH29 ? 0x01000000u : 0x00800000u;
    const u8 *c = m->rom + cbase + CDRIVE_OFFSET;
    const u8 *insn;
    u32 i, pc;
    u16 expected;
    int (*hook)(ArmCpu *, void *);
    for (i = 0; i < CDRIVE_SIZE; i++) {
        if (c[i] != 0xFF) {
            return;
        }
    }
    if (m->model == NG_MODEL_RH29) {
        pc = rh29_find_cdrive_format_pc(m);
        expected = AUX_START_INSN_RH29;
        hook = rh29_cdrive_format_hook;
        insn = pc ? m->rom + (pc - 0x50000000u) : NULL;
        if (!pc) {
            return;
        }
    } else {
        pc = AUX_START_PC;
        expected = AUX_START_INSN;
        insn = m->rom + (AUX_START_PC - 0x51400000u);
        hook = aux_start_hook;
    }
    if (!insn || (u16)(insn[0] | (insn[1] << 8)) != expected) {
        return;
    }
    m->cpu.fw_hook_pc = pc;
    m->cpu.fw_hook = hook;
    m->cpu.fw_hook_ctx = m;
}
#define SDRAM_SIZE   0x01000000u
#define SDRAM_COST_N 13
#define SDRAM_COST_S 13

/* RH-29 has no populated third bank at 0x04000000.  The bootstrap still
 * issues flash command/probe cycles to that chip-select; on hardware they
 * go nowhere.  Model it as an open/erased bank that ignores writes. */
static u32 absent_read(void *ctx, u32 off, int size)
{
    (void)ctx;
    (void)off;
    return size == 4 ? 0xFFFFFFFFu : 0xFFFFu;
}

static void absent_write(void *ctx, u32 off, u32 v, int size)
{
    (void)ctx;
    (void)off;
    (void)v;
    (void)size;
}

/* ENOS's idle wait loop: six reads of the INTC source registers (IRQ banks
 * 0-2 and FIQ banks 0-2, +0x14), ORed together, branching back while all are
 * zero. Both stock RH-29 images have it with the same shape, at different
 * addresses (v4.10 0x514B0858, v4.60 0x514B0868), so find it from its
 * register pattern rather than a fixed address. */
static u32 rh29_find_idle_pc(const NgMachine *m)
{
    static const u8 tail[20] = {
        0x08, 0x40, 0x84, 0xE1, /* orr  r4, r4, r8 */
        0x07, 0x40, 0x84, 0xE1, /* orr  r4, r4, r7 */
        0x06, 0x40, 0x84, 0xE1, /* orr  r4, r4, r6 */
        0x05, 0x40, 0x84, 0xE1, /* orr  r4, r4, r5 */
        0x00, 0x40, 0x94, 0xE1, /* orrs r4, r4, r0 */
    };
    size_t i, end = 0x400000u - sizeof tail;
    for (i = 0; i + 20 < end; i++) {
        if (m->rom[i] == 0x08 && memcmp(m->rom + i, tail, sizeof tail) == 0) {
            /* 0x44 before the ORs: mov r0, #0x80; bl read_thunk; ... */
            size_t head = i - 0x44;
            if (head < 0x400000u - 8) {
                u32 w0, w1;
                memcpy(&w0, m->rom + head, 4);
                memcpy(&w1, m->rom + head + 4, 4);
                if (w0 == 0xE3A00080u && (w1 & 0x0F000000u) == 0x0B000000u) {
                    return 0x51400000u + (u32)head;
                }
            }
        }
    }
    return 0;
}

int ng_machine_init(NgMachine *m, const u8 *flash)
{
    static const char *names[NG_FLASH_CHIPS] = { "flash0", "flash1", "flash2" };
    char err[160];
    int i;
    memset(m, 0, sizeof *m);
    memcpy(m->imei, NG_IMEI_DEFAULT, sizeof m->imei);
    memcpy(m->mmc_cid, ng_cid_default, sizeof m->mmc_cid);
    if (!ng_rom_parse_header(flash, NG_FLASH_CHIP_SIZE, &m->rom_info, err, sizeof err)) {
        ng_log(NG_LOG_ERROR, "flash: %s", err);
        return 0;
    }
    m->model = (int)ng_model_from_flash(flash);
    m->rom = (u8 *)malloc(NG_FLASH_IMAGE_SIZE);
    if (!m->rom) {
        return 0;
    }
    memcpy(m->rom, flash, NG_FLASH_IMAGE_SIZE);

    ng_bus_init(&m->bus);
    m->sdram = (u8 *)calloc(1, SDRAM_SIZE);
    if (!m->sdram) {
        free(m->rom);
        return 0;
    }
    if (m->model == NG_MODEL_RH29) {
        m->flash_count = 2;
        ng_flash_map_model(&m->flash[0], &m->bus, names[0], 0x00000000u,
                           m->rom, 0x01000000u, FLASH_COST_N, FLASH_COST_S,
                           NG_MODEL_RH29, 0);
        ng_flash_map_model(&m->flash[1], &m->bus, names[1], 0x02000000u,
                           m->rom + 0x01000000u, 0x00800000u, FLASH_COST_N, FLASH_COST_S,
                           NG_MODEL_RH29, 1);
        { NgRegion *r = ng_bus_map_io(&m->bus, "flash2-absent", 0x04000000u, 0x00800000u,
                      absent_read, absent_write, NULL, FLASH_COST_N, FLASH_COST_S);
          if (r) r->kind = NG_MEM_FLASH; }
    } else {
        m->flash_count = 3;
        for (i = 0; i < NG_FLASH_CHIPS; i++) {
            ng_flash_map_model(&m->flash[i], &m->bus, names[i], (u32)i * NG_FLASH_CHIP_STRIDE,
                               m->rom + (size_t)i * NG_FLASH_CHIP_SIZE, NG_FLASH_CHIP_SIZE,
                               FLASH_COST_N, FLASH_COST_S, NG_MODEL_NEM4, i);
        }
    }
    { NgRegion *r = ng_bus_map(&m->bus, "sdram", SDRAM_PA, SDRAM_SIZE, m->sdram, 1, SDRAM_COST_N, SDRAM_COST_S);
      if (r) r->kind = NG_MEM_SDRAM; }

    arm_init(&m->cpu, &m->bus);
    ng_asic_init(&m->asic, &m->bus, &m->cpu);
    ng_asic_set_model(&m->asic, m->model == NG_MODEL_RH29);
    if (m->model == NG_MODEL_RH29) {
        m->cpu.idle_pc = rh29_find_idle_pc(m);
        if (m->cpu.idle_pc) {
            ng_log(NG_LOG_DEBUG, "ENOS idle wait loop at %08X", (unsigned)m->cpu.idle_pc);
        }
    }
    for (i = 0; i < m->flash_count; i++) {
        ng_flash_set_clock(&m->flash[i], &m->cpu.cycles, &m->asic.cpu_hz);
    }
    m->asic.lcd_fb = m->framebuffer;
    m->asic.lcd_pixels = NG_LCD_W * NG_LCD_H;
    cdrive_first_boot(m);
    ng_machine_reset(m);
    return 1;
}

void ng_machine_free(NgMachine *m)
{
    int i;
    for (i = 0; i < m->flash_count; i++) {
        ng_flash_free(&m->flash[i]);
    }
    ng_adsp_free(&m->adsp);
    free(m->rom);
    free(m->sdram);
    m->rom = NULL;
    m->sdram = NULL;
}

void ng_machine_reset(NgMachine *m)
{
    int i;
    arm_reset(&m->cpu);
    ng_asic_reset(&m->asic);
    if (m->card && m->card_inserted) {
        ng_mmc_insert(&m->asic.mmc, m->card, m->card_blocks, m->mmc_cid, m->card_read_only);
        ng_mmc_card_registers(&m->asic.mmc, m->card_has_csd ? m->card_csd : NULL, m->card_ocr,
                              m->card_read_only);
        if (m->model == NG_MODEL_RH29) {
            /* GENIO 12 is reset low by ng_asic_reset: slot unpowered. */
            ng_mmc_set_powered(&m->asic.mmc, 0);
        }
    }
    for (i = 0; i < m->flash_count; i++) {
        ng_flash_reset(&m->flash[i]);
    }
    m->cpu_hz = NG_SYSCLK_HZ;
    memset(m->framebuffer, 0, sizeof m->framebuffer);
}

ArmStop ng_machine_run(NgMachine *m, u64 cycles)
{
    /* The CPU runs up to the next timer event at most, then the timers
     * catch up (and may raise an interrupt) before it goes on. */
    u64 end = m->cpu.cycles + cycles;
    ArmStop stop;
    for (;;) {
        u64 next = ng_asic_next_event(&m->asic), now = m->cpu.cycles;
        u64 until = next < end ? next : end;
        stop = arm_run(&m->cpu, until > now ? until - now : 1);
        ng_asic_advance(&m->asic, m->cpu.cycles);
        if (m->asic.power_off) {
            stop = ARM_STOP_POWER_OFF;
            break;
        }
        if (stop == ARM_STOP_RESET) {
            /* [HYP] The phone starts again as from power-on: the reset
             * register reads 0 again, so the bootstrap takes it for one.
             * Flash, SDRAM, the card, the UEM clock and keys are kept. */
            ng_log(NG_LOG_INFO, "the phone restarts");
            ng_machine_reset(m);
            stop = ARM_STOP_BUDGET;
        }
        if (stop != ARM_STOP_BUDGET || m->cpu.cycles >= end) {
            break;
        }
    }
    m->cpu_hz = m->asic.cpu_hz;
    return stop;
}

void ng_machine_card_insert(NgMachine *m)
{
    if (!m->card || !m->card_blocks) {
        m->card_inserted = 0;
        return;
    }
    ng_mmc_insert(&m->asic.mmc, m->card, m->card_blocks, m->mmc_cid, m->card_read_only);
    ng_mmc_card_registers(&m->asic.mmc, m->card_has_csd ? m->card_csd : NULL, m->card_ocr,
                          m->card_read_only);
    if (m->model == NG_MODEL_RH29) {
        /* The slot's VMMC/level shifter follows GENIO 12. A new card is
         * powered only if the phone currently drives the slot on. */
        ng_mmc_set_powered(&m->asic.mmc, (m->asic.genio_latch[0] & 0x1000u) != 0);
    }
    m->card_inserted = 1;
    ng_log(NG_LOG_INFO, "memory card inserted (%u blocks%s, slot power %s)", (unsigned)m->card_blocks,
           m->card_read_only ? ", write-protected" : "",
           m->asic.mmc.powered ? "on" : "off");
}

void ng_machine_card_eject(NgMachine *m)
{
    ng_mmc_remove(&m->asic.mmc);
    m->card_inserted = 0;
    ng_log(NG_LOG_INFO, "memory card ejected");
}

int ng_machine_card_toggle(NgMachine *m)
{
    if (m->card_inserted) {
        ng_machine_card_eject(m);
    } else {
        ng_machine_card_insert(m);
    }
    return m->card_inserted;
}

int ng_machine_audio(NgMachine *m, s16 *out, int max)
{
    ng_tone_run(&m->asic.tone, m->cpu.cycles, m->asic.cpu_hz);
    return ng_tone_take(&m->asic.tone, out, max);
}

void ng_machine_set_keys(NgMachine *m, u32 keys)
{
    u32 changed = m->keys ^ keys;
    int k;
    for (k = 0; k < NG_KEY_COUNT; k++) {
        if (changed & NG_KEY_BIT(k)) {
            ng_log(NG_LOG_TRACE, "key %s %s", ng_key_name((NgKey)k),
                   (keys & NG_KEY_BIT(k)) ? "down" : "up");
        }
    }
    m->keys = keys;
    ng_asic_set_keys(&m->asic, keys);
}

const char *ng_key_name(NgKey k)
{
    static const char *const names[NG_KEY_COUNT] = {
        "up", "down", "left", "right", "select",
        "left softkey", "right softkey", "send", "end", "menu", "C", "edit", "power",
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "#"
    };
    return (unsigned)k < NG_KEY_COUNT ? names[k] : "?";
}
