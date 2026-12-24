// The way in and out of translated code.
//   r4-r11  emulated r0-r7        r0, r1, r2, lr  scratch
//   r3      cycles left           r12             page table
//   r1      emulated flags at the entry of a block that reads them
// r8 to r14 live in the frame.
#ifdef __arm__
#include "trans.h"
    .syntax unified
    .arm
    .cpu arm946e-s
    .section .text.trans_glue, "ax", %progbits

// void trans_enter(gba_t *g, void *entry, trans_t *t, void *jump)
    .global trans_enter
    .type trans_enter, %function
    .balign 32
trans_enter:
    push    {r4-r11, lr}
    sub     sp, sp, #T_FRAME
    str     r0, [sp, #T_GBA]
    str     r2, [sp, #T_SELF]
    str     r3, [sp, #T_JUMP]
    mov     r2, #0
    str     r2, [sp, #T_PUNT]
    mov     lr, r1
    ldr     r1, [r0, #G_MAP]
    str     r1, [sp, #T_MAP]
    add     r12, r0, #32
    ldmia   r12, {r4-r10}
    add     r12, sp, #T_HIGH
    stmia   r12, {r4-r10}
    ldr     r3, [r0, #G_CYCLES]
    ldr     r12, [r0, #G_PAGE]
    ldr     r1, [r0, #G_CPSR]
    ldmia   r0, {r4-r11}
    bx      lr

// r0: address of the next instruction, bit 0 for Thumb. r1: flags
    .global trans_punt
trans_punt:                     // The interpreter takes the next one
    mrs     r1, cpsr
    str     sp, [sp, #T_PUNT]
trans_leave:
    ldr     lr, [sp, #T_GBA]
    stmia   lr!, {r4-r11}
    add     r2, sp, #T_HIGH
    ldmia   r2, {r4-r10}
    stmia   lr!, {r4-r10}
    bic     r2, r0, #1
    str     r2, [lr], #4
    ldr     r2, [lr]
    and     r1, r1, #0xf0000000
    bic     r2, r2, #0xf0000000
    bic     r2, r2, #0x20
    orr     r2, r2, r1
    tst     r0, #1
    orrne   r2, r2, #0x20
    str     r2, [lr], #4
    str     r3, [lr]
    ldr     r0, [sp, #T_PUNT]
    add     sp, sp, #T_FRAME
    pop     {r4-r11, pc}

// End of a block that is not linked yet, or out of time. lr points to the key,
// three words after the branch to patch.
    .global trans_edge
trans_edge:
    cmp     r3, #0
    ble     trans_leave
    mov     r2, lr
    b       resolve

// To the address in r0, bit 0 for Thumb. The cost is paid.
    .global trans_jump
trans_jump:
    mrs     r1, cpsr
    .global trans_jump_flags
trans_jump_flags:
    cmp     r3, #0
    ble     trans_leave
    ldr     r2, [sp, #T_JUMP]
    eor     lr, r0, r0, lsr #JUMP_BITS
    mov     lr, lr, lsl #(32 - JUMP_BITS - 1)
    add     r2, r2, lr, lsr #(32 - JUMP_BITS - 1 - 2)
    bic     r2, r2, #4
    ldmia   r2, {r2, lr}
    cmp     r2, r0
    bxeq    lr
    mov     r2, #0
resolve:
    // void *trans_resolve(trans_t *t, uint32_t key, uint32_t *patch)
    str     r1, [sp, #T_FLAGS]
    str     r3, [sp, #T_LINK]
    push    {r0, r12}
    ldr     r3, [sp, #(8 + T_GBA)]
    ldr     r12, [sp, #(8 + T_LINK)]
    str     r12, [r3, #G_CYCLES]
    mov     r1, r0
    ldr     r0, [sp, #(8 + T_SELF)]
    bl      trans_resolve
    mov     lr, r0
    pop     {r0, r12}
    ldr     r1, [sp, #T_FLAGS]
    ldr     r3, [sp, #T_LINK]
    cmp     lr, #0
    bxne    lr
    b       trans_leave

// Loads and stores outside of plain memory. r0: address, r1: value.
    .macro  outside name, size, target
    .global \name
\name:
    str     lr, [sp, #T_LINK]
    .ifc    \target, gba_read_slow
    mov     r2, #\size
    .else
    mov     r2, r1
    .endif
    mov     r1, r0
    ldr     r0, [sp, #T_GBA]
    str     r3, [r0, #G_CYCLES]
    .ifc    \target, gba_read_slow
    .else
    mov     r3, #\size
    .endif
    .ifc    \target, gba_read_slow
    bl      gba_read_slow
    .else
    bl      trans_store
    .endif
    ldr     r1, [sp, #T_GBA]
    ldr     r3, [r1, #G_CYCLES]
    ldr     r12, [r1, #G_PAGE]
    ldr     pc, [sp, #T_LINK]
    .endm

    outside trans_read32, 4, gba_read_slow
    outside trans_read16, 2, gba_read_slow
    outside trans_read8, 1, gba_read_slow
    outside trans_write32, 4, trans_store
    outside trans_write16, 2, trans_store
    outside trans_write8, 1, trans_store
    .size trans_enter, . - trans_enter
#endif
