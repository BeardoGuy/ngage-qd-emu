/* RH-29 model gating: no separate audio DSP, UEM watchdog, MMC slot power. */
#include "asic.h"
#include "keys.h"
#include "test.h"

#include <string.h>

static void setup(NgAsic *a, NgBus *bus, ArmCpu *cpu, int is_rh29)
{
    memset(a, 0, sizeof *a);
    memset(bus, 0, sizeof *bus);
    memset(cpu, 0, sizeof *cpu);
    ng_bus_init(bus);
    arm_init(cpu, bus);
    ng_asic_init(a, bus, cpu);
    ng_asic_set_model(a, is_rh29);
    ng_asic_reset(a);
}

void test_model(void)
{
    static NgAsic a;
    static NgBus bus;
    static ArmCpu cpu;
    u32 v;

    /* Slot power follows GENIO 12 on RH-29 (LP3921 EN1), and is not gated
     * on NEM-4. */
    setup(&a, &bus, &cpu, 1);
    CHECK_EQ("rh29 reset: slot unpowered", a.mmc.powered, 0);
    ng_mmc_insert(&a.mmc, NULL, 1024,
                  (const u8 *)"\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A\x0B\x0C\x0D\x0E\x0F\x10", 0);
    ng_bus_write(&bus, 0x0C150202u, 0x1000u, 2, NULL); /* GENIO latch0 set bit 12 */
    CHECK_EQ("rh29 GENIO12 on powers slot", a.mmc.powered, 1);
    ng_bus_write(&bus, 0x0C150204u, 0x1000u, 2, NULL); /* latch0 clear bit 12 */
    CHECK_EQ("rh29 GENIO12 off cuts slot", a.mmc.powered, 0);
    setup(&a, &bus, &cpu, 0);
    CHECK_EQ("nem4 reset: slot powered", a.mmc.powered, 1);
    ng_bus_write(&bus, 0x0C150204u, 0x1000u, 2, NULL);
    CHECK_EQ("nem4 GENIO12 does not gate slot", a.mmc.powered, 1);

    /* RH-29 has no separate ADSP: UEM 0x10 bit 5 must not start the NEM-4
     * ADSP stand-in, GPIO 9 stays low, and UEM 0x10 reads 0 (write-only). */
    setup(&a, &bus, &cpu, 1);
    ng_bus_write(&bus, 0x0C150420u, 0x000Fu, 2, NULL); /* 16-bit frame */
    ng_bus_write(&bus, 0x0C150422u, 0x0030u, 2, NULL); /* UEM register 0x10 */
    ng_bus_write(&bus, 0x0C150424u, 0x0000u, 2, NULL);
    ng_bus_write(&bus, 0x0C150426u, 0x0020u, 2, NULL); /* ADSP run bit */
    ng_asic_advance(&a, 10000000u);
    CHECK_EQ("rh29: UEM ADSP bit does not start ADSP", a.adsp_on, 0);
    CHECK_EQ("rh29: no ADSP output bytes", a.adsp_out_len, 0);
    CHECK_EQ("rh29: GPIO9 not raised", (a.gpio_in & 0x200u), 0);
    ng_bus_write(&bus, 0x0C150422u ^ 0u, 0x0130u, 2, NULL); /* read UEM 0x10 */
    CHECK_EQ("rh29: UEM 0x10 is write-only", ng_bus_read(&bus, 0x0C150426u, 2, NULL), 0);

    /* UEM watchdog: 32 s default, a write of 0x20 restarts it, 0 switches
     * off at once (shared by both models; RH-29 manual "Watchdogs"). */
    setup(&a, &bus, &cpu, 1);
    ng_asic_advance(&a, 31ull * 26000000ull);
    CHECK_EQ("watchdog still on at 31 s", a.power_off, 0);
    ng_asic_advance(&a, 33ull * 26000000ull);
    CHECK_EQ("watchdog off after 32 s", a.power_off, 1);
    setup(&a, &bus, &cpu, 1);
    ng_asic_advance(&a, 20ull * 26000000ull);
    ng_bus_write(&bus, 0x0C150420u, 0x0007u, 2, NULL);
    ng_bus_write(&bus, 0x0C150422u, 0x0032u, 2, NULL); /* UEM register 0x12 */
    ng_bus_write(&bus, 0x0C150424u, 0x0000u, 2, NULL);
    ng_bus_write(&bus, 0x0C150426u, 0x0020u, 2, NULL); /* 32 s again */
    ng_asic_advance(&a, 45ull * 26000000ull);
    CHECK_EQ("watchdog kicked by 0x20", a.power_off, 0);
    ng_bus_write(&bus, 0x0C150422u, 0x0032u, 2, NULL);
    ng_bus_write(&bus, 0x0C150426u, 0x0000u, 2, NULL); /* zero = off now */
    ng_asic_advance(&a, 46ull * 26000000ull);
    CHECK_EQ("watchdog zero switches off", a.power_off, 1);

    /* Power key: press and release latch UEM interrupt status register 0x15
     * bit 9 (0x0200), which raises UEM_INT as group 2 bit 15 (pending
     * +150100, enable +150012, INTC source 25 on groups 2-6). The status
     * register is write-1-to-clear; the group pending bit stays set while
     * the UEM line is high. */
    setup(&a, &bus, &cpu, 1);
    ng_asic_advance(&a, 6ull * 26000000ull); /* past the 5 s boot key latch */
    ng_bus_write(&bus, 0x0C150012u, 0x8000u, 2, NULL); /* enable group 2 bit 15 */
    ng_asic_set_keys(&a, NG_KEY_BIT(NG_KEY_POWER));
    CHECK_EQ("power key down sets UEM irq status 0x0200", a.sbus_regs[0x35], 0x0200);
    CHECK_EQ("power key down raises group 2 bit 15", a.grp_pend[2] & 0x8000u, 0x8000);
    CHECK_EQ("power key down asserts INTC source 25", (a.level[0] >> 25) & 1u, 1);
    ng_bus_write(&bus, 0x0C150420u, 0x000Fu, 2, NULL);
    ng_bus_write(&bus, 0x0C150422u, 0x0135u, 2, NULL); /* read UEM 0x15 */
    CHECK_EQ("UEM 0x15 reads power key irq status", ng_bus_read(&bus, 0x0C150426u, 2, NULL), 0x0200);
    ng_bus_write(&bus, 0x0C150422u, 0x013Fu, 2, NULL); /* read UEM 0x1F status */
    CHECK_EQ("UEM 0x1F reports power key held", ng_bus_read(&bus, 0x0C150426u, 2, NULL) & 2u, 2);
    ng_bus_write(&bus, 0x0C150100u, 0x8000u, 2, NULL); /* ack while line still high */
    CHECK_EQ("group 2 bit 15 held while UEM line high", a.grp_pend[2] & 0x8000u, 0x8000);
    ng_bus_write(&bus, 0x0C150422u, 0x0035u, 2, NULL); /* write UEM 0x15 = 0x0200 */
    ng_bus_write(&bus, 0x0C150426u, 0x0200u, 2, NULL);
    CHECK_EQ("UEM 0x15 write 1 clears status", a.sbus_regs[0x35], 0);
    CHECK_EQ("clearing UEM status drops group 2 bit 15", a.grp_pend[2] & 0x8000u, 0);
    CHECK_EQ("clearing UEM status drops INTC source 25", (a.level[0] >> 25) & 1u, 0);
    ng_asic_set_keys(&a, 0);
    CHECK_EQ("power key up latches UEM irq status again", a.sbus_regs[0x35], 0x0200);
    CHECK_EQ("power key up raises group 2 bit 15 again", a.grp_pend[2] & 0x8000u, 0x8000);
    ng_bus_write(&bus, 0x0C150422u, 0x013Fu, 2, NULL);
    CHECK_EQ("UEM 0x1F reports power key up", ng_bus_read(&bus, 0x0C150426u, 2, NULL) & 2u, 0);

    /* LCD panel status (command 0x09): lcd.ldd reads five bytes from +08,
     * drops the first and assembles the next four as a big-endian word.
     * A zero word makes it treat the panel as changed and reset the
     * display every ~150 ms, each with two 100 ms busy-wait loops. The
     * status must have 0x20400 set and no bits outside the driver's
     * allowed masks (0x1FC0, 0xC000003F, 0x2A400000, 0x3F0000). */
    setup(&a, &bus, &cpu, 1);
    ng_bus_write(&bus, 0x0C121200u, 0x09280003u, 4, NULL); /* RH-29 command frame */
    ng_bus_write(&bus, 0x0C121208u, 0x09u, 4, NULL);       /* panel status */
    ng_bus_read(&bus, 0x0C121208u, 4, NULL);               /* dropped byte */
    v = ng_bus_read(&bus, 0x0C121208u, 4, NULL) << 24;
    v |= ng_bus_read(&bus, 0x0C121208u, 4, NULL) << 16;
    v |= ng_bus_read(&bus, 0x0C121208u, 4, NULL) << 8;
    v |= ng_bus_read(&bus, 0x0C121208u, 4, NULL);
    CHECK_EQ("rh29 panel status ready bits", v & 0x00020400u, 0x00020400u);
    CHECK_EQ("rh29 panel status has only allowed bits", v & ~(0x1FC0u | 0xC000003Fu | 0x2A400000u | 0x3F0000u), 0);

    /* Zocus chip id and measured values are exposed on serial bus device 4. */
    setup(&a, &bus, &cpu, 1);
    ng_bus_write(&bus, 0x0C150420u, 0x000Fu, 2, NULL);
    /* sbus_index(cmd) = (cmd & 0xFF) | ((cmd >> 1) & 0x100): 0x180 is a
     * read of index 0x80 (serial bus device 4, register 0x80). */
    ng_bus_write(&bus, 0x0C150422u, 0x0180u, 2, NULL);
    v = ng_bus_read(&bus, 0x0C150426u, 2, NULL);
    CHECK_EQ("rh29 zocus chip id 0x0461 low", v & 0xFFu, 0x61u);
    setup(&a, &bus, &cpu, 0);
    ng_bus_write(&bus, 0x0C150420u, 0x000Fu, 2, NULL);
    ng_bus_write(&bus, 0x0C150422u, 0x0180u, 2, NULL);
    v = ng_bus_read(&bus, 0x0C150426u, 2, NULL);
    CHECK_EQ("nem4 zocus chip id 0x0442 low", v & 0xFFu, 0x42u);

    /* QD model facts: chip rev, clock divider pair, Zocus, GENIO, pins,
     * memory controller status words and ADC table. */
    setup(&a, &bus, &cpu, 1);
    CHECK_EQ("rh29 chip revision 0x1081", ng_bus_read(&bus, 0x0C14B000u, 2, NULL), 0x1081);
    v = ng_bus_read(&bus, 0x0C120014u, 4, NULL);
    CHECK_EQ("clock pair reset 2A118480", v, 0x2A118480);
    ng_bus_write(&bus, 0x0C120018u, 0x00008000u, 4, NULL); /* clear bit 15 */
    CHECK_EQ("clock pair clears bit 15", ng_bus_read(&bus, 0x0C120014u, 4, NULL), 0x2A110480);
    CHECK_EQ("rh29 GENIO A idle 0x3450", ng_bus_read(&bus, 0x0C15020Au, 2, NULL), 0x3450);
    CHECK_EQ("rh29 GENIO B idle 0x021E", ng_bus_read(&bus, 0x0C15020Cu, 2, NULL), 0x021E);
    CHECK_EQ("rh29 pin functions reset 0x0A00", ng_bus_read(&bus, 0x0C14F000u, 2, NULL), 0x0A00);
    CHECK_EQ("rh29 GPIO id 0xF0", ng_bus_read(&bus, 0x0C120C00u, 4, NULL), 0xF0);
    CHECK_EQ("rh29 GPIO set/clear read 0001000F", ng_bus_read(&bus, 0x0C120C0Cu, 4, NULL), 0x0001000F);
    CHECK_EQ("rh29 memctl +0C", ng_bus_read(&bus, 0x0800000Cu, 4, NULL), 0xBABF77FF);
    CHECK_EQ("rh29 memctl +2C", ng_bus_read(&bus, 0x0800002Cu, 4, NULL), 0x001D52FF);
    CHECK_EQ("rh29 memctl +4C", ng_bus_read(&bus, 0x0800004Cu, 4, NULL), 0x003D73FF);
    CHECK_EQ("rh29 memctl +3C", ng_bus_read(&bus, 0x0800003Cu, 4, NULL), 0x001FF5FF);
    ng_bus_write(&bus, 0x0C150420u, 0x000Fu, 2, NULL);
    ng_bus_write(&bus, 0x0C150422u, 0x0197u, 2, NULL);
    CHECK_EQ("rh29 zocus 0x97 = 0x6E00", ng_bus_read(&bus, 0x0C150426u, 2, NULL), 0x6E00);
    ng_bus_write(&bus, 0x0C150422u, 0x018Fu, 2, NULL);
    CHECK_EQ("rh29 zocus ref 1359", ng_bus_read(&bus, 0x0C150426u, 2, NULL), 1359);
    ng_bus_write(&bus, 0x0C150422u, 0x0195u, 2, NULL);
    CHECK_EQ("rh29 zocus sample 797", ng_bus_read(&bus, 0x0C150426u, 2, NULL), 797);
    ng_bus_write(&bus, 0x0C150422u, 0x0039u, 2, NULL); /* UEM 0x19 = ADC control */
    ng_bus_write(&bus, 0x0C150426u, 0x6800u, 2, NULL); /* field 13 = channel 6 BSI */
    ng_bus_write(&bus, 0x0C150422u, 0x013Au, 2, NULL); /* read ADC result */
    CHECK_EQ("rh29 ADC BSI 451", ng_bus_read(&bus, 0x0C150426u, 2, NULL), 451);
    setup(&a, &bus, &cpu, 0);
    CHECK_EQ("nem4 chip revision 0x0082", ng_bus_read(&bus, 0x0C14B000u, 2, NULL), 0x0082);
    CHECK_EQ("nem4 GENIO A idle 0x3C56", ng_bus_read(&bus, 0x0C15020Au, 2, NULL), 0x3C56);
    CHECK_EQ("nem4 memctl +0C", ng_bus_read(&bus, 0x0800000Cu, 4, NULL), 0xBABF6DFF);
    ng_bus_write(&bus, 0x0C150420u, 0x000Fu, 2, NULL);
    ng_bus_write(&bus, 0x0C150422u, 0x0039u, 2, NULL);
    ng_bus_write(&bus, 0x0C150426u, 0x6800u, 2, NULL);
    ng_bus_write(&bus, 0x0C150422u, 0x013Au, 2, NULL);
    CHECK_EQ("nem4 ADC BSI 461", ng_bus_read(&bus, 0x0C150426u, 2, NULL), 461);

    /* QD DMA: addresses drop bits 0-1, widths read as ones for reads, reset
     * config value matches the phone. */
    setup(&a, &bus, &cpu, 1);
    CHECK_EQ("rh29 DMA cfg reset", a.dma_cfg, 0x97643200);
    ng_bus_write(&bus, 0x0C120304u, 1u, 4, NULL); /* channel 0 enable */
    ng_bus_write(&bus, 0x0C120314u, 0x0A000023u, 4, NULL);
    CHECK_EQ("rh29 DMA address drops low bits", ng_bus_read(&bus, 0x0C120314u, 4, NULL), 0x0A000020u);
    CHECK_EQ("rh29 DMA source width reads ones", ng_bus_read(&bus, 0x0C12031Cu, 4, NULL), 0xFFFFFFFFu);
    CHECK_EQ("rh29 DMA id 0x1B", ng_bus_read(&bus, 0x0C120300u, 4, NULL), 0x1Bu);

    /* QD panel: id 0x29, 16-bit RGB565 framebuffer. */
    setup(&a, &bus, &cpu, 1);
    CHECK_EQ("rh29 panel format RGB565", a.lcd_bits, 16);
    ng_bus_write(&bus, 0x0C121200u, 0x09280003u, 4, NULL);
    ng_bus_write(&bus, 0x0C121208u, 0x04u, 4, NULL);
    ng_bus_read(&bus, 0x0C121208u, 4, NULL);
    CHECK_EQ("rh29 panel id 0x29", ng_bus_read(&bus, 0x0C121208u, 4, NULL), 0x29);
    ng_bus_write(&bus, 0x0C121200u, 0x09280003u, 4, NULL);
    ng_bus_write(&bus, 0x0C121208u, 0x36u, 4, NULL); /* MADCTL */
    ng_bus_write(&bus, 0x0C121200u, 0x09240002u, 4, NULL);
    ng_bus_write(&bus, 0x0C121208u, 0x000000D4u, 4, NULL); /* MX|MY */
    ng_bus_write(&bus, 0x0C121200u, 0x09280003u, 4, NULL);
    ng_bus_write(&bus, 0x0C121208u, 0x2Cu, 4, NULL); /* RAMWR */
    {
        static u16 fb[176 * 208];
        memset(fb, 0, sizeof fb);
        a.lcd_fb = fb;
        a.lcd_pixels = 176u * 208u;
        ng_bus_write(&bus, 0x0C121200u, 0x89240001u, 4, NULL);
        ng_bus_write(&bus, 0x0C121208u, 0x07E0F800u, 4, NULL); /* two RGB565 pixels */
        CHECK_EQ("rh29 RGB565 pixel 0", a.lcd_fb[0], 0xF800);
        CHECK_EQ("rh29 RGB565 pixel 1", a.lcd_fb[1], 0x07E0);
    }
}
