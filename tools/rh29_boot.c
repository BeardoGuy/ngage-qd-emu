/* Minimal headless boot harness for porting N-GAGE-QD-emu to RH-29.
 *
 * Compiles without SDL: core only.  Usage:
 *   rh29_boot <mcu-file> <ppm-file> [cycles] [--adsp USB] [--log info|warn|error]
 */
#include "adsp.h"
#include "flash.h"
#include "log.h"
#include "machine.h"
#include "nokiafw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void log_sink(NgLogLevel level, const char *msg)
{
    static const char *tag[] = { "error", "warn", "info", "debug", "trace" };
    fprintf(level <= NG_LOG_WARN ? stderr : stdout, "[%s] %s\n", tag[level], msg);
}

static u8 *load_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    long n;
    u8 *b;
    if (!f) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    n = ftell(f);
    if (n < 0) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    b = (u8 *)malloc((size_t)n ? (size_t)n : 1);
    if (!b || (n > 0 && fread(b, 1, (size_t)n, f) != (size_t)n)) {
        fclose(f);
        free(b);
        return NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return b;
}

int main(int argc, char **argv)
{
    const char *mcu_path = NULL, *ppm_path = NULL, *adsp_path = NULL, *shot_path = NULL;
    const char *cdrive_in = NULL, *cdrive_out = NULL;
    u64 cycles = 5000000ull;
    NgLogLevel level = NG_LOG_INFO;
    size_t mcu_size, ppm_size, adsp_size = 0;
    u8 *mcu, *ppm, *image, *adsp_data = NULL;
    NgFwInfo mi, pi;
    NgAdspInfo ai;
    NgRomInfo ri;
    NgMachine *m;
    char err[256];
    int i, seen_flag = 0, fix_gate = 0;
    u64 trace_from = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--adsp") && i + 1 < argc) {
            adsp_path = argv[++i];
        } else if (!strcmp(argv[i], "--shot") && i + 1 < argc) {
            shot_path = argv[++i];
        } else if (!strcmp(argv[i], "--cdrive-in") && i + 1 < argc) {
            cdrive_in = argv[++i];
        } else if (!strcmp(argv[i], "--cdrive-out") && i + 1 < argc) {
            cdrive_out = argv[++i];
        } else if (!strcmp(argv[i], "--log") && i + 1 < argc) {
            const char *l = argv[++i];
            if (!strcmp(l, "warn")) level = NG_LOG_WARN;
            else if (!strcmp(l, "error")) level = NG_LOG_ERROR;
            else if (!strcmp(l, "debug")) level = NG_LOG_DEBUG;
            else if (!strcmp(l, "trace")) level = NG_LOG_TRACE;
            else level = NG_LOG_INFO;
        } else if (!strcmp(argv[i], "--cycles") && i + 1 < argc) {
            cycles = strtoull(argv[++i], NULL, 0);
        } else if (!strcmp(argv[i], "--fixture-md5")) {
            fix_gate = 1;
        } else if (!strcmp(argv[i], "--fast-erase")) {
            ng_flash_erase_us = 100u;
        } else if (!strcmp(argv[i], "--trace-from") && i + 1 < argc) {
            trace_from = strtoull(argv[++i], NULL, 0);
        } else if (!mcu_path) {
            mcu_path = argv[i];
        } else if (!ppm_path) {
            ppm_path = argv[i];
        } else if (!seen_flag) {
            cycles = strtoull(argv[i], NULL, 0);
            seen_flag = 1;
        }
    }
    if (!mcu_path || !ppm_path) {
        fprintf(stderr, "usage: %s <mcu> <ppm> [cycles] [--adsp USB] [--log level] [--fast-erase] [--cdrive-in file] [--cdrive-out file] [--shot file.ppm]\n", argv[0]);
        return 2;
    }
    mcu = load_file(mcu_path, &mcu_size);
    ppm = load_file(ppm_path, &ppm_size);
    if (!mcu || !ppm) {
        fprintf(stderr, "cannot read firmware files\n");
        return 2;
    }
    if (!ng_fw_check(mcu, mcu_size, &mi, err, (int)sizeof err)) {
        fprintf(stderr, "%s: %s\n", mcu_path, err);
        return 2;
    }
    if (!ng_fw_check(ppm, ppm_size, &pi, err, (int)sizeof err)) {
        fprintf(stderr, "%s: %s\n", ppm_path, err);
        return 2;
    }
    if (mi.model != pi.model || mi.is_mcu == pi.is_mcu) {
        fprintf(stderr, "firmware files do not form one model pair (MCU model %d is_mcu %d, pack model %d is_mcu %d)\n",
                mi.model, mi.is_mcu, pi.model, pi.is_mcu);
        return 2;
    }
    image = (u8 *)malloc(NG_FLASH_IMAGE_SIZE);
    if (!image) {
        return 2;
    }
    memset(image, 0xFF, NG_FLASH_IMAGE_SIZE);
    ng_fw_apply_model(mcu, mcu_size, image, (NgModel)mi.model);
    ng_fw_apply_model(ppm, ppm_size, image, (NgModel)pi.model);
    if (ng_fw_decode(image, err, (int)sizeof err) < 0) {
        fprintf(stderr, "decode: %s\n", err);
        return 2;
    }
    if (fix_gate) {
        u8 digest[16];
        if (!ng_rh29_fix_mcu_digest(image, digest)) {
            fprintf(stderr, "could not compute RH-29 supplied-view MCU MD5 fixture\n");
            return 2;
        }
        printf("[rh29 fixture] MCU descriptor patched to supplied-view MD5 ");
        for (i = 0; i < 16; i++) printf("%02x", digest[i]);
        printf("\n");
    }
    if (cdrive_in) {
        FILE *cf = fopen(cdrive_in, "rb");
        size_t cbase = mi.model == NG_MODEL_RH29 ? 0x01400000u : 0x00C00000u;
        if (!cf || fread(image + cbase, 1, 0x00400000u, cf) != 0x00400000u) {
            fprintf(stderr, "cannot read C: image %s (need 4 MiB)\n", cdrive_in);
            return 2;
        }
        fclose(cf);
        printf("[c:] loaded formatted C: image from %s\n", cdrive_in);
    }
    if (!ng_rom_parse_header(image, NG_FLASH_IMAGE_SIZE, &ri, err, (int)sizeof err)) {
        fprintf(stderr, "ROM header: %s\n", err);
        return 2;
    }
    printf("model=%s mcu=%s(%lu blocks, type20=%lu) ppm=%s(%lu blocks)\n",
           mi.model == NG_MODEL_RH29 ? "RH29" : "NEM4",
           mi.name, (unsigned long)mi.blocks, (unsigned long)mi.type20,
           pi.name, (unsigned long)pi.blocks);
    printf("rom base=%08X size=%08X root=%08X primary=%08X secondary=%08X checksum=%08X\n",
           (unsigned)ri.rom_base, (unsigned)ri.rom_size, (unsigned)ri.root_dir,
           (unsigned)ri.primary, (unsigned)ri.secondary, (unsigned)ri.checksum);
    ng_log_set_sink(log_sink);
    ng_log_set_level(level);
    m = (NgMachine *)calloc(1, sizeof *m);
    if (!m || !ng_machine_init(m, image)) {
        fprintf(stderr, "machine init failed\n");
        return 1;
    }
    if (adsp_path) {
        adsp_data = load_file(adsp_path, &adsp_size);
        if (adsp_data && ng_adsp_check(adsp_data, adsp_size, &ai, err, (int)sizeof err)) {
            ng_adsp_load(&m->adsp, adsp_data, adsp_size);
        }
    }
    if (trace_from) {
        m->cpu.trace = 1;
        m->cpu.trace_from = trace_from;
        ng_log_set_level(NG_LOG_TRACE);
    }
    {
        u64 left = cycles;
        ArmStop s = ARM_STOP_NONE;
        while (left) {
            u64 slice = left < 1000000ull ? left : 1000000ull;
            u64 before = m->cpu.cycles, done;
            s = ng_machine_run(m, slice);
            done = m->cpu.cycles - before;
            if (s != ARM_STOP_BUDGET) {
                break;
            }
            left = done >= left ? 0 : left - done;
        }
        printf("[emu] stop=%d cycles=%llu pc=%08X sp=%08X lr=%08X cpsr=%08X\n",
               (int)s, (unsigned long long)m->cpu.cycles, (unsigned)m->cpu.pc,
               (unsigned)m->cpu.r[13], (unsigned)m->cpu.r[14], (unsigned)m->cpu.cpsr);
        arm_dump(&m->cpu);
        {
            static const u32 vas[] = {0x50009000u, 0x5000A000u, 0x5009E4C4u, 0x5031B000u,
                                      0x50F00000u, 0x51165000u, 0x51230000u, 0x51300000u,
                                      0x51400000u, 0x5149E4C4u, 0x58000000u, 0x0C150000u};
            int k;
            for (k = 0; k < (int)(sizeof vas / sizeof vas[0]); k++) {
                u32 pa = 0; u8 cb = 0;
                u32 fsr = cp15_translate(&m->cpu, vas[k], 0, 0, &pa, &cb);
                printf("[map] va=%08X fsr=%08X pa=%08X cb=%u\n",
                       (unsigned)vas[k], (unsigned)fsr, (unsigned)pa, (unsigned)cb);
            }
        }
        {
            int fi;
            for (fi = 0; fi < m->flash_count; fi++) {
                NgFlash *f = &m->flash[fi];
                unsigned written = 0;
                u32 k;
                if (f->ram) {
                    for (k = 0; k < f->size; k++) {
                        if (f->ram[k] != 0xFF) written++;
                    }
                }
                printf("[flash%d] overlay=%d nonff=%u erasing=%d erase_end=%llu", fi, f->ram != NULL, written,
                       f->erasing, (unsigned long long)f->erase_end);
                if (fi == 1 && f->ram) {
                    unsigned cdrive = 0;
                    for (k = 0x400000; k < f->size; k++) {
                        if (f->ram[k] != 0xFF) cdrive++;
                    }
                    printf(" cdrive_nonff=%u", cdrive);
                }
                printf("\n");
            }
        }
        if (cdrive_out && m->flash_count > 1) {
            NgFlash *f = &m->flash[1];
            const u8 *src = f->ram ? f->ram : f->array;
            FILE *cf = fopen(cdrive_out, "wb");
            if (cf && src && f->size >= 0x00800000u) {
                fwrite(src + 0x00400000u, 1, 0x00400000u, cf);
                fclose(cf);
                printf("[c:] saved C: image to %s\n", cdrive_out);
            }
        }
        {
            unsigned nonblack = 0, distinct = 0;
            u8 seen[4096] = {0};
            int p;
            for (p = 0; p < NG_LCD_W * NG_LCD_H; p++) {
                u16 v = m->framebuffer[p] & 0x0FFFu;
                if (v) nonblack++;
                if (!seen[v]) { seen[v] = 1; distinct++; }
            }
            printf("[lcd] nonblack=%u distinct=%u\n", nonblack, distinct);
            if (shot_path) {
                FILE *sf = fopen(shot_path, "wb");
                if (sf) {
                    fprintf(sf, "P6\n%d %d\n255\n", NG_LCD_W, NG_LCD_H);
                    for (p = 0; p < NG_LCD_W * NG_LCD_H; p++) {
                        u16 v = m->framebuffer[p] & 0x0FFFu;
                        u8 rgb[3];
                        rgb[0] = (u8)(((v >> 8) & 0xF) * 17);
                        rgb[1] = (u8)(((v >> 4) & 0xF) * 17);
                        rgb[2] = (u8)((v & 0xF) * 17);
                        fwrite(rgb, 1, 3, sf);
                    }
                    fclose(sf);
                }
            }
        }
    }
    (void)adsp_data;
    return 0;
}
