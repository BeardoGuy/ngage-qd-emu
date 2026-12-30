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
/* --- optional host time sync ------------------------------------------------
 * Ported from project-iterum's native PMM calendar provisioning. The active
 * ENOS PMM catalogue lives in the last 64 KiB of flash chip 0. Its two
 * active date/time payloads (record tag 0xD4F4, subrecords 0 and 1) are
 * Symbian TTime microseconds; the UEM day counter is re-anchored at zero so
 * rtc.dll reads the provisioned calendar plus the host local time of day. */
#define PMM_BASE_RH29   0x00FF0000u
#define PMM_BASE_NEM4   0x007F0000u
#define PMM_SPAN        0x00010000u
#define PMM_SYMBIAN_EPOCH_US 62168256000000000ull /* 1970-01-01 in TTime */

static u16 pmm_rd16(const u8 *p)
{
    return (u16)(p[0] | (p[1] << 8));
}

static u32 pmm_rd32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u64 pmm_rd64(const u8 *p)
{
    return (u64)pmm_rd32(p) | ((u64)pmm_rd32(p + 4) << 32);
}

static void pmm_wr64(u8 *p, u64 v)
{
    u32 i;
    for (i = 0; i < 8; i++) {
        p[i] = (u8)(v >> (i * 8u));
    }
}

static size_t machine_chip0_size(const NgMachine *m)
{
    return m->model == NG_MODEL_RH29 ? 0x01000000u : 0x00800000u;
}

static int machine_cdrive_erased(const NgMachine *m)
{
    size_t base = machine_chip0_size(m) + 0x400000u, i;
    for (i = 0; i < 0x400000u; i++) {
        if (m->rom[base + i] != 0xFFu) {
            return 0;
        }
    }
    return 1;
}

static int machine_pmm_is_blank(const NgMachine *m)
{
    size_t base = machine_chip0_size(m) - PMM_SPAN, i;
    for (i = 0; i < PMM_SPAN; i++) {
        if (m->rom[base + i] != 0xFFu) {
            return 0;
        }
    }
    return 1;
}

static void machine_pmm_provision_fresh(NgMachine *m)
{
    static const u8 active[16] = {
        0xF0, 0xF0, 0xF8, 0xFF, 2, 0, 'P', 'M',
        'M', 'C', 'A', 'T', 1, 0, 0, 0
    };
    static const u8 area[12] = {
        0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 2, 0, 0xFF, 0xFF
    };
    static const u8 spare[16] = {
        0xF0, 0xF0, 0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0
    };
    static const u8 record[14] = {
        0xF4, 0xD4, 3, 0, 0x55, 0xFF, 0xFF, 0xFF, 2, 0, 0x2E, 0, 105, 0
    };
    size_t base = machine_chip0_size(m) - PMM_SPAN;
    unsigned j;
    if (m->model == NG_MODEL_RH29) {
        for (j = 0; j < 8; j++) {
            u8 *at = m->rom + base + (size_t)j * 0x2000u;
            if (j == 0 || j == 6) {
                memcpy(at, active, sizeof active);
                memcpy(at + 16, area, sizeof area);
                if (j == 6) {
                    at[18] = 2;
                }
            } else {
                memcpy(at, spare, sizeof spare);
            }
        }
    } else {
        memcpy(m->rom + base, active, sizeof active);
        memcpy(m->rom + base + 16, area, sizeof area);
        memcpy(m->rom + base + 0x4000u, spare, sizeof spare);
    }
    memcpy(m->rom + base + 0x20u, record, sizeof record);
    ng_log(NG_LOG_INFO, "host time sync: provisioned erased PMM catalogue [HYP]");
}

int ng_machine_sync_host_time(NgMachine *m, int year, int month, int day,
                              int hour, int minute, int second)
{
    static const u8 active[16] = {
        0xF0, 0xF0, 0xF8, 0xFF, 2, 0, 'P', 'M',
        'M', 'C', 'A', 'T', 1, 0, 0, 0
    };
    static const u8 area[12] = {
        0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 2, 0, 0xFF, 0xFF
    };
    static const u8 fresh_record[14] = {
        0xF4, 0xD4, 3, 0, 0x55, 0xFF, 0xFF, 0xFF, 2, 0, 0x2E, 0, 105, 0
    };
    static const int month_days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int i;
    int64_t days = 0;
    u64 tod, time_us;
    size_t chip0, base, step, active_at = 0, chain_end = 0, date_at[2] = { 0, 0 };
    int found_area = 0, fresh, sub;
    u8 *data = m->rom;

    if (year < 1970 || year > 2099 || month < 1 || month > 12 || hour < 0 || hour > 23 ||
        minute < 0 || minute > 59 || second < 0 || second > 59) {
        ng_log(NG_LOG_WARN, "host time sync: local date/time is outside the supported 1970-2099 range");
        return 0;
    }
    {
        int leap = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
        int maxday = month_days[month - 1] + (month == 2 && leap);
        if (day < 1 || day > maxday) {
            ng_log(NG_LOG_WARN, "host time sync: invalid host date");
            return 0;
        }
    }
    for (i = 1970; i < year; i++) {
        days += 365 + (i % 4 == 0 && (i % 100 != 0 || i % 400 == 0));
    }
    for (i = 1; i < month; i++) {
        days += month_days[i - 1] + (i == 2 && (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)));
    }
    days += day - 1;
    tod = (u64)hour * 3600u + (u64)minute * 60u + (u64)second;
    time_us = PMM_SYMBIAN_EPOCH_US + ((u64)days * 86400u + tod) * 1000000u;

    if (!m || !m->rom) {
        return 0;
    }
    chip0 = machine_chip0_size(m);
    base = chip0 - PMM_SPAN;
    step = m->model == NG_MODEL_RH29 ? 0x2000u : 0x4000u;

    if (machine_pmm_is_blank(m)) {
        if (!machine_cdrive_erased(m)) {
            ng_log(NG_LOG_WARN, "host time sync: PMM is blank but C: is not erased; complete a boot first");
            return 0;
        }
        machine_pmm_provision_fresh(m);
    }

    {
        size_t o;
        for (o = base; o < base + PMM_SPAN; o += step) {
            if (!memcmp(data + o, active, sizeof active) &&
                !memcmp(data + o + 16, area, sizeof area)) {
                if (found_area) {
                    ng_log(NG_LOG_WARN, "host time sync: multiple PMM calendar catalogues not recognized");
                    return 0;
                }
                active_at = o;
                found_area = 1;
            }
        }
    }
    if (!found_area) {
        ng_log(NG_LOG_WARN, "host time sync: native PMM calendar catalogue not recognized");
        return 0;
    }

    {
        size_t x = 32;
        while (x + 12 <= step) {
            const u8 *p = data + active_at + x;
            u16 tag = pmm_rd16(p), subrec = pmm_rd16(p + 2);
            u16 len = pmm_rd16(p + 8), next = pmm_rd16(p + 10);
            if (tag == 0xFFFFu) {
                chain_end = x;
                break;
            }
            if ((size_t)next != x + 12u + len || (size_t)next > step) {
                ng_log(NG_LOG_WARN, "host time sync: invalid PMM record chain");
                return 0;
            }
            if (tag == 0xD4F4u && subrec < 2) {
                if (len != 8 || pmm_rd32(p + 4) != 0xFFFFFF55u || date_at[subrec]) {
                    ng_log(NG_LOG_WARN, "host time sync: invalid or duplicate PMM calendar record");
                    return 0;
                }
                date_at[subrec] = active_at + x + 12;
            }
            x = (size_t)next;
        }
    }
    if (!found_area || !chain_end) {
        ng_log(NG_LOG_WARN, "host time sync: PMM calendar record chain not recognized");
        return 0;
    }
    fresh = !date_at[0] && !date_at[1] && machine_cdrive_erased(m) && chain_end == 0x2Eu &&
            !memcmp(data + active_at + 32, fresh_record, sizeof fresh_record);
    if (fresh) {
        size_t k;
        for (k = chain_end; k < step; k++) {
            if (data[active_at + k] != 0xFFu) {
                fresh = 0;
                break;
            }
        }
    }
    if (!fresh && (!date_at[0] || !date_at[1])) {
        ng_log(NG_LOG_WARN, "host time sync: native PMM calendar records missing (complete first boot once with sync off)");
        return 0;
    }
    if (fresh) {
        size_t end = chain_end;
        for (sub = 0; sub < 2; sub++) {
            size_t at = active_at + end;
            u8 *p = data + at;
            p[0] = 0xF4; p[1] = 0xD4; p[2] = (u8)sub; p[3] = 0;
            p[4] = 0x55; p[5] = 0xFF; p[6] = 0xFF; p[7] = 0xFF;
            p[8] = 8; p[9] = 0;
            p[10] = (u8)(end + 20u);
            p[11] = (u8)((end + 20u) >> 8);
            date_at[sub] = at + 12;
            end += 20;
        }
    }
    pmm_wr64(data + date_at[0], time_us);
    pmm_wr64(data + date_at[1], time_us);
    ng_asic_set_rtc_time(&m->asic, tod);
    ng_log(NG_LOG_INFO, "host time sync: %04d-%02d-%02d %02d:%02d:%02d local (PMM calendar + UEM RTC day 0) [HYP]",
           year, month, day, hour, minute, second);
    return 1;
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
