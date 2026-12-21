.section .rodata
.balign 4
.global font12_bin
font12_bin:
.incbin "../arm9/data/font12.bin"
.balign 4
.global font16_bin
font16_bin:
.incbin "../arm9/data/font16.bin"
.section .note.GNU-stack,"",@progbits
