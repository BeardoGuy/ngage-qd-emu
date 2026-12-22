#include "romimage.h"

#include <stdio.h>
#include <string.h>

static u64 rd64(const u8 *p)
{
    return (u64)ng_rd32le(p) | ((u64)ng_rd32le(p + 4) << 32);
}

static int parse(const u8 *data, size_t size, int whole, NgRomInfo *o, char *err, size_t errlen)
{
    u32 v0;
    memset(o, 0, sizeof *o);
    if (size < 0x100) {
        snprintf(err, errlen, "file is too small to be a ROM image (%lu bytes)", (unsigned long)size);
        return 0;
    }
    v0 = ng_rd32le(data);
    if ((v0 & 0xFF000000u) != 0xEA000000u) {
        snprintf(err, errlen, "no reset vector: first word %08X is not a branch", v0);
        return 0;
    }
    o->reset_target = ((v0 & 0x00FFFFFFu) << 2) + 8u;
    o->time = rd64(data + 0x84);
    o->rom_base = ng_rd32le(data + 0x8C);
    o->rom_size = ng_rd32le(data + 0x90);
    o->root_dir = ng_rd32le(data + 0x94);
    o->kern_data = ng_rd32le(data + 0x98);
    o->kern_limit = ng_rd32le(data + 0x9C);
    o->primary = ng_rd32le(data + 0xA0);
    o->secondary = ng_rd32le(data + 0xA4);
    o->checksum = ng_rd32le(data + 0xA8);

    if (o->rom_base != NG_ROM_BASE_EKA1) {
        snprintf(err, errlen, "ROM base is %08X, expected %08X (Symbian 6.1 / EKA1)",
                 o->rom_base, NG_ROM_BASE_EKA1);
        return 0;
    }
    if (whole && o->rom_size != size) {
        snprintf(err, errlen, "header says %lu bytes but the file has %lu",
                 (unsigned long)o->rom_size, (unsigned long)size);
        return 0;
    }
    if (o->primary - o->rom_base >= o->rom_size || o->root_dir - o->rom_base >= o->rom_size) {
        snprintf(err, errlen, "header pointers lie outside the image");
        return 0;
    }
    return 1;
}

int ng_rom_parse(const u8 *data, size_t size, NgRomInfo *o, char *err, size_t errlen)
{
    return parse(data, size, 1, o, err, errlen);
}

int ng_rom_parse_header(const u8 *data, size_t size, NgRomInfo *o, char *err, size_t errlen)
{
    return parse(data, size, 0, o, err, errlen);
}

void ng_rom_time_string(u64 t, char *buf, size_t len)
{
    /* days from 0001-01-01 to 1970-01-01 */
    const u64 epoch_days = 719162u;
    u64 secs = t / 1000000u, days = secs / 86400u, rem = secs % 86400u;
    long z, era, doe, yoe, y, doy, mp, d, m;
    if (days < epoch_days) {
        snprintf(buf, len, "unknown");
        return;
    }
    /* civil-from-days (Howard Hinnant), on days since 1970-01-01 */
    z = (long)(days - epoch_days) + 719468L;
    era = z / 146097L;
    doe = z - era * 146097L;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) {
        y++;
    }
    snprintf(buf, len, "%04ld-%02ld-%02ld %02lu:%02lu", y, m, d,
             (unsigned long)(rem / 3600u), (unsigned long)((rem / 60u) % 60u));
}
