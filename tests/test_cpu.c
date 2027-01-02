#include "test.h"
#include "test_programs.h"

static TestRig rig;

#define RUN(p) rig_run(&rig, p, sizeof p)
#define REG(n) rig.cpu.r[n]

static void alu(void)
{
    RUN(prog_alu);
    CHECK_EQ("adds result", REG(1), 0x80000000u);
    CHECK_EQ("adds flags NV", REG(2), 0x900000D3u);
    CHECK_EQ("subs borrow", REG(3), 0xFFFFFFFFu);
    CHECK_EQ("subs flags N, C clear", REG(4), 0x800000D3u);
    CHECK_EQ("adc with carry", REG(6), 11);
    CHECK_EQ("rrx", REG(10), 0xC0000000u);
    CHECK_EQ("rrx flags", REG(12), 0xA00000D3u);
    CHECK_EQ("lsl by 33", REG(13), 0);
}

static void shifts(void)
{
    RUN(prog_shift);
    CHECK_EQ("asr #31", REG(1), 0xFFFFFFFFu);
    CHECK_EQ("lsr #32", REG(2), 0);
    CHECK_EQ("lsr #32 flags", REG(3), 0x600000D3u);
    CHECK_EQ("ror by 32", REG(5), 0x80000000u);
    CHECK_EQ("shift by 0 keeps C", REG(8), 0x200000D3u);
    CHECK_EQ("register shift", REG(11), 0xFF);
    CHECK_EQ("pc+12 with register shift", REG(12), 0x800000A8u);
}

static void memory(void)
{
    RUN(prog_mem);
    CHECK_EQ("unaligned ldr rotates", rig_word(&rig, 0x3000), 0x11443322u);
    CHECK_EQ("ldrb", rig_word(&rig, 0x3004), 0x44);
    CHECK_EQ("ldrsb", rig_word(&rig, 0x3008), 0x44);
    CHECK_EQ("ldrsh", rig_word(&rig, 0x3010), 0xFFFF8081u);
    CHECK_EQ("ldrh", rig_word(&rig, 0x3014), 0x8081);
    CHECK_EQ("post-index base", REG(8), 0x1004);
    CHECK_EQ("post-index value", REG(9), 0x44332211u);
    CHECK_EQ("stmdb writeback", REG(10), 0x1FF4);
    CHECK_EQ("ldmia r4", REG(4), 1);
    CHECK_EQ("ldmia r6", REG(6), 3);
    CHECK_EQ("stm base not first stores the old base", REG(12), 0x1FF4);
}

static void modes(void)
{
    RUN(prog_modes);
    CHECK_EQ("svc r8 not banked with fiq", REG(0), 0x11);
    CHECK_EQ("svc r13 banked", REG(1), 0x1300);
    CHECK_EQ("swi vector", REG(2), 0x08);
    CHECK_EQ("clz is undefined on ARMv4T", REG(4), 0x04);
    CHECK_EQ("exception count", REG(5), 2);
    CHECK_EQ("cpsr after returns", REG(6), 0xD3);
    CHECK_EQ("user mode cannot change mode", REG(7), 0x10);
}

static void thumb(void)
{
    RUN(prog_thumb);
    CHECK_EQ("thumb lsl", REG(4), 800);
    CHECK_EQ("thumb mul", REG(5), 2400);
    CHECK_EQ("thumb neg", REG(3), 0xFFFFFFFDu);
    CHECK_EQ("thumb ldr pc-relative", REG(6), 0xCAFEBABEu);
    CHECK_EQ("thumb bl", REG(7), 77);
    CHECK_EQ("back in ARM", REG(12), 1);
    CHECK_EQ("ARM state", rig.cpu.cpsr & PSR_T, 0);
    CHECK_EQ("sp balanced", REG(13), 0x3000);
}

static void mul(void)
{
    RUN(prog_mul);
    CHECK_EQ("mul", REG(2), 0xFFFFFFFAu);
    CHECK_EQ("umull lo", REG(3), 0xFFFFFFFAu);
    CHECK_EQ("umull hi", REG(4), 2);
    CHECK_EQ("smull lo", REG(5), 0xFFFFFFFAu);
    CHECK_EQ("smull hi", REG(6), 0xFFFFFFFFu);
    CHECK_EQ("umlal lo", REG(7), 0xFFFFFFFBu);
    CHECK_EQ("umlal hi", REG(8), 2);
}

void test_cpu(void)
{
    alu();
    shifts();
    memory();
    modes();
    thumb();
    mul();
}
