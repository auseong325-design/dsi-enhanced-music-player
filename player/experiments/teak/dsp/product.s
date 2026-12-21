// Signed A0L * A1L -> A0. Preserve Y0. BlocksDS LLVM Teak generates
// these two instructions for the low half of a product, but the integrated
// assembler doesn't parse their mnemonics and the C backend won't select
// a full-width multiply. Keep the high half instead of sign-extending A0L.
.text
.globl product
.type product,@function
product:
    push y0
    mov a0l, y0
    .short 0x805b   // mpy y0, a1l
    .short 0x5b0b   // mov p0, a0
    pop y0
    ret always
