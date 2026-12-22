    .include "vectors.inc"
@ Page table at 0x4000: section 0 (identity, domain 0, AP=01 priv RW),
@ VA 0x10000000 -> PA 0x00000000 (domain 1, AP=11), VA 0x20000000 -> PA 0
@ (domain 2, domain set to no access).
start:
    ldr   r0, =0x4000
    ldr   r1, =0x00000412           @ section, AP=01, domain 0
    str   r1, [r0]
    ldr   r1, =0x00000C32           @ section, AP=11, domain 1
    str   r1, [r0, #0x400]          @ entry 0x100 -> VA 0x10000000
    ldr   r1, =0x00000C52           @ section, AP=11, domain 2
    str   r1, [r0, #0x800]          @ entry 0x200 -> VA 0x20000000
    mcr   p15, 0, r0, c2, c0, 0     @ TTB
    ldr   r1, =0x00000005           @ D0 client, D1 client, D2 no access
    mcr   p15, 0, r1, c3, c0, 0
    mov   r1, #0
    mcr   p15, 0, r1, c8, c7, 0     @ invalidate TLBs
    mrc   p15, 0, r1, c1, c0, 0
    orr   r1, r1, #1
    mcr   p15, 0, r1, c1, c0, 0     @ MMU on
    ldr   r2, =0x10001000
    ldr   r3, =0x5A5A5A5A
    str   r3, [r2]                  @ PA 0x1000
    ldr   r4, =0x1000
    ldr   r4, [r4]                  @ 0x5A5A5A5A through the identity map
    mov   r9, #0
    ldr   r5, =0x20000000
    ldr   r6, [r5]                  @ domain fault -> FSR 0x29, FAR 0x20000000
    mov   r10, r8                   @ FSR
    mov   r12, r7                   @ FAR
    @ stale TLB: change entry 0x100 to point at PA 0x00100000 (unmapped
    @ for the test bus) without invalidating; the old translation stays.
    ldr   r1, =0x00100C32
    str   r1, [r0, #0x400]
    ldr   r13, [r2]                 @ still 0x5A5A5A5A from the TLB
    b     .
    .ltorg
