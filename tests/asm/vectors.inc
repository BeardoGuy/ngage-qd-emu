@ Common vector table for CPU tests. Handlers record the exception in r11
@ (vector offset) and count them in r9, then return past the instruction.
    .arm
    .org 0
    b   start
    b   h_und
    b   h_swi
    b   h_pabt
    b   h_dabt
    b   .
    b   h_irq
    b   h_fiq
h_und:  mov r11, #0x04
        add r9, r9, #1
        movs pc, lr
h_swi:  mov r11, #0x08
        add r9, r9, #1
        movs pc, lr
h_pabt: mov r11, #0x0C
        add r9, r9, #1
        subs pc, lr, #4
h_dabt: mov r11, #0x10
        add r9, r9, #1
        mrc p15, 0, r8, c5, c0, 0      @ FSR
        mrc p15, 0, r7, c6, c0, 0      @ FAR
        subs pc, lr, #4                 @ skip the aborting instruction
h_irq:  mov r11, #0x18
        b .
h_fiq:  mov r11, #0x1C
        b .
