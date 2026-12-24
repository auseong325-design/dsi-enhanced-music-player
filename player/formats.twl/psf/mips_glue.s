// The way in and out of translated code.
//   r4-r10  cache of emulated registers, empty between blocks
//   r11     psx_t       r12  RAM       r3  cycles left
//   r0, r1, r2, lr      scratch
#ifdef __arm__
#include "psx.h"
    .syntax unified
    .arm
    .cpu arm946e-s
    .section .text.mips_glue, "ax", %progbits

// uint32_t mips_enter(psx_t *p, void *entry)
    .global mips_enter
    .type mips_enter, %function
    .balign 32
mips_enter:
    push    {r3-r11, lr}                // The place of r3 keeps a return address
    mov     r11, r0
    ldr     r12, [r11, #P_RAM]
    ldr     r3, [r11, #P_CYCLES]
    bx      r1

// r0: address of the next instruction
    .global mips_fail
mips_fail:                              // The interpreter takes the rest of the block
    mov     r1, #2
    b       1f
    .global mips_punt
mips_punt:                              // The interpreter takes the next one
    mov     r1, #1
    b       1f
leave:
    mov     r1, #0
1:  str     r0, [r11, #P_PC]
    str     r3, [r11, #P_CYCLES]
    mov     r0, r1
    pop     {r3-r11, pc}

// End of a block that is not linked yet, or out of time. lr points to the key,
// three words after the branch to patch.
    .global mips_edge
mips_edge:
    cmp     r3, #0
    ble     leave
    mov     r2, lr
    b       resolve

// To the address in r0. The cost is paid.
    .global mips_jump
mips_jump:
    cmp     r3, #0
    ble     leave
    ldr     r2, [r11, #P_JUMP]
    eor     r1, r0, r0, lsr #M_JUMP_BITS
    mov     r1, r1, lsl #(32 - M_JUMP_BITS - 2)
    add     r2, r2, r1, lsr #(32 - M_JUMP_BITS - 3)
    bic     r2, r2, #6
    ldmia   r2, {r1, lr}
    cmp     r1, r0
    bxeq    lr
    mov     r2, #0
resolve:
    // void *mips_resolve(mips_t *t, uint32_t key, uint32_t *site)
    mov     r4, r0
    str     r3, [r11, #P_CYCLES]
    mov     r1, r0
    ldr     r0, [r11, #P_TRANS]
    bl      mips_resolve
    movs    lr, r0
    mov     r0, r4
    ldr     r3, [r11, #P_CYCLES]
    ldr     r12, [r11, #P_RAM]
    bxne    lr
    b       leave

// Memory outside of the RAM, or a write that somebody watches. r0: address,
// r1: value
    .macro  outside name, size, target
    .global \name
\name:
    str     lr, [sp]
    str     r3, [r11, #P_CYCLES]
    .ifc    \target, psx_read_slow
    mov     r2, #\size
    .else
    mov     r2, r1
    mov     r3, #\size
    .endif
    mov     r1, r0
    mov     r0, r11
    bl      \target
    ldr     r3, [r11, #P_CYCLES]
    ldr     r12, [r11, #P_RAM]
    ldr     pc, [sp]
    .endm

    outside mips_read32, 4, psx_read_slow
    outside mips_read16, 2, psx_read_slow
    outside mips_read8, 1, psx_read_slow
    outside mips_write32, 4, psx_write_slow
    outside mips_write16, 2, psx_write_slow
    outside mips_write8, 1, psx_write_slow

// Parts of words: r0 address, r1 register, r2 opcode. Returns the register.
    .global mips_part
mips_part:
    str     lr, [sp]
    str     r3, [r11, #P_CYCLES]
    mov     r3, r2
    mov     r2, r1
    mov     r1, r0
    mov     r0, r11
    bl      mips_word_part
    ldr     r3, [r11, #P_CYCLES]
    ldr     r12, [r11, #P_RAM]
    ldr     pc, [sp]

// r0 / r1, r2: signed. Returns the quotient and the rest.
    .global mips_divide
mips_divide:
    str     lr, [sp]
    str     r3, [r11, #P_CYCLES]
    bl      mips_quotient
    ldr     r3, [r11, #P_CYCLES]
    ldr     r12, [r11, #P_RAM]
    ldr     pc, [sp]
    .size mips_enter, . - mips_enter
#endif
