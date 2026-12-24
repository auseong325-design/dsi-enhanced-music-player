@ The usual instructions of the 6502 (HUC 0) and the HuC6280 (HUC 1) for
@ ARMv5TE. They do what Nes_Cpu::run() and Hes_Cpu::run() do, which are
@ Copyright (C) 2003-2006 Shay Green and under the LGPL 2.1 or later, as is this
@ file (LICENSE). Whatever is rare goes back to them: they do that one
@ instruction and call again.
@
@ void run(state *s, uint8_t *ram)
@
@ Every opcode has its line of 8 instructions in the cache, so that no table is
@ needed. The order spreads those that are often used together.
    .arch armv5te
    .syntax unified
    .arm
    .text

@ Offsets in the state: three tables of pages, then the registers.
    .equ READS, PAGES * 4
    .equ WRITES, PAGES * 8
    .equ REGS, PAGES * 12
    .equ TIME, REGS + 24
    .equ STACK, REGS + 28
    .equ OVER, REGS + 32                @ Bit 7: the overflow flag
    .equ SELF, REGS + 36                @ What the C++ functions want
    .equ STATUS, REGS + 40
    .equ BUSY, REGS + 44
    .equ BANKS, BUSY + 16

prog .req r4                            @ The program counter in the upper half
acc  .req r5
ix   .req r6
iy   .req r7
nz   .req r8                            @ Zero if the low byte is, negative by bit 7 or 15
cy   .req r9                            @ Bit 8
time .req r10
ram  .req r11
map  .req r12
base .req lr
at   .req r1                            @ The instruction
low  .req r2                            @ Its second byte

@ Clocks: those of the HuC6280 or the 6502.
    .macro CLOCKS op, huc, nes
    .if HUC
    \op     time, time, #\huc
    .else
    \op     time, time, #\nes
    .endif
    .endm
@ Goes on with the instruction len bytes further.
    .macro NEXT len, huc, nes
    .if \len
    add     prog, prog, #\len << 16
    .endif
    CLOCKS  adds, \huc, \nes
    b       next
    .endm

@ Addresses, to r0. Where an index leads to the next page, low is above 255 then.
    .macro ABS
    ldrb    r0, [at, #2]
    orr     r0, low, r0, lsl #8
    .endm
    .macro ABSI index
    ldrb    r0, [at, #2]
    add     low, low, \index
    add     r0, low, r0, lsl #8
    .endm
    .macro INDX
    add     r0, low, ix
    add     r3, r0, #1
    and     r0, r0, #255
    and     r3, r3, #255
    ldrb    r0, [ram, r0]
    ldrb    r3, [ram, r3]
    mov     low, #256
    orr     r0, r0, r3, lsl #8
    .endm
    .macro INDY
    add     r3, low, #1
    ldrb    low, [ram, low]
    and     r3, r3, #255
    ldrb    r3, [ram, r3]
    add     low, low, iy
    add     r0, low, r3, lsl #8
    .endm
    .macro IND
    add     r3, low, #1
    ldrb    r0, [ram, low]
    and     r3, r3, #255
    ldrb    r3, [ram, r3]
    orr     r0, r0, r3, lsl #8
    .endm
    .macro ZPI index
    add     low, low, \index
    and     low, low, #255
    .endm

@ Reads r0 from the memory at r0. The 6502 needs a clock more for the next page.
    .macro READ
    mov     r3, r0, lsr #SHIFT
    add     r3, map, r3, lsl #2
    ldr     r3, [r3, #READS]
    cmp     r3, #0
    beq     leave
    ldrb    r0, [r3, r0]
    .if !HUC
    add     time, time, low, lsr #8
    .endif
    .endm

@ What is done with a value. Changes r0 and r3.
    .macro do_adc of
    and     r3, cy, #0x100
    add     r3, \of, r3, lsr #8
    eor     r0, \of, acc
    add     cy, acc, r3
    eor     r3, cy, acc
    bic     r3, r3, r0
    str     r3, [map, #OVER]
    mov     nz, cy
    and     acc, cy, #255
    .endm
    .macro do_sbc of
    eor     low, \of, #255
    do_adc  low
    .endm
    .macro do_ora of
    orr     acc, acc, \of
    mov     nz, acc
    .endm
    .macro do_and of
    and     acc, acc, \of
    mov     nz, acc
    .endm
    .macro do_eor of
    eor     acc, acc, \of
    mov     nz, acc
    .endm
    .macro do_lda of
    mov     nz, \of
    mov     acc, \of
    .endm
    .macro do_ldx of
    mov     nz, \of
    mov     ix, \of
    .endm
    .macro do_ldy of
    mov     nz, \of
    mov     iy, \of
    .endm
    .macro COMPARE reg, of
    sub     nz, \reg, \of
    mvn     cy, nz
    and     nz, nz, #255
    .endm
    .macro do_cmp of
    COMPARE acc, \of
    .endm
    .macro do_cpx of
    COMPARE ix, \of
    .endm
    .macro do_cpy of
    COMPARE iy, \of
    .endm
    .macro do_bit of
    mov     r3, \of, lsl #1
    str     r3, [map, #OVER]
    mov     nz, \of
    tst     nz, acc
    moveq   nz, nz, lsl #8
    .endm

@ What is done with r3 in the memory, to nz. Changes r0.
    .macro do_asl
    mov     cy, r3, lsl #1
    mov     nz, cy
    .endm
    .macro do_rol
    and     r0, cy, #0x100
    mov     cy, r3, lsl #1
    orr     nz, cy, r0, lsr #8
    .endm
    .macro do_lsr
    mov     cy, r3, lsl #8
    mov     nz, r3, lsr #1
    .endm
    .macro do_ror
    and     r0, cy, #0x100
    mov     cy, r3, lsl #8
    mov     nz, r3, lsr #1
    orr     nz, nz, r0, lsr #1
    .endm
    .macro do_inc
    add     nz, r3, #1
    .endm
    .macro do_dec
    sub     nz, r3, #1
    .endm

@ The parts of an instruction with a value that are not in its line.
    .macro ENDS what, long=0
\what\()_far:
    READ
    \what   r0
    NEXT    3, 5, 4
\what\()_ind:
    READ
    \what   r0
    NEXT    2, 7, 5
    .if \long
\what\()_long:
    \what   r0
    cmp     time, #0
    b       next
    .endif
    .endm
    .macro IMM what, long=0
    .if \long
    mov     r0, low
    add     prog, prog, #2 << 16
    CLOCKS  add, 2, 2
    b       \what\()_long
    .else
    \what   low
    NEXT    2, 2, 2
    .endif
    .endm
    .macro ZP what, long=0
    ldrb    r0, [ram, low]
    .if \long
    add     prog, prog, #2 << 16
    CLOCKS  add, 4, 3
    b       \what\()_long
    .else
    \what   r0
    NEXT    2, 4, 3
    .endif
    .endm
    .macro ZPINDEX what, index, long=0
    ZPI     \index
    ldrb    r0, [ram, low]
    .if \long
    add     prog, prog, #2 << 16
    CLOCKS  add, 4, 4
    b       \what\()_long
    .else
    \what   r0
    NEXT    2, 4, 4
    .endif
    .endm

@ The eight or nine forms of an instruction. Sets "found" if this is one.
    .macro FORMS op, what, first, long=0
    .if \op == (\first + 8)
    IMM     \what, \long
    .set    found, 1
    .elseif \op == (\first + 4)
    ZP      \what, \long
    .set    found, 1
    .elseif \op == (\first + 0x14)
    ZPINDEX \what, ix, \long
    .set    found, 1
    .elseif \op == (\first + 0x0C)
    ABS
    b       \what\()_far
    .set    found, 1
    .elseif \op == (\first + 0x1C)
    ABSI    ix
    b       \what\()_far
    .set    found, 1
    .elseif \op == (\first + 0x18)
    ABSI    iy
    b       \what\()_far
    .set    found, 1
    .elseif \op == \first
    b       \what\()_indx
    .set    found, 1
    .elseif \op == (\first + 0x10)
    INDY
    b       \what\()_ind
    .set    found, 1
    .elseif HUC && \op == (\first + 0x11)
    IND
    b       \what\()_ind
    .set    found, 1
    .endif
    .endm

@ An instruction that changes memory.
    .macro CHANGE op, what, first
    .if \op == \first
\what\()_zp:
    ldrb    r3, [ram, low]
    \what
    strb    nz, [ram, low]
    .ifc \what, do_ror
    add     prog, prog, #2 << 16
    b       clocks_6_5
    .else
    NEXT    2, 6, 5
    .endif
    .set    found, 1
    .elseif \op == (\first + 0x10)
    ZPI     ix
    CLOCKS  add, 0, 1
    b       \what\()_zp
    .set    found, 1
    .elseif \op == (\first + 0x08)
    ABS
    b       \what\()_far
    .set    found, 1
    .elseif \op == (\first + 0x18)
    ABSI    ix
    mov     low, #256
    b       \what\()_far
    .set    found, 1
    .endif
    .endm
    .macro CHANGES what
\what\()_far:
    mov     r3, r0, lsr #SHIFT
    add     r3, map, r3, lsl #2
    ldr     at, [r3, #WRITES]
    cmp     at, #0
    beq     leave
    ldrb    r3, [at, r0]!
    \what
    .if !HUC
    add     time, time, low, lsr #8
    .endif
    strb    nz, [at]
    NEXT    3, 7, 6
    .endm

@ Stores a register: opcodes for the zero page, with an index, and further away.
    .macro STORE op, reg, zp, zpi, far, index
    .if \op == \zp
    strb    \reg, [ram, low]
    NEXT    2, 4, 3
    .set    found, 1
    .elseif \op == \zpi
    ZPI     \index
    strb    \reg, [ram, low]
    NEXT    2, 4, 4
    .set    found, 1
    .elseif \op == \far
    ABS
    add     prog, prog, #3 << 16
    CLOCKS  add, 5, 4
    b       \reg\()_store
    .set    found, 1
    .endif
    .endm
@ After the clocks, so that chips see the right time.
    .macro STORES reg
\reg\()_store:
    mov     r3, r0, lsr #SHIFT
    add     r3, map, r3, lsl #2
    ldr     r3, [r3, #WRITES]
    mov     low, \reg
    cmp     r3, #0
    beq     outside
    strb    low, [r3, r0]
    cmp     time, #0
    b       next
    .endm

    .macro STEP reg, n
    add     nz, \reg, #\n
    and     \reg, nz, #255
    NEXT    1, 2, 2
    .endm
    .macro MOVE to, from
    mov     nz, \from
    mov     \to, \from
    NEXT    1, 2, 2
    .endm
    .macro PUSH reg
    ldr     r3, [map, #STACK]
    sub     r3, r3, #1
    orr     r3, r3, #0x100
    strb    \reg, [ram, r3]
    str     r3, [map, #STACK]
    NEXT    1, 3, 3
    .endm
    .macro PULL reg
    ldr     r3, [map, #STACK]
    ldrb    nz, [ram, r3]
    sub     r3, r3, #0xff
    orr     r3, r3, #0x100
    str     r3, [map, #STACK]
    mov     \reg, nz
    b       pulled
    .endm
    .macro SWAP one, two
    mov     r3, \one
    mov     \one, \two
    mov     \two, r3
    NEXT    1, 3, 3
    .endm
    .macro BRANCH if
    b\if    taken
    NEXT    2, 2, 2
    .endm

    .macro HANDLER op
    .set    found, 0
    .if (\op & 3) == 1 || (HUC && (\op & 0x1f) == 0x12)
    FORMS   \op, do_ora, 0x01
    FORMS   \op, do_and, 0x21
    FORMS   \op, do_eor, 0x41
    FORMS   \op, do_adc, 0x61, 1
    FORMS   \op, do_lda, 0xa1
    FORMS   \op, do_cmp, 0xc1, 1
    FORMS   \op, do_sbc, 0xe1, 1
    .endif
    .if (\op & 7) == 6
    CHANGE  \op, do_asl, 0x06
    CHANGE  \op, do_rol, 0x26
    CHANGE  \op, do_lsr, 0x46
    CHANGE  \op, do_ror, 0x66
    CHANGE  \op, do_dec, 0xc6
    CHANGE  \op, do_inc, 0xe6
    .endif
    STORE   \op, acc, 0x85, 0x95, 0x8d, ix
    STORE   \op, ix, 0x86, 0x96, 0x8e, iy
    STORE   \op, iy, 0x84, 0x94, 0x8c, ix
    .if found

    .elseif \op == 0x9d                 @ STA abs,X
    ABSI    ix
    add     prog, prog, #3 << 16
    CLOCKS  add, 5, 5
    b       acc_store
    .elseif \op == 0x99                 @ STA abs,Y
    ABSI    iy
    add     prog, prog, #3 << 16
    CLOCKS  add, 5, 5
    b       acc_store
    .elseif \op == 0x91                 @ STA (zp),Y
    INDY
    b       acc_store_ind
    .elseif \op == 0x81                 @ STA (zp,X)
    b       acc_store_indx
    .elseif HUC && \op == 0x92          @ STA (zp)
    IND
    b       acc_store_ind

    .elseif \op == 0xa2
    IMM     do_ldx
    .elseif \op == 0xa6
    ZP      do_ldx
    .elseif \op == 0xb6
    ZPINDEX do_ldx, iy
    .elseif \op == 0xae
    ABS
    b       do_ldx_far
    .elseif \op == 0xbe
    ABSI    iy
    b       do_ldx_far
    .elseif \op == 0xa0
    IMM     do_ldy
    .elseif \op == 0xa4
    ZP      do_ldy
    .elseif \op == 0xb4
    ZPINDEX do_ldy, ix
    .elseif \op == 0xac
    ABS
    b       do_ldy_far
    .elseif \op == 0xbc
    ABSI    ix
    b       do_ldy_far
    .elseif \op == 0xe0
    IMM     do_cpx
    .elseif \op == 0xe4
    ZP      do_cpx
    .elseif \op == 0xec
    ABS
    b       do_cpx_far
    .elseif \op == 0xc0
    IMM     do_cpy
    .elseif \op == 0xc4
    ZP      do_cpy
    .elseif \op == 0xcc
    ABS
    b       do_cpy_far
    .elseif \op == 0x24
    ZP      do_bit, 1
    .elseif \op == 0x2c
    ABS
    b       do_bit_far

    .elseif \op == 0xe8
    STEP    ix, 1
    .elseif \op == 0xc8
    STEP    iy, 1
    .elseif \op == 0xca
    STEP    ix, -1
    .elseif \op == 0x88
    STEP    iy, -1
    .elseif \op == 0xaa
    MOVE    ix, acc
    .elseif \op == 0xa8
    MOVE    iy, acc
    .elseif \op == 0x8a
    MOVE    acc, ix
    .elseif \op == 0x98
    MOVE    acc, iy
    .elseif \op == 0x9a                 @ TXS
    add     r3, ix, #1
    orr     r3, r3, #0x100
    str     r3, [map, #STACK]
    NEXT    1, 2, 2
    .elseif \op == 0xba                 @ TSX
    ldr     r3, [map, #STACK]
    sub     r3, r3, #1
    and     nz, r3, #255
    mov     ix, nz
    NEXT    1, 2, 2
    .elseif \op == 0x48
    PUSH    acc
    .elseif \op == 0x68
    PULL    acc
    .elseif \op == 0x18                 @ CLC
    mov     cy, #0
    NEXT    1, 2, 2
    .elseif \op == 0x38                 @ SEC
    mvn     cy, #0
    NEXT    1, 2, 2
    .elseif \op == 0xb8                 @ CLV
    mov     r3, #0
    str     r3, [map, #OVER]
    NEXT    1, 2, 2
    .elseif \op == 0xd8 || \op == 0xea  @ CLD: the decimal mode is off here. NOP
    NEXT    1, 2, 2

    .elseif \op == 0x0a                 @ ASL A
    mov     cy, acc, lsl #1
    mov     nz, cy
    and     acc, cy, #255
    NEXT    1, 2, 2
    .elseif \op == 0x2a                 @ ROL A
    and     r0, cy, #0x100
    mov     cy, acc, lsl #1
    orr     nz, cy, r0, lsr #8
    and     acc, nz, #255
    NEXT    1, 2, 2
    .elseif \op == 0x4a                 @ LSR A
    mov     cy, acc, lsl #8
    mov     acc, acc, lsr #1
    mov     nz, acc
    NEXT    1, 2, 2
    .elseif \op == 0x6a                 @ ROR A
    and     r0, cy, #0x100
    mov     cy, acc, lsl #8
    mov     acc, acc, lsr #1
    orr     acc, acc, r0, lsr #1
    mov     nz, acc
    NEXT    1, 2, 2

    .elseif \op == 0xf0                 @ BEQ
    tst     nz, #255
    BRANCH  eq
    .elseif \op == 0xd0                 @ BNE
    tst     nz, #255
    BRANCH  ne
    .elseif \op == 0x10                 @ BPL
    orr     r3, nz, nz, lsr #8
    tst     r3, #0x80
    BRANCH  eq
    .elseif \op == 0x30                 @ BMI
    orr     r3, nz, nz, lsr #8
    tst     r3, #0x80
    BRANCH  ne
    .elseif \op == 0x90                 @ BCC
    tst     cy, #0x100
    BRANCH  eq
    .elseif \op == 0xb0                 @ BCS
    tst     cy, #0x100
    BRANCH  ne
    .elseif \op == 0x50                 @ BVC
    ldr     r3, [map, #OVER]
    tst     r3, #0x80
    BRANCH  eq
    .elseif \op == 0x70                 @ BVS
    ldr     r3, [map, #OVER]
    tst     r3, #0x80
    BRANCH  ne

    .elseif \op == 0x4c                 @ JMP
    ldrb    r0, [at, #2]
    mov     r3, low, lsl #16
    orr     r3, r3, r0, lsl #24
    .if HUC
    b       jump
    .else
    mov     prog, r3
    NEXT    0, 4, 3
    .endif
    .elseif \op == 0x20                 @ JSR
    ldrb    r0, [at, #2]
    add     prog, prog, #2 << 16
    b       call
    .elseif \op == 0x60                 @ RTS
    ldr     r3, [map, #STACK]
    ldrb    prog, [ram, r3]
    sub     r0, r3, #0xff
    orr     r0, r0, #0x100
    ldrb    r0, [ram, r0]
    sub     r3, r3, #0xfe
    mov     prog, prog, lsl #16
    b       back

@ Only the HuC6280.
    .elseif HUC && (\op == 0x03 || \op == 0x13 || \op == 0x23)      @ ST0, ST1, ST2
    mov     r0, #0x80000
    .if \op != 0x03
    orr     r0, r0, #(\op >> 4) + 1
    .endif
    add     prog, prog, #2 << 16
    add     time, time, #4
    b       outside
    .elseif HUC && (\op == 0x58 || \op == 0x78)    @ CLI, SEI
    ldr     at, [map, #STATUS]
    add     prog, prog, #1 << 16
    add     time, time, #2
    .if \op == 0x58
    bic     at, at, #4
    .else
    orr     at, at, #4
    .endif
    b       flags
    .elseif HUC && \op == 0x40          @ RTI
    ldr     r3, [map, #STACK]
    add     time, time, #7
    ldrb    at, [ram, r3]
    sub     r0, r3, #0xff
    orr     r0, r0, #0x100
    ldrb    prog, [ram, r0]
    b       return
    .elseif HUC && \op == 0x6c          @ JMP (abs)
    ABS
    b       jump_ind
    .elseif HUC && \op == 0x7c          @ JMP (abs,X)
    ABSI    ix
    b       jump_ind
    .elseif HUC && \op == 0x43          @ TMA: the last of the pages named
    clz     r3, low
    rsbs    r3, r3, #31
    bmi     leave
    add     r3, r3, map
    ldrb    acc, [r3, #BANKS]
    NEXT    2, 4, 4
    .elseif HUC && \op == 0x53          @ TAM
    add     prog, prog, #2 << 16
    add     time, time, #5
    b       pages
    .elseif HUC && \op == 0x44          @ BSR
    mov     r3, low, lsl #24
    add     r3, prog, r3, asr #8
    add     r3, r3, #2 << 16
    mov     low, r3, lsr #16
    mov     r0, low, lsr #8
    and     low, low, #255
    add     prog, prog, #1 << 16
    b       call_near
    .elseif HUC && \op == 0x80          @ BRA
    b       taken
    .elseif HUC && \op == 0x1a
    STEP    acc, 1
    .elseif HUC && \op == 0x3a
    STEP    acc, -1
    .elseif HUC && \op == 0xda
    PUSH    ix
    .elseif HUC && \op == 0x5a
    PUSH    iy
    .elseif HUC && \op == 0xfa
    PULL    ix
    .elseif HUC && \op == 0x7a
    PULL    iy
    .elseif HUC && \op == 0x02
    SWAP    ix, iy
    .elseif HUC && \op == 0x22
    SWAP    acc, ix
    .elseif HUC && \op == 0x42
    SWAP    acc, iy
    .elseif HUC && \op == 0x62
    mov     acc, #0
    NEXT    1, 2, 2
    .elseif HUC && \op == 0x82
    mov     ix, #0
    NEXT    1, 2, 2
    .elseif HUC && \op == 0xc2
    mov     iy, #0
    NEXT    1, 2, 2
    .elseif HUC && (\op == 0x64 || \op == 0x74)     @ STZ
    .if \op == 0x74
    ZPI     ix
    .endif
    mov     r3, #0
    strb    r3, [ram, low]
    NEXT    2, 4, 4
    .elseif HUC && (\op == 0x9c || \op == 0x9e)
    .if \op == 0x9e
    ABSI    ix
    .else
    ABS
    .endif
    add     prog, prog, #3 << 16
    add     time, time, #5
    b       zero_store
    .elseif HUC && \op == 0x89
    IMM     do_bit, 1
    .elseif HUC && \op == 0x34
    ZPINDEX do_bit, ix, 1
    .elseif HUC && (\op & 0x8f) == 0x07             @ RMB
    ldrb    r3, [ram, low]
    bic     r3, r3, #1 << (\op >> 4)
    strb    r3, [ram, low]
    NEXT    2, 7, 7
    .elseif HUC && (\op & 0x8f) == 0x87             @ SMB
    ldrb    r3, [ram, low]
    orr     r3, r3, #1 << (\op >> 4 & 7)
    strb    r3, [ram, low]
    NEXT    2, 7, 7
    .elseif HUC && (\op & 15) == 15 && \op != 0xff  @ BBR, BBS
    ldrb    r3, [ram, low]
    ldrb    r0, [at, #2]
    tst     r3, #1 << (\op >> 4 & 7)
    .if \op < 0x80
    beq     taken_bit
    .else
    bne     taken_bit
    .endif
    NEXT    3, 4, 4

    .else
    b       leave
    .endif
    .endm

    .p2align 5
    .global RUN
    .type RUN, %function
RUN:
    stmfd   sp!, {r0-r11, lr}           @ The first two are for map and base
    sub     sp, sp, #4
    mov     map, r0
    mov     ram, r1
    add     r3, map, #REGS
    ldmia   r3, {r4-r10}
    adr     base, places
    str     map, [sp]
    str     base, [sp, #4]
    cmp     time, #0
    b       next
leave:
    add     r3, map, #REGS
    stmia   r3, {r4-r10}
    add     sp, sp, #20
    ldmfd   sp!, {r4-r11, pc}

    .p2align 5
places:
    .set    place, 0
    .rept 256
    .org    places + place * 32
    .set    opcode, place ^ (place >> 5)
    HANDLER opcode
    .set    place, place + 1
    .endr
    .org    places + 256 * 32

@ The next instruction, after the flags of the time.
next:
    mov     at, prog, lsr #16 + SHIFT
    ldr     at, [map, at, lsl #2]
    bpl     leave
    ldrb    r0, [at, prog, lsr #16]!
    ldrb    low, [at, #1]
    eor     r0, r0, r0, lsr #5
    add     pc, base, r0, lsl #5

    .if HUC
@ A short way back may wait for an interrupt: that is for the C++ part, unless
@ it has seen this one before.
taken:
    add     r0, prog, #2 << 16
    cmp     low, #0xf0
    mov     r3, low, lsl #24
    add     r3, r0, r3, asr #8
    bhs     1f
    mov     prog, r3
    NEXT    0, 4, 4
1:  mov     low, r0, lsr #16
    and     at, low, #7
    add     at, map, at, lsl #1
    ldrh    at, [at, #BUSY]
    cmp     at, low
    bne     leave
    mov     prog, r3
    NEXT    0, 4, 4
taken_bit:
    cmp     r0, #0xf0
    mov     r3, r0, lsl #24
    bhs     leave
    add     prog, prog, r3, asr #8
    NEXT    3, 6, 6
jump:
    sub     r0, r3, prog                @ From 13 bytes back to 3 further
    add     r0, r0, #13 << 16
    cmp     r0, #16 << 16
    blo     leave
    mov     prog, r3
    NEXT    0, 4, 4
    .else
taken:
    add     prog, prog, #2 << 16
    mov     r3, low, lsl #24
    add     r3, prog, r3, asr #8
    eor     r0, r3, prog
    tst     r0, #1 << 24
    addne   time, time, #1
    mov     prog, r3
    NEXT    0, 3, 3
    .endif

clocks_6_5:
    NEXT    0, 6, 5
pulled:
    NEXT    1, 4, 4
back:
    orr     r3, r3, #0x100
    str     r3, [map, #STACK]
    orr     prog, prog, r0, lsl #24
    NEXT    1, 7, 6

    .if HUC
call_near:
    add     time, time, #8 - 7
    .endif
@ Calls low and r0. The address before that of the return is prog.
call:
    ldr     r3, [map, #STACK]
    mov     at, prog, lsr #24
    sub     r3, r3, #1
    orr     r3, r3, #0x100
    strb    at, [ram, r3]
    sub     r3, r3, #1
    orr     r3, r3, #0x100
    mov     at, prog, lsr #16
    strb    at, [ram, r3]
    str     r3, [map, #STACK]
    mov     prog, low, lsl #16
    orr     prog, prog, r0, lsl #24
    NEXT    0, 7, 6

acc_store_indx:
    INDX
acc_store_ind:
    add     prog, prog, #2 << 16
    CLOCKS  add, 7, 6
    STORES  acc
@ Writes low to r0 where no memory is.
outside:
    str     time, [map, #TIME]
    mov     r1, r0
    ldr     r0, [map, #SELF]
    bl      OUTSIDE
    ldmia   sp, {map, base}
    ldr     time, [map, #TIME]
    cmp     time, #0
    b       next
    STORES  ix
    STORES  iy

    ENDS    do_lda
    ENDS    do_adc, 1
    ENDS    do_cmp, 1
    ENDS    do_and
    ENDS    do_ora
    ENDS    do_sbc, 1
    ENDS    do_eor
    ENDS    do_ldx
    ENDS    do_ldy
    ENDS    do_cpx
    ENDS    do_cpy
    ENDS    do_bit, 1
    CHANGES do_inc
    CHANGES do_dec
    CHANGES do_asl
    CHANGES do_rol
    CHANGES do_lsr
    CHANGES do_ror
    .irp what, do_ora, do_and, do_eor, do_adc, do_lda, do_cmp, do_sbc
\what\()_indx:
    INDX
    b       \what\()_ind
    .endr

    .if HUC
jump_ind:
    mov     r3, r0, lsr #SHIFT
    ldr     r3, [map, r3, lsl #2]
    ldrb    low, [r3, r0]!
    ldrb    r3, [r3, #1]
    mov     prog, low, lsl #16
    orr     prog, prog, r3, lsl #24
    NEXT    0, 7, 7
pages:
    ldr     r0, [map, #SELF]
    mov     r1, low
    mov     r2, acc
    bl      hes_pages
    ldmia   sp, {map, base}
    cmp     time, #0
    b       next
zero_store:
    mov     r3, r0, lsr #SHIFT
    add     r3, map, r3, lsl #2
    ldr     r3, [r3, #WRITES]
    mov     low, #0
    cmp     r3, #0
    beq     outside
    strb    low, [r3, r0]
    cmp     time, #0
    b       next
return:
    sub     r0, r3, #0xfe
    orr     r0, r0, #0x100
    ldrb    r0, [ram, r0]
    sub     r3, r3, #0xfd
    orr     r3, r3, #0x100
    str     r3, [map, #STACK]
    mov     prog, prog, lsl #16
    orr     prog, prog, r0, lsl #24
    mov     r3, at, lsl #1
    str     r3, [map, #OVER]
    mvn     nz, at
    and     nz, nz, #2
    mov     cy, at, lsl #8
    orr     nz, nz, cy
    orr     at, at, #0x100
@ Sets the flags for the interrupts and the decimal mode.
flags:
    str     time, [map, #TIME]
    ldr     r0, [map, #SELF]
    bl      hes_flags
    ldmia   sp, {map, base}
    ldr     r0, [map, #STATUS]
    ldr     time, [map, #TIME]
    tst     r0, #8
    bne     leave
    cmp     time, #0
    b       next
    .endif
    .size   RUN, . - RUN
