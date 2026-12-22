    .include "vectors.inc"
start:
    ldr   r0, =0x80000000
    mov   r1, r0, asr #31          @ 0xFFFFFFFF
    movs  r2, r0, lsr #32          @ encoded as lsr #0 -> 0, C = 1
    mrs   r3, cpsr
    mov   r4, #32
    movs  r5, r0, ror r4           @ ror 32: unchanged, C = bit31 = 1
    mov   r4, #0
    ldr   r6, =0x12345678
    movs  r7, r6, lsl r4           @ shift by 0: unchanged, C unchanged (1)
    mrs   r8, cpsr
    ldr   r9, =0x000000F0
    mov   r10, #4
    add   r11, r9, r9, lsr r10     @ 0xF0 + 0x0F = 0xFF
    add   r12, pc, r0, lsl r4      @ pc reads +12 with register shift
    b     .
    .ltorg
