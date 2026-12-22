#include "test.h"
#include "test_programs.h"

static TestRig rig;

void test_mmu(void)
{
    rig_run(&rig, prog_mmu, sizeof prog_mmu);
    CHECK_EQ("section mapping write+read", rig.cpu.r[4], 0x5A5A5A5Au);
    CHECK_EQ("one data abort", rig.cpu.r[9], 1);
    CHECK_EQ("domain fault FSR", rig.cpu.r[10], 0x29);
    CHECK_EQ("FAR", rig.cpu.r[12], 0x20000000u);
    CHECK_EQ("stale TLB entry still used", rig.cpu.r[13], 0x5A5A5A5Au);
}
