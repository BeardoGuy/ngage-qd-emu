/* N-GAGE-QD-emu: Symbian OS 6.1 (EKA1) ROM image header, as found at offset
 * 0x80 of an N-Gage SYM.ROM (fields from 0x84 on; 0x80 is zero in both
 * known images), right after the 128-byte exception-vector
 * block the CPU executes from reset. */
#ifndef NG_ROMIMAGE_H
#define NG_ROMIMAGE_H

#include "ng_types.h"

#define NG_ROM_BASE_EKA1 0x50000000u

typedef struct NgRomInfo
{
    u64 time;     /* build time, microseconds since 0001-01-01 */
    u32 rom_base; /* linear address the image is linked at */
    u32 rom_size;
    u32 root_dir;  /* root directory list (Z: drive) */
    u32 kern_data; /* kernel data address */
    u32 kern_limit;
    u32 primary;   /* primary file (kernel) */
    u32 secondary; /* secondary file */
    u32 checksum;
    u32 reset_target; /* where the reset vector branches to (offset) */
} NgRomInfo;

/* Returns 1 if data is a plausible N-Gage Symbian ROM image. On failure
 * writes a reason into err. */
int ng_rom_parse(const u8 *data, size_t size, NgRomInfo *out, char *err, size_t errlen);

/* The same checks on a header whose image is spread over the flash chips,
 * so its size is not the size of what is at hand. */
int ng_rom_parse_header(const u8 *data, size_t size, NgRomInfo *out, char *err, size_t errlen);

/* Formats the build time as YYYY-MM-DD hh:mm (UTC). */
void ng_rom_time_string(u64 time, char *buf, size_t len);

#endif
