    .include "vectors.inc"
start:
    mov   r8, #0x11
    mov   r13, #0x1300             @ svc sp
    msr   cpsr_c, #0xD1            @ FIQ mode
    mov   r8, #0x22
    mov   r13, #0x1100
    msr   cpsr_c, #0xD3            @ back to SVC
    mov   r0, r8                   @ 0x11
    mov   r1, r13                  @ 0x1300
    mov   r9, #0
    swi   0x42
    mov   r2, r11                  @ 0x08
    .word 0xE16F3F10               @ clz r3, r0 (ARMv5) -> undefined on ARMv4T
    mov   r4, r11                  @ 0x04
    mov   r5, r9                   @ 2 exceptions
    mrs   r6, cpsr                 @ back in SVC with flags intact
    msr   cpsr_c, #0x10            @ user mode
    mov   r7, #0
    msr   cpsr_c, #0x13            @ ignored in user mode (control field)
    mrs   r7, cpsr                 @ still user: 0x...10
    b     .
