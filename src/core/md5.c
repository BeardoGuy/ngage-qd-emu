/* Compact MD5 (RFC 1321) for the RH-29 emulator fixture. */
#include "ng_md5.h"

#include <string.h>

static const u32 k_md5[64] = {
    0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu,
    0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
    0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu,
    0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
    0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau,
    0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
    0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu,
    0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
    0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu,
    0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
    0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u,
    0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
    0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u,
    0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
    0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u,
    0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
};

static const u8 k_shift[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
};

static u32 rotl32(u32 x, int n) { return (x << n) | (x >> (32 - n)); }

static u32 le32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static void md5_block(NgMd5 *m, const u8 block[64])
{
    u32 M[16], A = m->a, B = m->b, C = m->c, D = m->d;
    int i;
    for (i = 0; i < 16; i++) {
        M[i] = le32(block + 4 * i);
    }
    for (i = 0; i < 64; i++) {
        u32 F, g, tmp;
        int s = k_shift[i];
        if (i < 16) {
            F = (B & C) | (~B & D);
            g = (u32)i;
        } else if (i < 32) {
            F = (D & B) | (~D & C);
            g = (u32)(5 * i + 1) & 15u;
        } else if (i < 48) {
            F = B ^ C ^ D;
            g = (u32)(3 * i + 5) & 15u;
        } else {
            F = C ^ (B | ~D);
            g = (u32)(7 * i) & 15u;
        }
        tmp = D;
        D = C;
        C = B;
        B = B + rotl32(A + F + k_md5[i] + M[g], s);
        A = tmp;
    }
    m->a += A;
    m->b += B;
    m->c += C;
    m->d += D;
}

void ng_md5_init(NgMd5 *m)
{
    m->a = 0x67452301u;
    m->b = 0xefcdab89u;
    m->c = 0x98badcfeu;
    m->d = 0x10325476u;
    m->bits = 0;
    m->used = 0;
}

void ng_md5_update(NgMd5 *m, const u8 *data, size_t len)
{
    m->bits += (u64)len * 8u;
    while (len) {
        size_t take = 64u - m->used;
        if (take > len) {
            take = len;
        }
        memcpy(m->buf + m->used, data, take);
        m->used += take;
        data += take;
        len -= take;
        if (m->used == 64u) {
            md5_block(m, m->buf);
            m->used = 0;
        }
    }
}

void ng_md5_final(NgMd5 *m, u8 out[16])
{
    u64 bits = m->bits;
    u8 pad[128];
    size_t padlen;
    int i;
    memset(pad, 0, sizeof pad);
    pad[0] = 0x80;
    padlen = m->used < 56u ? 56u - m->used : 120u - m->used;
    ng_md5_update(m, pad, padlen);
    for (i = 0; i < 8; i++) {
        pad[i] = (u8)(bits >> (8 * i));
    }
    ng_md5_update(m, pad, 8);
    for (i = 0; i < 4; i++) {
        out[i] = (u8)(m->a >> (8 * i));
        out[4 + i] = (u8)(m->b >> (8 * i));
        out[8 + i] = (u8)(m->c >> (8 * i));
        out[12 + i] = (u8)(m->d >> (8 * i));
    }
}

