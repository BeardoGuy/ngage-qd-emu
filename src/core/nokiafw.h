/* N-GAGE-QD-emu: Nokia service firmware files (the NEM-4 "MCU" file, e.g.
 * nem440.3c1, and its language pack, e.g. nem440.326) and the flash image
 * they make.
 *
 * Format [ROM]: worked out from the V4.03 files; every checksum below
 * holds for every block of both files.
 *   byte 0xA2, u32 header length (big-endian), then the header:
 *     u32 count, then count fields {u8 tag, u8 length, bytes}
 *     (0xC2 and 0xC3 are names, e.g. "WD2 BT2" / "STARSHIP & BT ALGORITHM")
 *   then blocks until the end of the file:
 *   0x25  flash loader for the phone's boot ROM (MCU file only), not flash
 *         contents: 15-byte header with its total length (BE u32) at 6,
 *         then chunks {0x20, BE u32 length, u8 0xFF - sum of the length
 *         bytes, data}
 *   0x14  flash data: BE u32 physical address, u8 two's complement of the
 *         data's byte sum, BE u24 length, u8 0xFF - sum of bytes 1-8, data
 * The language pack is written after the MCU file and replaces some of
 * its blocks (the ROM header and directory gain the language files).
 * One area of the MCU file is coded; ng_fw_decode turns it plain.
 *
 * The flash image holds the three 8 MB chips at physical 0x00000000,
 * 0x02000000 and 0x04000000, the addresses the blocks are written to. */
#ifndef NG_NOKIAFW_H
#define NG_NOKIAFW_H

#include "ng_types.h"

#include <stddef.h>

/* The two N-Gage models supported by this tree.  Their total flash image
 * is the same 24 MiB, but the physical banks differ:
 *   NEM-4 (original N-Gage): three 8 MiB chips at PA 0, 0x02000000, 0x04000000
 *   RH-29 (N-Gage QD):       16 MiB chip at PA 0 and an 8 MiB chip at
 *                            0x02000000; there is no chip at 0x04000000
 */
typedef enum NgModel
{
    NG_MODEL_NEM4 = 0,
    NG_MODEL_RH29 = 1,
    NG_MODEL_AUTO = -1
} NgModel;

#define NG_FLASH_CHIPS       3
#define NG_FLASH_CHIP_SIZE   0x00800000u /* 64 Mbit (NEM-4 bank size) */
#define NG_FLASH_CHIP_STRIDE 0x02000000u /* chip-select spacing */
#define NG_FLASH_IMAGE_SIZE  (NG_FLASH_CHIPS * NG_FLASH_CHIP_SIZE)

typedef struct NgFwInfo
{
    char name[64];  /* the header's 0xC3 name */
    int has_loader; /* 1 when the file carries a 0x25 loader (NEM-4 MCU) */
    int model;      /* NgModel detected from the records */
    u32 blocks;     /* 0x14 blocks */
    u32 bytes;      /* flash bytes they hold */
    u32 type20;     /* 0x20 records (RH-29 MCU Bluetooth/aux stream) */
    u32 type21;     /* 0x21 records (RH-29 MCU aggregate marker) */
    int is_mcu;     /* 1 for the MCU-side file of the detected model */
    int has_ppm;    /* 1 when the file also carries the PPM/language blocks */
} NgFwInfo;

/* Checks a firmware file without writing anything. Returns 1, or 0 with a
 * reason in err. */
int ng_fw_check(const u8 *file, size_t size, NgFwInfo *info, char *err, int errlen);

/* Writes the file's blocks into a flash image of NG_FLASH_IMAGE_SIZE bytes
 * (start it at 0xFF, erased). The file must have passed ng_fw_check. */
void ng_fw_apply(const u8 *file, size_t size, u8 *image);
void ng_fw_apply_model(const u8 *file, size_t size, u8 *image, NgModel model);

/* Decodes the area of flash the service MCU file holds coded (see
 * nokiafw.c), after all files are written.  NEM-4 (V4.03: 0xA000-0x2B3000)
 * and RH-29 (v4.10/v4.60: 0xA000-0x2AD000) use the same word transform;
 * the ROM header at 0x174 gives the range and key id.  The RH-29 decode
 * reproduces the stored stock MCU MD5 exactly.  Returns 1 when it decoded,
 * 0 when the ROM has no coded area, or -1 with a reason in err. */
int ng_fw_decode(u8 *image, char *err, int errlen);

/* Byte offset in the flash image of a physical address, or -1. */
long ng_flash_image_offset(u32 pa);
long ng_flash_image_offset_model(u32 pa, NgModel model);

/* Detects the model of a flash image (by its PPM header location) or of a
 * firmware file (by its record types and block addresses). */
NgModel ng_model_from_flash(const u8 *image);
NgModel ng_fw_detect_model(const u8 *file, size_t size);

/* Legacy RH-29 emulator diagnostic fixture (only used with --fixture-md5):
 * compute MD5 over the decoded physical pre-check view for the MCU
 * descriptor's range and write it into the final flash descriptor at PA
 * 0x8F18.  Not needed for stock files now that ng_fw_decode applies the
 * RH-29 coded-area transform; it must be reported as a fixture in logs. */
int ng_rh29_fix_mcu_digest(u8 *image, u8 out_digest[16]);

#endif
