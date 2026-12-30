/* N-GAGE-QD-emu: Nokia service firmware files (see nokiafw.h). */
#include "nokiafw.h"
#include "ng_md5.h"

#include <stdio.h>
#include <string.h>

static u32 be(const u8 *p, int n)
{
    u32 v = 0;
    while (n--) {
        v = (v << 8) | *p++;
    }
    return v;
}

static u8 sum8(const u8 *p, size_t n)
{
    u8 s = 0;
    while (n--) {
        s = (u8)(s + *p++);
    }
    return s;
}

long ng_flash_image_offset_model(u32 pa, NgModel model)
{
    if (model == NG_MODEL_RH29) {
        /* 16 MiB chip at PA 0, 8 MiB chip at PA 0x02000000. */
        if (pa < 0x01000000u) {
            return (long)pa;
        }
        if (pa >= 0x02000000u && pa < 0x02800000u) {
            return (long)(0x01000000u + (pa - 0x02000000u));
        }
        return -1;
    }
    {
        u32 chip = pa / NG_FLASH_CHIP_STRIDE, off = pa % NG_FLASH_CHIP_STRIDE;
        if (chip >= NG_FLASH_CHIPS || off >= NG_FLASH_CHIP_SIZE) {
            return -1;
        }
        return (long)(chip * NG_FLASH_CHIP_SIZE + off);
    }
}

long ng_flash_image_offset(u32 pa)
{
    return ng_flash_image_offset_model(pa, NG_MODEL_NEM4);
}

NgModel ng_model_from_flash(const u8 *image)
{
    /* The PPM header is at physical 0x00473000 on NEM-4 and 0x00233000 on
     * RH-29; its +0x0C field is the virtual base 0x51230000 in both. */
    if (image[0x1730000u + 0x0cu] == 0x00 && image[0x1730000u + 0x0du] == 0x00 &&
        image[0x1730000u + 0x0eu] == 0x23 && image[0x1730000u + 0x0fu] == 0x51) {
        return NG_MODEL_NEM4;
    }
    if (image[0x1330000u + 0x0cu] == 0x00 && image[0x1330000u + 0x0du] == 0x00 &&
        image[0x1330000u + 0x0eu] == 0x23 && image[0x1330000u + 0x0fu] == 0x51) {
        return NG_MODEL_RH29;
    }
    /* Combined images and dumps without a separate PPM header still
     * identify the model in the ROM header's key id. */
    if (image[0x17Cu] == 0xC4 && image[0x17Eu] == 0x00 && image[0x17Fu] == 0x00) {
        if (image[0x17Du] == 0x11) {
            return NG_MODEL_RH29;
        }
        if (image[0x17Du] == 0x0B) {
            return NG_MODEL_NEM4;
        }
    }
    return NG_MODEL_NEM4;
}

/* Quick structural scan used only to choose the physical flash geometry
 * before the full validating walk.  RH-29 is identified by its 0x20/0x21
 * records or by a block above the 8 MiB NEM-4 low bank. */
NgModel ng_fw_detect_model(const u8 *f, size_t size)
{
    size_t p, end;
    u32 count, i;
    NgModel model = NG_MODEL_NEM4;
    if (size < 9 || f[0] != 0xA2) {
        return model;
    }
    end = 5 + (size_t)be(f + 1, 4);
    if (end > size) {
        return model;
    }
    count = be(f + 5, 4);
    for (p = 9, i = 0; i < count; i++) {
        if (p + 2 > end || p + 2 + (size_t)f[p + 1] > end) {
            return model;
        }
        p += 2 + (size_t)f[p + 1];
    }
    while (p < size) {
        if (f[p] == 0x14) {
            u32 pa;
            if (p + 10 > size) {
                break;
            }
            pa = be(f + p + 1, 4);
            if (pa >= 0x00800000u && pa < 0x01000000u) {
                model = NG_MODEL_RH29;
            }
            p += 10 + (size_t)be(f + p + 6, 3);
        } else if (f[p] == 0x25) {
            u32 total, got = 0;
            if (p + 15 > size) {
                break;
            }
            total = be(f + p + 6, 4);
            p += 15;
            while (got < total && p + 6 <= size && f[p] == 0x20) {
                u32 len = be(f + p + 1, 4);
                p += 6 + (size_t)len;
                got += len;
            }
        } else if (f[p] == 0x20) {
            if (p + 6 > size) {
                break;
            }
            p += 6 + (size_t)be(f + p + 1, 4);
            model = NG_MODEL_RH29;
        } else if (f[p] == 0x21) {
            p += 6;
            model = NG_MODEL_RH29;
        } else {
            break;
        }
    }
    return model;
}

/* Walks the file; with image set, writes the data blocks into it. */
static int walk(const u8 *f, size_t size, NgFwInfo *info, u8 *image,
                NgModel model, char *err, int errlen)
{
    size_t p, end;
    u32 i, count;
    memset(info, 0, sizeof *info);
    info->model = (int)model;
    if (size < 9 || f[0] != 0xA2) {
        snprintf(err, (size_t)errlen, "not a Nokia firmware file (it does not start with A2)");
        return 0;
    }
    end = 5 + (size_t)be(f + 1, 4);
    if (end > size) {
        goto truncated;
    }
    count = be(f + 5, 4);
    for (p = 9, i = 0; i < count; i++) {
        u8 len;
        if (p + 2 > end) {
            goto truncated;
        }
        len = f[p + 1];
        if (p + 2 + len > end) {
            goto truncated;
        }
        if (f[p] == 0xC3) {
            size_t n = len < sizeof info->name ? len : sizeof info->name - 1;
            memcpy(info->name, f + p + 2, n);
            info->name[n] = 0;
        }
        p += 2 + (size_t)len;
    }
    if (p != end) {
        snprintf(err, (size_t)errlen, "the header's fields do not fill the header");
        return 0;
    }
    while (p < size) {
        if (f[p] == 0x25) {
            u32 total, got = 0;
            if (p + 15 > size) {
                goto truncated;
            }
            total = be(f + p + 6, 4);
            p += 15;
            while (got < total) {
                u32 len;
                if (p + 6 > size || f[p] != 0x20) {
                    goto bad;
                }
                if ((u8)(0xFF - sum8(f + p + 1, 4)) != f[p + 5]) {
                    goto bad;
                }
                len = be(f + p + 1, 4);
                if (len > size - p - 6 || len > total - got) {
                    goto bad;
                }
                p += 6 + (size_t)len;
                got += len;
            }
            info->has_loader = 1;
        } else if (f[p] == 0x14) {
            u32 pa, len;
            long off;
            if (p + 10 > size) {
                goto truncated;
            }
            if ((u8)(0xFF - sum8(f + p + 1, 8)) != f[p + 9]) {
                goto bad;
            }
            pa = be(f + p + 1, 4);
            len = be(f + p + 6, 3);
            if (len > size - p - 10) {
                goto truncated;
            }
            if ((u8)(sum8(f + p + 10, len) + f[p + 5]) != 0) {
                snprintf(err, (size_t)errlen, "the data of the block for %08X is damaged (checksum)", pa);
                return 0;
            }
            off = ng_flash_image_offset_model(pa, model);
            if (len == 0 || off < 0 ||
                ng_flash_image_offset_model(pa + len - 1, model) != off + (long)len - 1) {
                snprintf(err, (size_t)errlen, "a block for %08X-%08X lies outside the N-Gage's flash",
                         pa, pa + len - 1);
                return 0;
            }
            if (image) {
                memcpy(image + off, f + p + 10, len);
            }
            if (pa >= 0x02300000u) {
                info->has_ppm = 1;
            }
            info->blocks++;
            info->bytes += len;
            p += 10 + (size_t)len;
        } else if (f[p] == 0x20) {
            /* RH-29 MCU auxiliary records: 6-byte header
             * {type, BE u32 length (or aggregate field), checksum}, then
             * payload bytes.  They are not flash contents. */
            u32 len;
            if (p + 6 > size || (u8)(0xFF - sum8(f + p + 1, 4)) != f[p + 5]) {
                goto bad;
            }
            len = be(f + p + 1, 4);
            if (len > size - p - 6) {
                goto truncated;
            }
            info->type20++;
            p += 6 + (size_t)len;
        } else if (f[p] == 0x21) {
            /* RH-29 MCU six-byte aggregate marker. */
            if (p + 6 > size || (u8)(0xFF - sum8(f + p + 1, 4)) != f[p + 5]) {
                goto bad;
            }
            info->type21++;
            p += 6;
        } else {
            snprintf(err, (size_t)errlen, "unknown block type %02X at offset %lu", f[p], (unsigned long)p);
            return 0;
        }
    }
    if (!info->blocks) {
        snprintf(err, (size_t)errlen, "the file holds no flash data");
        return 0;
    }
    return 1;
truncated:
    snprintf(err, (size_t)errlen, "the file is cut short");
    return 0;
bad:
    snprintf(err, (size_t)errlen, "a block header at offset %lu is damaged", (unsigned long)p);
    return 0;
}

int ng_fw_check(const u8 *file, size_t size, NgFwInfo *info, char *err, int errlen)
{
    NgModel model = ng_fw_detect_model(file, size);
    int ok = walk(file, size, info, NULL, model, err, errlen);
    if (ok) {
        info->model = (int)model;
        if (model == NG_MODEL_RH29) {
            info->is_mcu = (info->type20 || info->type21) ? 1 : 0;
        } else {
            info->is_mcu = info->has_loader;
        }
    }
    return ok;
}

void ng_fw_apply_model(const u8 *file, size_t size, u8 *image, NgModel model)
{
    NgFwInfo info;
    char err[160];
    walk(file, size, &info, image, model, err, (int)sizeof err);
}

void ng_fw_apply(const u8 *file, size_t size, u8 *image)
{
    ng_fw_apply_model(file, size, image, NG_MODEL_NEM4);
}

/* ---------------------------------------------------------- the coded area
 *
 * [DEV] The MCU file holds flash 0x0000A000-0x002B2FFF coded; a phone holds
 * it plain (the bootstrap's MD5 check covers it). The ROM header names the
 * area at 0x174: start, end, then three words that look like a key id and
 * key. Found by comparing the V4.03 files with a phone's flash: every
 * 16-bit word w at byte address a is stored as L(w) ^ Q(a >> 1), with L a
 * fixed linear map of the word's bits and Q a quadratic function of the
 * halfword address's 21 bits (a constant, one word per bit, one per pair
 * of bits). The tables below undo it; they hold for all 1.39 million words
 * of the area. Other key ids need their own tables. */
#define FW_CODED_AT    0x174u
#define FW_CODED_START 0x0000A000u
#define FW_CODED_END_NEM4 0x002B3000u
#define FW_CODED_END_RH29 0x002AD000u
#define FW_KEY_ID_NEM4 0x00000BC4u
#define FW_KEY_ID_RH29 0x000011C4u
#define FW_KEY_0_NEM4  0x61232DBCu
#define FW_KEY_1_NEM4  0x80044352u

/* L^-1 as columns: bit j of the stored word flips the word by fw_linv[j] */
static const u16 fw_linv[16] = { 0x0401, 0x0012, 0x2004, 0x8008, 0x0010, 0x00A0, 0x0144, 0x0080, 0x0109, 0x0202, 0x4400, 0x0840, 0x1000, 0x2200, 0x5000, 0x8020 };
static const u16 fw_const = 0x6F33;
static const u16 fw_lin[21] = { 0xE16C, 0x270B, 0xA21E, 0x0212, 0x3216, 0x775F, 0xAB4F, 0xBB5E, 0xA3BF, 0xA2A6, 0xFF6F, 0xD5ED, 0xA3BF, 0xFFEF, 0x1212, 0x0080, 0x5401, 0x77F7, 0xFDED, 0xA2B6, 0xD509 };
static const u16 fw_quad[21][21] = {
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0080, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1000, 0x0000, 0x00A0, 0x0000, 0x0000, 0x0000, 0x0000, 0x0012, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x5401, 0x0000, 0x0000, 0x0000, 0x0000, 0xA5ED, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x5400, 0x0000, 0x2216, 0x80A8, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x80A0, 0x2212, 0xF7FF, 0x0000, 0x0000, 0x0000, 0x5000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0010, 0x0000, 0x5400, 0x0000, 0x0000, 0xD5A9, 0x0000, 0x00A0, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1000, 0x0212, 0x5401, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x2216, 0x0000, 0x0000, 0xD5A9, 0x0000, 0x0000, 0x0000, 0x0012, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0010, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x80A8, 0x0000, 0x0000, 0x0000, 0x0080, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x80A0, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
};

static u32 le32(const u8 *p)
{
    return p[0] | (p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u16 fw_mask(u32 h)
{
    u16 v = fw_const;
    int i, j;
    for (i = 0; i < 21; i++) {
        if (!((h >> i) & 1)) {
            continue;
        }
        v ^= fw_lin[i];
        for (j = i + 1; j < 21; j++) {
            if ((h >> j) & 1) {
                v ^= fw_quad[i][j];
            }
        }
    }
    return v;
}

static int rh29_precheck_pa(u32 va, u32 *pa)
{
    if (va >= 0x50000000u && va < 0x50F00000u) {
        *pa = va - 0x50000000u;
        return 1;
    }
    if (va >= 0x50F00000u && va < 0x51300000u) {
        *pa = 0x02000000u + (va - 0x50F00000u);
        return 1;
    }
    if (va >= 0x51300000u && va < 0x513F0000u) {
        *pa = 0x00F00000u + (va - 0x51300000u);
        return 1;
    }
    return 0;
}

int ng_rh29_fix_mcu_digest(u8 *image, u8 out_digest[16])
{
    const u32 desc = 0x00008F18u;
    u32 start = image[desc] | ((u32)image[desc + 1] << 8) |
                ((u32)image[desc + 2] << 16) | ((u32)image[desc + 3] << 24);
    u32 end = image[desc + 4] | ((u32)image[desc + 5] << 8) |
              ((u32)image[desc + 6] << 16) | ((u32)image[desc + 7] << 24);
    u32 va;
    NgMd5 md5;
    if (end < start || end - start > 0x02000000u) {
        return 0;
    }
    ng_md5_init(&md5);
    va = start;
    while (va <= end) {
        u32 pa, chunk;
        long off;
        if (!rh29_precheck_pa(va, &pa)) {
            return 0;
        }
        off = ng_flash_image_offset_model(pa, NG_MODEL_RH29);
        if (off < 0 || (size_t)off >= NG_FLASH_IMAGE_SIZE) {
            return 0;
        }
        chunk = end - va + 1u;
        /* stop at the next pre-check segment boundary */
        if (va < 0x50F00000u) {
            u32 lim = 0x50F00000u - va;
            if (chunk > lim) chunk = lim;
        } else if (va < 0x51300000u) {
            u32 lim = 0x51300000u - va;
            if (chunk > lim) chunk = lim;
        } else {
            u32 lim = 0x513F0000u - va;
            if (chunk > lim) chunk = lim;
        }
        if ((u64)off + chunk > NG_FLASH_IMAGE_SIZE) {
            return 0;
        }
        ng_md5_update(&md5, image + off, chunk);
        va += chunk;
    }
    ng_md5_final(&md5, out_digest);
    memcpy(image + desc + 8, out_digest, 16);
    return 1;
}

int ng_fw_decode(u8 *image, char *err, int errlen)
{
    const u8 *h = image + FW_CODED_AT;
    u32 start = le32(h), end = le32(h + 4), key = le32(h + 8), a;
    if (start == 0xFFFFFFFFu) {
        return 0; /* no coded area */
    }
    /* NEM-4 (V4.03) and all RH-29 releases (v3.15, v4.00, v4.02, v4.10,
     * v4.60, v5.00 and prototypes) share the same word transform tables;
     * only the coded range end and key id in the ROM header differ.
     * RH-29 v4.00 Chinese combined files end at 0x2AE000 and v5.00 at
     * 0x2AF000, while v3.15/v4.10/v4.60 use 0x2AD000. */
    if (!(start == FW_CODED_START &&
          ((end == FW_CODED_END_NEM4 && key == FW_KEY_ID_NEM4 &&
            le32(h + 12) == FW_KEY_0_NEM4 && le32(h + 16) == FW_KEY_1_NEM4) ||
           (key == FW_KEY_ID_RH29 && end > start && end <= NG_FLASH_IMAGE_SIZE &&
            (end & 0xFFFu) == 0)))) {
        snprintf(err, (size_t)errlen, "the ROM's coded area (%08lX-%08lX, key %08lX) is not one this "
                                      "emulator can decode",
                 (unsigned long)start, (unsigned long)end, (unsigned long)key);
        return -1;
    }
    if (end > NG_FLASH_IMAGE_SIZE) {
        snprintf(err, (size_t)errlen, "the ROM's coded area ends outside the flash image");
        return -1;
    }
    for (a = start; a < end; a += 2) {
        u16 w = (u16)((image[a] | (image[a + 1] << 8)) ^ fw_mask(a >> 1)), v = 0;
        int j;
        for (j = 0; j < 16; j++) {
            if ((w >> j) & 1) {
                v ^= fw_linv[j];
            }
        }
        image[a] = (u8)v;
        image[a + 1] = (u8)(v >> 8);
    }
    return 1;
}

