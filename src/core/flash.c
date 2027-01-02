/* N-GAGE-QD-emu: AMD Am29BDS643G / Samsung K8S2815ET command interface.
 *
 * Command cycles follow the AMD Am29BDS643G data sheet (publication 25692
 * rev. A amendment 2): word addresses below are 16-bit word addresses within
 * the part; the CPU reaches word w at byte offset 2*w.
 *
 *   Reset                F0 to any address
 *   Autoselect           AA 555, 55 2AA, 90 (bank)555
 *   Set configuration    AA 555, 55 2AA, C0 (CR)555
 *     then reads          (bank)+00 manufacturer, +01 device 1, +0E device 2,
 *                         +0F device 3, (sector)+02 sector lock, +03 word 03
 *
 * The NEM-4's Am29N643G answers 0001/257E/2502/2500/0040 [DEV]; the RH-29's
 * Samsung parts answer 00EC and 22F8/22FA [ROM][DEV], with 8 KB boot sectors
 * in their top 64 KB, 16 banks per chip and every sector protected at power
 * on (K8S2815ET(B)C data sheet).  The unlock sequence is two writes of 0x60
 * followed by 0x60 to the sector with A6 (byte offset 0x80) high to open it
 * and low to protect it again. */
#include "flash.h"
#include "log.h"
#include <stdlib.h>
#include <string.h>

/* The NEM-4's part, for a flash mapped without a description of its own. */
static const NgFlashPartInfo part_64mbit = {
    "flash", 0, 0x00800000u, 0, 0x00200000u, 0x00004000u,
    400000u, 400000u, 5000000u, 46, 67, 0,
    { 0x0001, 0x257E, 0x2502, 0x2500, 0x0040 }
};

/* [DS] Sector erase time, typical; 0 = each part's own value. */
u32 ng_flash_erase_us = 0;

/* [DS] Word programming time, typical (11.5 us, same for both families). */
#define FLASH_PROGRAM_NS 11500u
/* [DS] How long a protected sector gives status before reading as before. */
#define FLASH_LOCKED_PROGRAM_NS 1000u
#define FLASH_LOCKED_ERASE_US   100u

static u32 bank_of(const NgFlash *f, u32 off) { return off & ~(f->part->bank - 1u); }

/* The size of the sector holding `off`: 64 KB, or the boot sector size in
 * the top 64 KB. */
static u32 sector_size(const NgFlash *f, u32 off)
{
    return off >= f->part->size - 0x00010000u ? f->part->boot : 0x00010000u;
}

static u32 sector_base(const NgFlash *f, u32 off)
{
    return off & ~(sector_size(f, off) - 1u);
}

static u32 sector_index(const NgFlash *f, u32 off)
{
    const u32 top = f->part->size - 0x00010000u;
    return off < top ? off / 0x00010000u : top / 0x00010000u + (off - top) / f->part->boot;
}

/* 0 = normal, 1 = protected/locked. */
static int sector_locked(const NgFlash *f, u32 off)
{
    const u32 n = sector_index(f, off);
    if (!f->part->protects || n >= NG_FLASH_SECTOR_MAX) {
        return 0;
    }
    return !(f->open[n / 8] >> (n % 8) & 1);
}

static void sector_open(NgFlash *f, u32 off, int open)
{
    const u32 n = sector_index(f, off);
    if (n < NG_FLASH_SECTOR_MAX) {
        if (open) {
            f->open[n / 8] |= (u8)(1u << (n % 8));
        } else {
            f->open[n / 8] &= (u8)~(1u << (n % 8));
        }
    }
}

/* The live contents: the writable overlay once anything has been
 * programmed or erased, otherwise the read-only initial image. */
static const u8 *contents(NgFlash *f) { return f->ram ? f->ram : f->array; }

static u16 array_word(NgFlash *f, u32 off)
{
    const u8 *a = contents(f);
    if (off + 1 < f->size) {
        return (u16)(a[off] | (a[off + 1] << 8));
    }
    return 0xFFFF;
}

/* Make the part writable: copy the initial image into a RAM overlay the
 * first time the guest programs or erases a word. */
static int ensure_ram(NgFlash *f)
{
    if (f->ram) {
        return 1;
    }
    f->ram = (u8 *)malloc(f->size);
    if (!f->ram) {
        ng_log(NG_LOG_WARN, "%s: out of memory for writable overlay", f->name);
        return 0;
    }
    if (f->array) {
        memcpy(f->ram, f->array, f->size);
    } else {
        memset(f->ram, 0xFF, f->size);
    }
    return 1;
}

static void erase_update(NgFlash *f)
{
    if (f->erasing && !f->suspended && f->now && *f->now >= f->erase_end) {
        f->erasing = 0;
        ng_bus_changed(f->bus);
    }
}

static void program_update(NgFlash *f)
{
    if (f->programming && f->now && *f->now >= f->prog_end) {
        f->programming = 0;
        ng_bus_changed(f->bus);
    }
}

static int reads_id(const NgFlash *f, u32 off)
{
    return f->autoselect && bank_of(f, off) == f->id_bank;
}

static u16 id_word(const NgFlash *f, u32 w)
{
    switch (w & 0xFFu) {
    case 0x00:
        return f->part->id[0];
    case 0x01:
        return f->part->id[1];
    case 0x02:
        return 0x0000; /* sector unlocked */
    case 0x03:
        return f->part->id[4];
    case 0x0E:
        return f->part->id[2];
    case 0x0F:
        return f->part->id[3];
    default:
        return 0xFFFF;
    }
}

static int reads_program_status(NgFlash *f, u32 off)
{
    program_update(f);
    return f->programming && bank_of(f, off) == bank_of(f, f->prog_off);
}

/* [DS] Status word from the programming bank: DQ7 complement of datum's DQ7,
 * DQ6 toggles per read, DQ5 0, DQ2 still. */
static u16 program_status(NgFlash *f)
{
    f->toggle ^= 0x0040u;
    return (u16)((~f->prog_data & 0x0080u) | (f->toggle & 0x0040u));
}

/* [DS] Status word from the erasing bank (or suspended sector). */
static u16 erase_status(NgFlash *f, u32 off)
{
    int in_sector = sector_base(f, off) == f->erase_sector;
    u16 s;
    if (f->suspended) {
        if (in_sector) {
            f->toggle ^= 0x0004u;
        }
        return (u16)(0x0080u | (f->toggle & 0x0044u));
    }
    f->toggle ^= in_sector ? 0x0044u : 0x0040u;
    s = (u16)(0x0008u | (f->toggle & 0x0040u));
    if (in_sector) {
        s |= (u16)(f->toggle & 0x0004u);
    }
    return s;
}

static int reads_status(NgFlash *f, u32 off)
{
    erase_update(f);
    if (!f->erasing) {
        return 0;
    }
    if (f->suspended) {
        return sector_base(f, off) == f->erase_sector;
    }
    return bank_of(f, off) == bank_of(f, f->erase_sector);
}

static u32 flash_read(void *ctx, u32 off, int size)
{
    NgFlash *f = (NgFlash *)ctx;
    u32 lo, hi;
    if (reads_program_status(f, off)) {
        lo = program_status(f);
        if (size == 1) {
            return (off & 1) ? lo >> 8 : lo & 0xFF;
        }
        if (size == 2) {
            return lo;
        }
        return lo | ((u32)program_status(f) << 16);
    }
    if (reads_status(f, off)) {
        lo = erase_status(f, off);
        if (size == 1) {
            return (off & 1) ? lo >> 8 : lo & 0xFF;
        }
        if (size == 2) {
            return lo;
        }
        hi = erase_status(f, off + 2);
        return lo | (hi << 16);
    }
    if (f->status) {
        /* Intel ready status (bit 7). [HYP] */
        u32 s = 0x0080u;
        if (size == 4) {
            s |= s << 16;
        }
        return s;
    }
    if (reads_id(f, off)) {
        if (size == 4) {
            /* [DEV] a line fill gets word 00 repeated. */
            return (u32)id_word(f, 0) * 0x00010001u;
        }
        if (size != 2) {
            ng_bus_unhandled(f->bus, f->name, f->base + off, 0, size, 0);
            return 0;
        }
        if (((off >> 1) & 0xFFu) == 2u && sector_locked(f, off)) {
            return 0x0001; /* [DS] sector lock verify */
        }
        return id_word(f, off >> 1);
    }
    lo = array_word(f, off & ~1u);
    if (size == 1) {
        return (off & 1) ? lo >> 8 : lo & 0xFF;
    }
    if (size == 2) {
        return lo;
    }
    hi = array_word(f, off + 2);
    return lo | (hi << 16);
}

/* Reads that return the array unchanged can bypass flash_read. */
static const u8 *flash_direct(void *ctx, u32 off, u32 *avail)
{
    NgFlash *f = (NgFlash *)ctx;
    u32 end = f->size;
    if (f->status || reads_id(f, off) || off >= f->size) {
        return NULL;
    }
    if (f->autoselect) {
        end = bank_of(f, off) + f->part->bank;
        end = end > f->size ? f->size : end;
    }
    if (f->programming) {
        if (reads_program_status(f, off)) {
            return NULL;
        }
        if (f->programming) {
            end = bank_of(f, off) + f->part->bank;
            end = end > f->size ? f->size : end;
        }
    }
    erase_update(f);
    if (f->erasing) {
        if (reads_status(f, off)) {
            return NULL;
        }
        end = sector_base(f, off) + sector_size(f, off);
        if (end > f->size) {
            end = f->size;
        }
    }
    *avail = end - off;
    return contents(f) + off;
}

static void flash_write(void *ctx, u32 off, u32 v, int size)
{
    NgFlash *f = (NgFlash *)ctx;
    /* Any command may change what reads return (flash_direct). */
    ng_bus_changed(f->bus);
    /* The part decodes command cycles on the low 11 address lines only. */
    u32 w = (off >> 1) & 0x7FFu;
    u32 hi = (off >> 13) & 0xFFu; /* config value on word lines A12-A19 */
    v &= 0xFFFF;
    if (size != 2) {
        ng_bus_unhandled(f->bus, f->name, f->base + off, 1, size, v);
        return;
    }

    /* [DS] Commands written during the Embedded Program algorithm are
     * ignored. */
    if (f->programming) {
        program_update(f);
        if (f->programming) {
            return;
        }
    }

    /* [DS] While a sector erase runs the part takes only Erase Suspend
     * (0xB0); while it is suspended, Erase Resume (0x30) continues it and
     * the other sectors can be read and programmed. */
    erase_update(f);
    if (f->erasing && !f->suspended) {
        if (v == 0xB0) {
            f->suspended = 1;
            f->erase_left = f->erase_end > *f->now ? f->erase_end - *f->now : 0;
        }
        return;
    }
    if (f->erasing && f->suspended && f->cycle == 0 && v == 0x30) {
        f->suspended = 0;
        f->erase_end = *f->now + f->erase_left;
        return;
    }
    if (f->cycle == 0 && (v == 0xB0 || (v == 0x30 && !f->erasing))) {
        return;
    }

    /* Data cycle of a word program (after AA/55/A0). */
    if (f->cycle == 3) {
        const int locked = sector_locked(f, off);
        u32 ns = FLASH_PROGRAM_NS;
        f->cycle = 0;
        if (locked) {
            ns = FLASH_LOCKED_PROGRAM_NS;
        } else if (ensure_ram(f) && off + 1 < f->size) {
            u16 cur = (u16)(f->ram[off] | (f->ram[off + 1] << 8));
            cur &= (u16)v;
            f->ram[off] = (u8)cur;
            f->ram[off + 1] = (u8)(cur >> 8);
        }
        if (f->now && f->hz) {
            f->programming = 1;
            f->prog_off = off;
            f->prog_data = (u16)v;
            f->prog_end = *f->now + (u64)*f->hz * ns / 1000000000u;
        }
        return;
    }

    /* Reset to read-array (AMD 0xF0, Intel 0xFF) from any other state. */
    if (v == 0xF0 || v == 0xFF) {
        f->cycle = 0;
        f->autoselect = 0;
        f->status = 0;
        f->lock_setup = 0;
        return;
    }

    /* Intel-style commands the Symbian flash driver also uses on this
     * part.  On the RH-29's Samsung parts, 0x60 is the block-protection
     * sequence: two setup writes, then 0x60 to the sector with A6 high to
     * open it or low to protect it again. */
    if (f->cycle == 0) {
        if (v == 0x60) {
            if (++f->lock_setup >= 3 && f->part->protects) {
                sector_open(f, off, (off & 0x80u) != 0);
            }
            return;
        }
        if (f->lock_setup && (v == 0xD0 || v == 0x01 || v == 0x2F)) {
            f->lock_setup = 0;
            f->status = 1;
            return;
        }
        if (v == 0x70) {
            f->status = 1;
            return;
        }
        if (v == 0x50) {
            f->status = 0;
            return;
        }
        if (v == 0x90) {
            return;
        }
        /* A non-0x60 command ends a partial protection setup. */
        if (f->lock_setup) {
            f->lock_setup = 0;
        }
    }

    /* AMD unlock, then a command in the third cycle. */
    if (f->cycle == 0 && w == 0x555 && v == 0xAA) {
        f->cycle = 1;
        return;
    }
    if (f->cycle == 1 && w == 0x2AA && v == 0x55) {
        f->cycle = 2;
        return;
    }
    if (f->cycle == 2 && w == 0x555) {
        switch (v) {
        case 0x90:
            f->cycle = 0;
            f->autoselect = 1;
            f->id_bank = bank_of(f, off);
            return;
        case 0xC0:
            f->cycle = 0;
            f->config = hi;
            return;
        case 0xA0:
            f->cycle = 3;
            return;
        case 0x80:
            f->cycle = 4;
            return;
        default:
            break;
        }
    }
    /* Erase: AA 55 80  AA 55  (10 chip | 30 sector). */
    if (f->cycle == 4 && w == 0x555 && v == 0xAA) {
        f->cycle = 5;
        return;
    }
    if (f->cycle == 5 && w == 0x2AA && v == 0x55) {
        f->cycle = 6;
        return;
    }
    if (f->cycle == 6) {
        f->cycle = 0;
        if (!ensure_ram(f)) {
            return;
        }
        if (v == 0x10) { /* chip erase */
            memset(f->ram, 0xFF, f->size);
        } else if (v == 0x30) { /* sector erase */
            const int locked = sector_locked(f, off);
            u32 s = sector_base(f, off), n = sector_size(f, off);
            u32 typical = n == 0x00010000u ? f->part->erase_us : f->part->boot_us;
            u32 us;
            if (ng_flash_erase_us) {
                typical = n == 0x00010000u ? ng_flash_erase_us : ng_flash_erase_us / 4u;
            }
            us = locked ? FLASH_LOCKED_ERASE_US : typical;
            if (s < f->size && !locked) {
                memset(f->ram + s, 0xFF, f->size - s < n ? f->size - s : n);
            }
            if (f->now && f->hz) {
                f->erasing = 1;
                f->suspended = 0;
                f->erase_sector = s;
                f->erase_end = *f->now + (u64)*f->hz / 1000000u * us;
            }
        }
        return;
    }

    ng_bus_unhandled(f->bus, f->name, f->base + off, 1, size, v);
    f->cycle = 0;
}

void ng_flash_reset(NgFlash *f)
{
    if (f->bus) {
        ng_bus_changed(f->bus);
    }
    f->cycle = 0;
    f->autoselect = 0;
    f->id_bank = 0;
    f->config = 0;
    f->status = 0;
    f->lock_setup = 0;
    memset(f->open, 0, sizeof f->open);
    f->erasing = 0;
    f->suspended = 0;
    f->programming = 0;
}

void ng_flash_set_clock(NgFlash *f, const u64 *cycles, const u32 *hz)
{
    f->now = cycles;
    f->hz = hz;
}

void ng_flash_free(NgFlash *f)
{
    if (f->bus) {
        ng_bus_changed(f->bus);
    }
    if (f->ram) {
        free(f->ram);
        f->ram = NULL;
    }
}

void ng_flash_map_model(NgFlash *f, NgBus *bus, const char *name, u32 base,
                        const u8 *array, u32 size, int cost_n, int cost_s,
                        NgModel model, int chip_index)
{
    const NgModelHw *hw = ng_model_hw(model);
    NgRegion *r;
    const NgFlashPartInfo *part = chip_index >= 0 && chip_index < hw->chips
                                      ? &hw->chip[chip_index]
                                      : &part_64mbit;
    f->bus = bus;
    f->name = name;
    f->base = base;
    f->array = array;
    if (f->ram) {
        free(f->ram);
        f->ram = NULL;
    }
    f->size = size > part->size ? part->size : size;
    f->part = part;
    f->model = (int)model;
    f->chip_index = chip_index;
    ng_flash_reset(f);
    r = ng_bus_map_io(bus, name, base, part->size, flash_read, flash_write, f, cost_n, cost_s);
    if (r) {
        r->kind = NG_MEM_FLASH;
        r->io_direct = flash_direct;
        r->fill = part->fill;
        r->ifill = part->ifill;
    }
}

void ng_flash_map(NgFlash *f, NgBus *bus, const char *name, u32 base,
                  const u8 *array, u32 size, int cost_n, int cost_s)
{
    f->part = &part_64mbit;
    ng_flash_map_model(f, bus, name, base, array, size, cost_n, cost_s,
                       NG_MODEL_NEM4, 0);
}
