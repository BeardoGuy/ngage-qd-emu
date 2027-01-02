/* Tests for the NOR flash command engine (flash.c). */
#include "flash.h"
#include "test.h"

#include <string.h>

static u8 array[0x10000];

static void cmd(NgBus *bus, u32 word, u16 v)
{
    ng_bus_write(bus, word * 2u, v, 2, NULL);
}

static void program(NgBus *bus, u32 addr, u16 v)
{
    cmd(bus, 0x555, 0xAA);
    cmd(bus, 0x2AA, 0x55);
    cmd(bus, 0x555, 0xA0);
    ng_bus_write(bus, addr, v, 2, NULL);
}

void test_flash(void)
{
    NgBus bus;
    NgFlash f;
    memset(array, 0xFF, sizeof array);
    memset(&f, 0, sizeof f);
    ng_bus_init(&bus);
    ng_flash_map(&f, &bus, "flash", 0, array, sizeof array, 1, 1);

    /* A program's data cycle takes any value, even the reset commands'
     * 0x00FF and 0x00F0 (ENOS's settings store programs 0x00FF). */
    program(&bus, 0x1000, 0x00FF);
    CHECK_EQ("program 00FF", ng_bus_read(&bus, 0x1000, 2, NULL), 0x00FFu);
    program(&bus, 0x1002, 0x00F0);
    CHECK_EQ("program 00F0", ng_bus_read(&bus, 0x1002, 2, NULL), 0x00F0u);

    /* NOR programming only clears bits. */
    program(&bus, 0x1000, 0xFF0F);
    CHECK_EQ("bits only clear", ng_bus_read(&bus, 0x1000, 2, NULL), 0x000Fu);

    /* 0x00F0 outside a command returns to reading the array. */
    cmd(&bus, 0x555, 0xAA);
    cmd(&bus, 0x2AA, 0x55);
    cmd(&bus, 0x555, 0x90);
    CHECK_EQ("autoselect maker", ng_bus_read(&bus, 0x0000, 2, NULL), 0x0001u); /* maker ID */
    cmd(&bus, 0, 0xF0);
    CHECK_EQ("F0 resets to array", ng_bus_read(&bus, 0x0000, 2, NULL), 0xFFFFu);

    /* A sector erase takes its time; meanwhile the bank reads status:
     * DQ7 0, DQ3 1 and DQ6 toggling on every read. Erase suspend (B0)
     * stops the clock and resume (30) restarts it. */
    {
        u64 now = 0;
        u32 hz = 1000000u, s1, s2;
        ng_flash_set_clock(&f, &now, &hz);
        program(&bus, 0x2000, 0x1234);
        /* During the 11.5 us word program the bank reads status (DQ7 =
         * complement, DQ6 toggles), and commands are ignored. */
        {
            u32 p1 = ng_bus_read(&bus, 0x2000, 2, NULL);
            u32 p2 = ng_bus_read(&bus, 0x2000, 2, NULL);
            CHECK_EQ("program status DQ7", p1 & 0x80u, 0x80u);
            CHECK_EQ("program status DQ6 toggles", (p1 ^ p2) & 0x40u, 0x40u);
        }
        now = 20; /* past the program time */
        CHECK_EQ("program finished", ng_bus_read(&bus, 0x2000, 2, NULL), 0x1234u);
        cmd(&bus, 0x555, 0xAA);
        cmd(&bus, 0x2AA, 0x55);
        cmd(&bus, 0x555, 0x80);
        cmd(&bus, 0x555, 0xAA);
        cmd(&bus, 0x2AA, 0x55);
        ng_bus_write(&bus, 0x2000, 0x30, 2, NULL);
        s1 = ng_bus_read(&bus, 0x2000, 2, NULL);
        s2 = ng_bus_read(&bus, 0x2000, 2, NULL);
        CHECK_EQ("erase: DQ7 0", s1 & 0x80u, 0u);
        CHECK_EQ("erase: DQ3 1", s1 & 0x08u, 0x08u);
        CHECK_EQ("erase: DQ6 toggles", (s1 ^ s2) & 0x40u, 0x40u);
        now = 100000u;
        ng_bus_write(&bus, 0x2000, 0xB0, 2, NULL);
        now = 900000u;
        CHECK_EQ("suspended: DQ7 1", ng_bus_read(&bus, 0x2000, 2, NULL) & 0x80u, 0x80u);
        ng_bus_write(&bus, 0x2000, 0x30, 2, NULL);
        now = 900000u + 290000u;
        CHECK_EQ("resumed: still erasing", ng_bus_read(&bus, 0x2000, 2, NULL) & 0x80u, 0u);
        now = 900000u + 310000u;
        CHECK_EQ("erase done", ng_bus_read(&bus, 0x2000, 2, NULL), 0xFFFFu);
    }

    ng_flash_free(&f);

    /* RH-29 Samsung part: sectors protected at reset, unlocked by the 0x60
     * sequence with A6 high, 0.7 s typical 64 KB sector erase. */
    {
        NgBus bus2;
        NgFlash f2;
        u64 now = 0;
        u32 hz = 1000000u;
        memset(array, 0xFF, sizeof array);
        memset(&f2, 0, sizeof f2);
        ng_bus_init(&bus2);
        ng_flash_map_model(&f2, &bus2, "flash1", 0, array, sizeof array, 1, 1,
                           NG_MODEL_RH29, 1);
        ng_flash_set_clock(&f2, &now, &hz);
        program(&bus2, 0x100, 0x1234);
        now = 20;
        CHECK_EQ("rh29 locked sector ignores program", ng_bus_read(&bus2, 0x100, 2, NULL), 0xFFFFu);
        cmd(&bus2, 0, 0x60);
        cmd(&bus2, 0, 0x60);
        cmd(&bus2, 0x40, 0x60); /* sector 0, A6 high = open */
        program(&bus2, 0x100, 0x1234);
        now = 40;
        CHECK_EQ("rh29 opened sector programs", ng_bus_read(&bus2, 0x100, 2, NULL), 0x1234u);
        cmd(&bus2, 0x555, 0xAA);
        cmd(&bus2, 0x2AA, 0x55);
        cmd(&bus2, 0x555, 0x90);
        CHECK_EQ("rh29 opened sector lock reads 0", ng_bus_read(&bus2, 0x0000, 2, NULL), 0x00ECu);
        CHECK_EQ("rh29 opened sector verify 0", ng_bus_read(&bus2, 0x0004, 2, NULL), 0u);
        cmd(&bus2, 0, 0xF0);
        now = 0;
        cmd(&bus2, 0x555, 0xAA);
        cmd(&bus2, 0x2AA, 0x55);
        cmd(&bus2, 0x555, 0x80);
        cmd(&bus2, 0x555, 0xAA);
        cmd(&bus2, 0x2AA, 0x55);
        ng_bus_write(&bus2, 0, 0x30, 2, NULL);
        now = 699999;
        CHECK_EQ("rh29 erase still running at 0.7 s - 1 us", ng_bus_read(&bus2, 0, 2, NULL) & 0x80u, 0);
        now = 700000;
        CHECK_EQ("rh29 erase done at 0.7 s", ng_bus_read(&bus2, 0, 2, NULL), 0xFFFFu);
        ng_flash_free(&f2);
    }
}
