    .include "vectors.inc"
start:
    mov   sp, #0x3000
    adr   r0, tcode + 1
    bx    r0
    .thumb
    .align 2
tcode:
    movs  r1, #200
    lsls  r1, r1, #2               @ 800
    movs  r2, #3
    rsbs  r3, r2, #0                  @ -3
    muls  r2, r1, r2                  @ 2400
    push  {r1, r2, lr}
    pop   {r4, r5}
    add   sp, #4
    bl    sub1
    ldr   r6, =0xCAFEBABE
    adr   r0, back
    bx    r0
sub1:
    movs  r7, #77
    bx    lr
    .align 2
    .ltorg
    .arm
back:
    mov   r12, #1
    b     .
