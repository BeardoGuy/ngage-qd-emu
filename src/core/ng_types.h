/* N-GAGE-QD-emu: common types.
 * Portable C99. The core never assumes host endianness: guest memory is
 * always assembled byte by byte (the N-Gage runs little-endian). */
#ifndef NG_TYPES_H
#define NG_TYPES_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

#define NG_UNUSED(x) ((void)(x))

static inline u32 ng_ror32(u32 v, unsigned n)
{
    n &= 31u;
    return n ? (v >> n) | (v << (32u - n)) : v;
}

static inline int ng_popcount16(u32 v)
{
    int n = 0;
    v &= 0xFFFFu;
    while (v) {
        v &= v - 1u;
        n++;
    }
    return n;
}

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define NG_HOST_BIG_ENDIAN 1
#elif defined(__BYTE_ORDER__) || defined(_M_IX86) || defined(_M_X64) || \
    defined(_M_ARM) || defined(_M_ARM64) || defined(__i386__) || defined(__x86_64__)
#define NG_HOST_BIG_ENDIAN 0
#else
#define NG_HOST_ENDIAN_UNKNOWN 1
#endif

static inline u32 ng_rd32le(const u8 *p)
{
#if NG_HOST_BIG_ENDIAN
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
#elif NG_HOST_ENDIAN_UNKNOWN
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
#else
    u32 v;
    memcpy(&v, p, sizeof v);
    return v;
#endif
}

static inline void ng_wr32le(u8 *p, u32 v)
{
#if NG_HOST_BIG_ENDIAN
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
#elif NG_HOST_ENDIAN_UNKNOWN
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
#else
    memcpy(p, &v, sizeof v);
#endif
}

#endif
