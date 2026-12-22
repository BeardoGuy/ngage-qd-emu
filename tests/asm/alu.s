    .include "vectors.inc"
start:
    ldr   r0, =0x7FFFFFFF
    adds  r1, r0, #1          @ r1=0x80000000, N=1 V=1 C=0 Z=0
    mrs   r2, cpsr            @ flags of the add
    mov   r3, #0
    subs  r3, r3, #1          @ r3=0xFFFFFFFF, borrow -> C=0
    mrs   r4, cpsr
    mov   r5, #5
    subs  r5, r5, #5          @ 0, Z=1 C=1
    adc   r6, r5, #10         @ 10 + C(1) = 11
    mov   r10, #0x80000001
    movs  r10, r10, rrx       @ C was 1 (from subs) -> r10 = 0xC0000000, C=1
    mrs   r12, cpsr
    mov   r13, #1
    mov   r14, #33
    mov   r13, r13, lsl r14   @ LSL by 33 -> 0
    b     .
    .ltorg
