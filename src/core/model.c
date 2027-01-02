/* N-GAGE-QD-emu: per-model N-Gage / N-Gage QD hardware facts (model.h). */
#include "model.h"

/* [DEV] The NEM-4: three 64 Mbit AMD chips, one per 32 MB chip select.
 * [DS][ROM] The RH-29 has a 128 Mbit Samsung at 0 and a 64 Mbit at
 * 0x02000000 whose top half is C:.  Each RH-29 chip protects every sector at
 * power-on, has 8 KB boot sectors in its top 64 KB (eight of them), and the
 * measured line fills: 43 cycles for a D-cache line and 64 for I-cache. */
#define NEM4_SECTORS 0x00200000u, 0x00004000u, 400000u, 400000u, 5000000u, 46, 67, 0
#define RH29_SECTORS 0x00100000u, 0x00002000u, 700000u, 200000u, 14000000u, 43, 64, 1

static const NgModelHw models[2] = {
    {
        NG_MODEL_NEM4,
        "N-Gage",
        "NEM-4",
        3,
        {
            { "flash0", 0x00000000u, 0x00800000u, 0x00000000u, NEM4_SECTORS, { 0x0001, 0x257E, 0x2502, 0x2500, 0x0040 } },
            { "flash1", 0x02000000u, 0x00800000u, 0x00800000u, NEM4_SECTORS, { 0x0001, 0x257E, 0x2502, 0x2500, 0x0040 } },
            { "flash2", 0x04000000u, 0x00800000u, 0x01000000u, NEM4_SECTORS, { 0x0001, 0x257E, 0x2502, 0x2500, 0x0040 } },
        },
        0x007F0000u,
        0x00C00000u,
        1,
        12,
        0,
        0x0082,
        { 0x3C56, 0x119F },
        "BL-5C",
        1020,
        0x0442,
        0x7F00,
        1437,
        795,
        0,
        { 0xBABF6DFFu, 0x001D4CFFu, 0x003D6DFFu },
        0x00800000u,
        { { 18, 50 }, { 6, 0 }, { 6, 6 }, { 6, 6 }, 16, 36, 4, 0 },
        3u * 32768u / 2u,
        { 0, 288, 1007, 1010, 682, 5, 461, 505, 328, 1, 14, 0, 0x28A, 1002 },
        "nem440.3c1 and nem440.326",
    },
    {
        NG_MODEL_RH29,
        "N-Gage QD",
        "RH-29",
        2,
        {
            /* [HYP] 64 Mbit part has 512 KB banks (model.c upstream). */
            { "flash0", 0x00000000u, 0x01000000u, 0x00000000u, 0x00100000u, 0x00002000u,
              700000u, 200000u, 14000000u, 43, 64, 1, { 0x00EC, 0x22F8, 0x0000, 0x0000, 0x0000 } },
            { "flash1", 0x02000000u, 0x00800000u, 0x01000000u, 0x00080000u, 0x00002000u,
              700000u, 200000u, 14000000u, 43, 64, 1, { 0x00EC, 0x22FA, 0x0000, 0x0000, 0x0000 } },
        },
        0x00FF0000u,
        0x01400000u,
        0,
        16,
        0x29,
        0x1081,
        { 0x3450, 0x021E },
        "BL-6C",
        1070,
        0x0461,
        0x6E00,
        1359,
        797,
        0x0A00,
        { 0xBABF77FFu, 0x001D52FFu, 0x003D73FFu },
        0x000C0000u,
        { { 16, 67 }, { 4, 12 }, { 4, 18 }, { 3, 29 }, 14, 26, 5, 1 },
        5u * 32768u / 2u,
        { 21, 302, 1001, 301, 1004, 6, 451, 463, 453, 1, 3, 10, 0x28A, 999 },
        "RH2946.0C1 and RH2946.0S5",
    },
};

const NgModelHw *ng_model_hw(NgModel model)
{
    return model == NG_MODEL_RH29 ? &models[1] : &models[0];
}
