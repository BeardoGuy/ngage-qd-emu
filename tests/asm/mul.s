    .include "vectors.inc"
start:
    ldr   r0, =0xFFFFFFFE           @ -2
    mov   r1, #3
    mul   r2, r0, r1                @ 0xFFFFFFFA
    umull r3, r4, r0, r1            @ 0x2_FFFFFFFA
    smull r5, r6, r0, r1            @ -6 : 0xFFFFFFFF_FFFFFFFA
    mov   r7, #1
    mov   r8, #0
    umlal r7, r8, r0, r1            @ 0x2_FFFFFFFB
    b     .
    .ltorg
