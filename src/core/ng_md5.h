/* Small self-contained MD5 used only by the RH-29 emulator fixture that
 * mirrors the bootstrap's MCU digest over the supplied physical view. */
#ifndef NG_MD5_H
#define NG_MD5_H

#include "ng_types.h"
#include <stddef.h>

typedef struct NgMd5
{
    u32 a, b, c, d;
    u64 bits;
    u8 buf[64];
    size_t used;
} NgMd5;

void ng_md5_init(NgMd5 *m);
void ng_md5_update(NgMd5 *m, const u8 *data, size_t len);
void ng_md5_final(NgMd5 *m, u8 out[16]);

#endif
