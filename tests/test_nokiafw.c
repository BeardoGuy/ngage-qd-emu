/* Nokia firmware file reader, on a small made-up file in the real format. */
#include "nokiafw.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

static size_t put_be(u8 *p, u32 v, int n)
{
    int i;
    for (i = n - 1; i >= 0; i--, v >>= 8) {
        p[i] = (u8)v;
    }
    return (size_t)n;
}

static u8 sum8(const u8 *p, size_t n)
{
    u8 s = 0;
    while (n--) {
        s = (u8)(s + *p++);
    }
    return s;
}

/* Header with a name, a loader segment of one 4-byte chunk, then one data
 * block of 6 bytes at pa. Returns the size. */
static size_t make_file(u8 *f, u32 pa)
{
    static const u8 data[6] = { 1, 2, 3, 4, 5, 6 };
    size_t p = 0, h;
    f[p++] = 0xA2;
    p += put_be(f + p, 4 + 2 + 5, 4);
    p += put_be(f + p, 1, 4);
    f[p++] = 0xC3;
    f[p++] = 5;
    memcpy(f + p, "TEST", 5);
    p += 5;
    f[p++] = 0x25;
    memset(f + p, 0, 14);
    put_be(f + p + 5, 4, 4);
    p += 14;
    f[p++] = 0x20;
    p += put_be(f + p, 4, 4);
    f[p] = (u8)(0xFF - sum8(f + p - 4, 4));
    p++;
    memcpy(f + p, "LOAD", 4);
    p += 4;
    h = p;
    f[p++] = 0x14;
    p += put_be(f + p, pa, 4);
    f[p++] = (u8)-sum8(data, 6);
    p += put_be(f + p, 6, 3);
    f[p] = (u8)(0xFF - sum8(f + h + 1, 8));
    p++;
    memcpy(f + p, data, 6);
    p += 6;
    return p;
}

void test_nokiafw(void)
{
    u8 f[128];
    char err[96];
    NgFwInfo info;
    u8 *image = (u8 *)malloc(NG_FLASH_IMAGE_SIZE);
    size_t n = make_file(f, 0x02000010u);

    CHECK_EQ("chip 1 offset", ng_flash_image_offset(0x02000010u), (long)NG_FLASH_CHIP_SIZE + 0x10);
    CHECK_EQ("no chip 3", ng_flash_image_offset(0x06000000u), -1);
    CHECK_EQ("past a chip", ng_flash_image_offset(0x00800000u), -1);
    CHECK_EQ("good file", ng_fw_check(f, n, &info, err, sizeof err), 1);
    CHECK_EQ("has loader", info.has_loader, 1);
    CHECK_EQ("one block", info.blocks, 1);
    CHECK_EQ("name", strcmp(info.name, "TEST"), 0);
    if (image) {
        memset(image, 0xFF, NG_FLASH_IMAGE_SIZE);
        ng_fw_apply(f, n, image);
        CHECK_EQ("written", image[NG_FLASH_CHIP_SIZE + 0x10 + 5], 6);
        CHECK_EQ("rest erased", image[NG_FLASH_CHIP_SIZE + 0x10 + 6], 0xFF);
        CHECK_EQ("no coded area", ng_fw_decode(image, err, sizeof err), 0);
        {
            /* V4.03's ROM header words at 0x174, and the first coded words
             * of nem440.3c1 with what a phone holds there */
            static const u8 hdr[20] = { 0x00, 0xA0, 0x00, 0x00, 0x00, 0x30, 0x2B, 0x00, 0xC4, 0x0B,
                                        0x00, 0x00, 0xBC, 0x2D, 0x23, 0x61, 0x52, 0x43, 0x04, 0x80 };
            static const u8 coded[8] = { 0xFD, 0x8B, 0x9F, 0xB0, 0x3D, 0x78, 0x4B, 0x3A };
            static const u8 plain[8] = { 0xFE, 0x00, 0x82, 0x6A, 0x01, 0x01, 0x20, 0x20 };
            memcpy(image + 0x174, hdr, sizeof hdr);
            memcpy(image + 0xA000, coded, sizeof coded);
            CHECK_EQ("decodes", ng_fw_decode(image, err, sizeof err), 1);
            CHECK_EQ("plain words", memcmp(image + 0xA000, plain, sizeof plain), 0);
            image[0x174 + 12] ^= 1;
            CHECK_EQ("unknown key", ng_fw_decode(image, err, sizeof err), -1);
            {
                /* RH-29 combined files end the coded area at 0x2AE000/0x2AF000. */
                static const u8 rh29hdr[20] = { 0x00, 0xA0, 0x00, 0x00, 0x00, 0xE0, 0x2A, 0x00,
                                                0xC4, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                0x00, 0x00, 0x00, 0x00 };
                memcpy(image + 0x174, rh29hdr, sizeof rh29hdr);
                CHECK_EQ("decodes rh29 combined", ng_fw_decode(image, err, sizeof err), 1);
            }
        }
        free(image);
    }
    f[n - 1] ^= 1;
    CHECK_EQ("data damaged", ng_fw_check(f, n, &info, err, sizeof err), 0);
    f[n - 1] ^= 1;
    CHECK_EQ("cut short", ng_fw_check(f, n - 1, &info, err, sizeof err), 0);
    n = make_file(f, 0x007FFFFCu);
    CHECK_EQ("crosses a chip end", ng_fw_check(f, n, &info, err, sizeof err), 0);
    f[0] = 0x00;
    CHECK_EQ("not firmware", ng_fw_check(f, n, &info, err, sizeof err), 0);
}
