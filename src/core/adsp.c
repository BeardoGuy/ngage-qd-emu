#include "adsp.h"

#include "log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The version string, UTF-16 big-endian: "ENOS<x>-ADSP<y>-HH<z>" [IMG]. */
static int find_version(const u8 *file, size_t size, char *out, size_t cap)
{
    static const char tag[] = "ENOS";
    size_t i, k, n;
    for (i = 0; i + 2 * (sizeof tag - 1) <= size; i += 2) {
        for (k = 0; k < sizeof tag - 1; k++) {
            if (file[i + 2 * k] != 0 || file[i + 2 * k + 1] != (u8)tag[k]) {
                break;
            }
        }
        if (k < sizeof tag - 1) {
            continue;
        }
        for (n = 0; n + 1 < cap && i + 2 * n + 1 < size; n++) {
            u8 hi = file[i + 2 * n], lo = file[i + 2 * n + 1];
            if (hi != 0 || lo <= 0x20 || lo >= 0x7F) {
                break;
            }
            out[n] = (char)lo;
        }
        out[n] = 0;
        if (strstr(out, "-ADSP")) {
            return 1;
        }
    }
    return 0;
}

int ng_adsp_check(const u8 *file, size_t size, NgAdspInfo *info, char *err, int errlen)
{
    memset(info, 0, sizeof *info);
    if (size == 0 || size > NG_ADSP_FLASH_SIZE) {
        snprintf(err, (size_t)errlen, "%lu bytes do not fit the audio DSP's 16 Mbit flash",
                 (unsigned long)size);
        return 0;
    }
    if (!find_version(file, size, info->version, sizeof info->version)) {
        snprintf(err, (size_t)errlen, "no audio DSP version string (ENOS...-ADSP...) in it");
        return 0;
    }
    return 1;
}

int ng_adsp_load(NgAdsp *d, const u8 *file, size_t size)
{
    ng_adsp_free(d);
    d->flash = (u8 *)malloc(NG_ADSP_FLASH_SIZE);
    if (!d->flash) {
        return 0;
    }
    memset(d->flash, 0xFF, NG_ADSP_FLASH_SIZE);
    memcpy(d->flash, file, size < NG_ADSP_FLASH_SIZE ? size : NG_ADSP_FLASH_SIZE);
    return 1;
}

void ng_adsp_free(NgAdsp *d)
{
    free(d->flash);
    free(d->ram);
    free(d->io);
    d->flash = NULL;
    d->ram = NULL;
    d->io = NULL;
}

static u32 be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

/* ---- I/O space ---- */

static void discovered(NgAdsp *d, u16 port, int write)
{
    NgAdspDiscovery *x = d->discover;
    if (!x->first[port]) {
        x->first[port] = d->cpu.cycles + 1;
    }
    if (write) {
        x->writes[port]++;
    } else {
        x->reads[port]++;
    }
}

/* The peripherals first; with discovery on, a port they do not have, or
 * an access whose effect is not modelled, goes on as plain storage. */
static void io_logged(NgAdsp *d, const char *dir, u16 port, u16 v)
{
    const char *n = c5509_name(port);
    ng_log(NG_LOG_INFO, "adsp %10llu %06X %s %04X %-12s %04X", (unsigned long long)d->cpu.cycles,
           (unsigned)d->cpu.insn_pc, dir, (unsigned)port, n ? n : "?", (unsigned)v);
}

static int io_read(void *ctx, u16 port, u16 *v)
{
    NgAdsp *d = (NgAdsp *)ctx;
    int r = c5509_read(d->io, port, d->cpu.cycles, v, d->cpu.io_why, (int)sizeof d->cpu.io_why);
    if (d->io_log) {
        io_logged(d, "rd", port, *v);
    }
    if (d->discover) {
        discovered(d, port, 0);
        if (r == C5509_NO_REGISTER) {
            *v = d->discover->value[port];
        }
        return 1;
    }
    return r == C5509_OK;
}

static int io_write(void *ctx, u16 port, u16 v)
{
    NgAdsp *d = (NgAdsp *)ctx;
    int r = c5509_write(d->io, port, v, d->cpu.cycles, d->cpu.io_why, (int)sizeof d->cpu.io_why);
    if (d->io_log) {
        io_logged(d, "wr", port, v);
    }
    d->cpu.yield = 1; /* the next peripheral event may have moved */
    if (d->discover) {
        discovered(d, port, 1);
        d->discover->value[port] = v;
        return 1;
    }
    return r == C5509_OK;
}

/* ---- external data space: the flash on CE1 ---- */

/* The flash (ST M28W160BT on the board) is on CE1, byte 0x400000 [SPRS205K
 * Figure 3-1], data word 0x200000. Its commands are the Intel-style ones
 * the image's flash driver names. Modelled: read array (FFh) and read
 * electronic signature (90h): manufacturer 0020h at word 0, device 0090h
 * at word 1, the M28W160BT's entry in the driver's part table (file offset
 * 0x6A8B8) [IMG]; the other signature words are not modelled. */
#define FLASH_MAKER  0x0020u
#define FLASH_DEVICE 0x0090u
#define FLASH_WORD   (C55X_FLASH_BYTE / 2)

static int in_flash(u32 w)
{
    return w >= FLASH_WORD && w - FLASH_WORD < NG_ADSP_FLASH_SIZE / 2;
}

static int ext_read(void *ctx, u32 w, u16 *v)
{
    NgAdsp *d = (NgAdsp *)ctx;
    if (!in_flash(w)) {
        return 0;
    }
    if (d->flash_cmd == 0x90 && (w == FLASH_WORD || w == FLASH_WORD + 1)) {
        *v = (u16)(w == FLASH_WORD ? FLASH_MAKER : FLASH_DEVICE);
        return 1;
    }
    if (d->flash_cmd != 0xFF) {
        snprintf(d->cpu.io_why, sizeof d->cpu.io_why, "flash read in mode %02X not modelled",
                 (unsigned)d->flash_cmd);
        return 0;
    }
    *v = (u16)((d->flash[(w - FLASH_WORD) * 2] << 8) | d->flash[(w - FLASH_WORD) * 2 + 1]);
    return 1;
}

static int ext_write(void *ctx, u32 w, u16 v)
{
    NgAdsp *d = (NgAdsp *)ctx;
    if (!in_flash(w)) {
        return 0;
    }
    if ((v & 0xFF) == 0xFF || (v & 0xFF) == 0x90) {
        d->flash_cmd = v & 0xFF;
        return 1;
    }
    snprintf(d->cpu.io_why, sizeof d->cpu.io_why, "flash command %02X not modelled",
             (unsigned)(v & 0xFF));
    return 0;
}

/* ---- the DMA controller's view of data space ---- */

static int dma_mem_read(void *ctx, u32 w, u16 *v)
{
    return c55x_read(&((NgAdsp *)ctx)->cpu, w, v);
}

static int dma_mem_write(void *ctx, u32 w, u16 v)
{
    return c55x_write(&((NgAdsp *)ctx)->cpu, w, v);
}

int ng_adsp_boot(NgAdsp *d, char *err, int errlen)
{
    u32 at = NG_ADSP_TABLE, vec = 0xFFFFFFFFu;
    if (!d->flash) {
        snprintf(err, (size_t)errlen, "no audio DSP image");
        return 0;
    }
    if (!d->ram) {
        d->ram = (u16 *)malloc(C55X_RAM_WORDS * sizeof *d->ram);
        if (!d->ram) {
            snprintf(err, (size_t)errlen, "out of memory");
            return 0;
        }
    }
    if (!d->io) {
        d->io = (NgC5509 *)malloc(sizeof *d->io);
        if (!d->io) {
            snprintf(err, (size_t)errlen, "out of memory");
            return 0;
        }
    }
    c5509_reset(d->io);
    d->io->mem_read = dma_mem_read;
    d->io->mem_write = dma_mem_write;
    d->io->mem_ctx = d;
    memset(d->ram, 0, C55X_RAM_WORDS * sizeof *d->ram); /* [HYP] RAM reads 0 */
    c55x_init(&d->cpu, d->ram, d->flash, NG_ADSP_FLASH_SIZE);
    d->cpu.io_read = io_read;
    d->cpu.io_write = io_write;
    d->cpu.io_ctx = d;
    d->cpu.ext_read = ext_read;
    d->cpu.ext_write = ext_write;
    d->flash_cmd = 0xFF;
    for (;;) {
        u32 addr, count, k;
        if (at + 8 > NG_ADSP_FLASH_SIZE) {
            snprintf(err, (size_t)errlen, "the load table runs off the flash");
            return 0;
        }
        addr = be32(d->flash + at);
        count = be32(d->flash + at + 4);
        if (addr == 0xFFFFFFFFu) {
            break; /* erased flash ends it */
        }
        if (count > C55X_RAM_WORDS || addr + count > C55X_RAM_WORDS || addr < C55X_MMRS ||
            at + 8 + count * 2 > NG_ADSP_FLASH_SIZE) {
            snprintf(err, (size_t)errlen, "load table block at %X (%X words to %X) is not in RAM",
                     (unsigned)at, (unsigned)count, (unsigned)addr);
            return 0;
        }
        if (vec == 0xFFFFFFFFu) {
            vec = addr * 2; /* the first block: the vector table */
        }
        for (k = 0; k < count; k++) {
            const u8 *p = d->flash + at + 8 + k * 2;
            d->ram[addr + k] = (u16)((p[0] << 8) | p[1]);
        }
        at += 8 + count * 2;
    }
    if (vec == 0xFFFFFFFFu) {
        snprintf(err, (size_t)errlen, "the load table is empty");
        return 0;
    }
    if (!c55x_reset_to(&d->cpu, vec)) {
        snprintf(err, (size_t)errlen, "%s", d->cpu.why);
        return 0;
    }
    return 1;
}

C55xStop ng_adsp_run(NgAdsp *d, u64 budget)
{
    C55x *c = &d->cpu;
    u64 end = c->cycles + budget;
    while (!c->stopped && c->cycles < end) {
        u64 next = c5509_sync(d->io, c->cycles);
        u32 irq = c5509_take_irqs(d->io);
        int k;
        if (d->io->failed) {
            c->stopped = C55X_STOP_UNMODELLED;
            snprintf(c->why, sizeof c->why, "cycle %llu: %s", (unsigned long long)c->cycles,
                     d->io->why);
            break;
        }
        for (k = 0; irq; k++, irq >>= 1) {
            if (irq & 1) {
                c55x_raise(c, k);
            }
        }
        if (next > end - c->cycles) {
            next = end - c->cycles;
        }
        if (c55x_run(c, next ? next : 1) != C55X_STOP_BUDGET) {
            break;
        }
    }
    return c->stopped ? (C55xStop)c->stopped : C55X_STOP_BUDGET;
}
