/* N-GAGE-QD-emu: AMD Am29BDS643G command interface.
 *
 * From the Am29BDS643G data sheet (publication 25692 rev. A amendment 2):
 * word addresses below are 16-bit word addresses within the part; the CPU
 * reaches word w at byte offset 2*w.
 *
 *   Reset                F0 to any address
 *   Autoselect           AA to 555, 55 to 2AA, 90 to (bank)555
 *   Set configuration    AA to 555, 55 to 2AA, C0 to (CR)555: the
 *                        register's bits travel on word address lines
 *                        A12-A19 (burst mode, wait states, clock edge)
 *     then reads          (bank)+00  manufacturer   0001
 *                         (bank)+01  device word 1  227E
 *                         (bank)+0E  device word 2  2202
 *                         (bank)+0F  device word 3  2200
 *                         (sector)+02  sector lock  0000 / 0001
 *                         (bank)+03  handshaking word
 *
 * The values above are the Am29BDS643G's. The N-Gage's Am29N643G answers
 * differently: [ROM] the bootstrap (V4.03, code at 0x9B4) reads word 01
 * from the chip at 0x02000000 and picks its memory layout from it:
 * 22D1 -> the table at 0x744 (one 16 MB flash, 8 MB RAM), 257E or 267E ->
 * the table at 0x830 (7 MB + 4 MB + 8 MB of ROM in the chips at 0,
 * 0x02000000 and 0x04000000, 16 MB RAM). Only the second matches the
 * NEM-4 (its firmware files fill exactly those ranges, and it has 16 MB
 * of SDRAM), so word 01 is 257E or 267E.
 * [ROM] A second check (code at 0x5AD8, its ID read copied to on-chip RAM)
 * reads words 01, 0E, 0F and 03 of every chip and accepts, among others,
 * 257E/2502/2500 and 267E/2602/2600, each only with bit 0 of word 03
 * clear; any other answer from the chips at 0 or 0x02000000 halts the
 * phone. [HYP] 257E/2502/2500 and word 03 = 0010; the two candidates
 * differ only in a type number the bootstrap passes on. */
#include "flash.h"
#include "log.h"
#include <stdlib.h>
#include <string.h>

#define FLASH_PART_SIZE 0x00800000u

/* [HYP] Main-array sector erased by a sector-erase (0x30) command. The real
 * Am29N643G has a mix of 4 KB-word and larger sectors; 64 KB covers what the
 * Symbian driver programs after an erase, and only ever touches the writable
 * C: partition, never the ROM image. */
#define FLASH_SECTOR 0x00010000u

/* [DS] Sector erase time, typical (data sheet "Erase and Programming
 * Performance": 0.4 s typical, 5 s maximum, per 32 Kword sector). */
#define FLASH_ERASE_US 400000u
u32 ng_flash_erase_us = FLASH_ERASE_US;

/* [DS] Word programming time, typical ("Erase and Programming
 * Performance": 11.5 us typical, 210 us maximum, excluding the command
 * cycles), in nanoseconds. */
#define FLASH_PROGRAM_NS 11500u

/* [DS] The part has four banks of 16 Mbit (2 MB each, CFI bank region
 * information); an erase makes only its own bank read status, the others
 * still read the array (simultaneous read/write). On the NEM-4 the C:
 * drive fills the two upper banks of the chip at 0x02000000, the ROM code
 * the lower two. */
#define FLASH_BANK 0x00200000u

/* [ROM] Word 03: bit 0 must be clear for this part (see above). */
#define BDS643_WORD3 0x0010u

static u16 id_word(const NgFlash *f, u32 w)
{
    if (f->model == NG_MODEL_RH29) {
        /* RH-29 (N-Gage QD): two Samsung banks.  The handoff records
         * bank 0 as 00EC/22F8 and bank 1 as 00EC/22FA. */
        switch (w & 0xFFu) {
        case 0x00:
            return 0x00EC;
        case 0x01:
            return (u16)(f->chip_index == 1 ? 0x22FA : 0x22F8);
        case 0x02:
            return 0x0000;
        case 0x03:
            return 0x0000;
        case 0x0E:
            return 0xFFFF;
        case 0x0F:
            return 0xFFFF;
        default:
            return 0xFFFF;
        }
    }
    switch (w & 0xFFu) {
    case 0x00:
        return 0x0001;
    case 0x01:
        return 0x257E;
    case 0x02:
        return 0x0000; /* sector unlocked */
    case 0x03:
        return BDS643_WORD3;
    case 0x0E:
        return 0x2502;
    case 0x0F:
        return 0x2500;
    default:
        return 0xFFFF;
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
 * first time the guest programs or erases a word. The overlay lives for
 * the run (the C: drive is not yet saved to disk). */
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

/* Ends the erase once its time is up. */
static void erase_update(NgFlash *f)
{
    if (f->erasing && !f->suspended && f->now && *f->now >= f->erase_end) {
        f->erasing = 0;
    }
}

/* Ends the word program once its time is up. */
static void program_update(NgFlash *f)
{
    if (f->programming && f->now && *f->now >= f->prog_end) {
        f->programming = 0;
    }
}

/* 1 if a read at `off` returns program status: it is in the bank of the
 * word being programmed. */
static int reads_program_status(NgFlash *f, u32 off)
{
    program_update(f);
    return f->programming && (off & ~(FLASH_BANK - 1u)) == (f->prog_off & ~(FLASH_BANK - 1u));
}

/* [DS] Status word read from the programming bank (Table 12): DQ7 is the
 * complement of the datum's DQ7 (Data# polling), DQ6 toggles on every
 * read, DQ5 = 0 (within the time limit), DQ2 does not toggle. Other bits
 * read 0 [HYP]. */
static u16 program_status(NgFlash *f)
{
    f->toggle ^= 0x0040u;
    return (u16)((~f->prog_data & 0x0080u) | (f->toggle & 0x0040u));
}

/* [DS] Status word read from the erasing bank ("Write Operation Status",
 * Table 12): during the erase DQ7 = 0 (complement of the erased data),
 * DQ6 toggles on every read, DQ3 = 1 (the sector erase timer has run out:
 * [HYP] the 50 us window for adding sectors is not modelled), DQ2 toggles
 * when the read is in the erasing sector. In erase suspend, reads in the
 * suspended sector give DQ7 = 1 and DQ2 toggling, DQ6 still. Other bits
 * read 0 [HYP]. */
static u16 erase_status(NgFlash *f, u32 off)
{
    int in_sector = (off & ~(FLASH_SECTOR - 1u)) == f->erase_sector;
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

/* 1 if a read at `off` returns erase status instead of the array. */
static int reads_status(NgFlash *f, u32 off)
{
    erase_update(f);
    if (!f->erasing) {
        return 0;
    }
    if (f->suspended) {
        return (off & ~(FLASH_SECTOR - 1u)) == f->erase_sector;
    }
    return (off & ~(FLASH_BANK - 1u)) == (f->erase_sector & ~(FLASH_BANK - 1u));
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
        /* Intel ready status (bit 7); the array is read-only here, so no
         * program or erase ever fails. [HYP] */
        u32 s = 0x0080u;
        if (size == 4) {
            s |= s << 16;
        }
        return s;
    }
    if (f->autoselect) {
        if (size != 2) {
            ng_bus_unhandled(f->bus, f->name, f->base + off, 0, size, 0);
            return 0;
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

/* Reads that return the array unchanged can bypass flash_read (bus.h).
 * While an erase runs, only sectors outside the bank (or, suspended, the
 * sector) that reads status qualify; 64 KB spans keep that simple. */
static const u8 *flash_direct(void *ctx, u32 off, u32 *avail)
{
    NgFlash *f = (NgFlash *)ctx;
    u32 end = f->size;
    if (f->status || f->autoselect || off >= f->size) {
        return NULL;
    }
    if (f->programming) {
        /* Not past the programming bank: its reads return status. */
        if (reads_program_status(f, off)) {
            return NULL;
        }
        if (f->programming) {
            end = (off & ~(FLASH_BANK - 1u)) + FLASH_BANK;
            end = end > f->size ? f->size : end;
        }
    }
    erase_update(f);
    if (f->erasing) {
        if (reads_status(f, off)) {
            return NULL;
        }
        end = (off & ~(FLASH_SECTOR - 1u)) + FLASH_SECTOR;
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
    /* The part decodes command cycles on the low 11 address lines only, so
     * the unlock words 0x555/0x2AA match regardless of the bank or
     * partition base in the higher bits. [ROM] The bootstrap writes 0x55
     * to word 0x2AA, the Symbian flash driver to word 0xAAA; both are
     * 0x2AA in the low 11 bits, which is how one chip accepts both. */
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
     * the other sectors can be read and programmed. [HYP] Suspend takes
     * effect at once (the data sheet allows up to 20 us). */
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
    /* [DS] Erase Suspend and Erase Resume are ignored when no sector
     * erase is running or suspended. [ROM] The Symbian flash driver can
     * suspend an erase that has just finished (seen at 0x50384D58). */
    if (f->cycle == 0 && (v == 0xB0 || (v == 0x30 && !f->erasing))) {
        return;
    }

    /* Data cycle of a word program (after AA/55/A0): NOR programming only
     * clears bits, so AND the written value into the current contents.
     * Any value is data here, 0x00FF and 0x00F0 included: ENOS's settings
     * store programs 0x00FF and checks it reads back [ROM]. */
    if (f->cycle == 3) {
        f->cycle = 0;
        if (ensure_ram(f) && off + 1 < f->size) {
            u16 cur = (u16)(f->ram[off] | (f->ram[off + 1] << 8));
            cur &= (u16)v;
            f->ram[off] = (u8)cur;
            f->ram[off + 1] = (u8)(cur >> 8);
        }
        /* The word's bank reads status until it is written. */
        if (f->now && f->hz) {
            f->programming = 1;
            f->prog_off = off;
            f->prog_data = (u16)v;
            f->prog_end = *f->now + (u64)*f->hz * FLASH_PROGRAM_NS / 1000000000u;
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

    /* Intel-style lock/status commands the Symbian flash driver also uses
     * on this part. Lock changes are no-ops; the status is always ready. */
    if (f->cycle == 0) {
        if (v == 0x60) {
            f->lock_setup = 1;
            return;
        } /* lock/config setup */
        if (f->lock_setup && (v == 0xD0 || v == 0x01 || v == 0x2F)) {
            f->lock_setup = 0;
            f->status = 1;
            return; /* (un)lock confirm */
        }
        if (v == 0x70) {
            f->status = 1;
            return;
        } /* read status */
        if (v == 0x50) {
            f->status = 0;
            return;
        } /* clear status */
        /* The bootstrap probes each chip with a lone Intel read-ID (0x90)
         * as well; an AMD part ignores it and keeps reading the array. */
        if (v == 0x90) {
            return;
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
            return; /* autoselect (ID) */
        case 0xC0:
            f->cycle = 0;
            f->config = hi;
            return; /* set burst config */
        case 0xA0:
            f->cycle = 3;
            return; /* program: data next */
        case 0x80:
            f->cycle = 4;
            return; /* erase: AA/55/cmd next */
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
            u32 s = off & ~(FLASH_SECTOR - 1u);
            if (s < f->size) {
                memset(f->ram + s, 0xFF,
                       f->size - s < FLASH_SECTOR ? f->size - s : FLASH_SECTOR);
            }
            /* The data is erased at once; the part reads status until the
             * erase time has passed. */
            if (f->now && f->hz) {
                f->erasing = 1;
                f->suspended = 0;
                f->erase_sector = s;
                f->erase_end = *f->now + (u64)*f->hz / 1000000u * ng_flash_erase_us;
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
    f->config = 0;
    f->status = 0;
    f->lock_setup = 0;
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
    NgRegion *r;
    f->bus = bus;
    f->name = name;
    f->base = base;
    f->array = array;
    if (f->ram) {
        free(f->ram);
        f->ram = NULL;
    }
    f->size = size;
    f->model = (int)model;
    f->chip_index = chip_index;
    ng_flash_reset(f);
    r = ng_bus_map_io(bus, name, base, size, flash_read, flash_write, f, cost_n, cost_s);
    if (r) {
        r->kind = NG_MEM_FLASH;
        r->io_direct = flash_direct;
    }
}

void ng_flash_map(NgFlash *f, NgBus *bus, const char *name, u32 base,
                  const u8 *array, u32 size, int cost_n, int cost_s)
{
    ng_flash_map_model(f, bus, name, base, array, size, cost_n, cost_s,
                       NG_MODEL_NEM4, 0);
}
