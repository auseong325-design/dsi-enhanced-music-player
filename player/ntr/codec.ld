/* One codec file of the DS player (tools/make_codec.py). BASE comes from the command line. */
SECTIONS
{
    . = BASE;
    __codec_start = .;
    .image :
    {
        KEEP(*(.codec))
        *(.text .text.* .itcm .itcm.*)
        *(.rodata .rodata.* .data.rel.ro .data.rel.ro.*)
        . = ALIGN(4);
        __init_start = .;
        KEEP(*(.preinit_array .preinit_array.* .init_array .init_array.* .ctors .ctors.*))
        __init_end = .;
        . = ALIGN(4);
        *(.data .data.* .twl_data)
        . = ALIGN(32);
    }
    __codec_end = .;
    .bss (NOLOAD) :
    {
        *(.bss .bss.* .twl_bss COMMON)
        . = ALIGN(32);
    }
    __codec_top = .;
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .comment .note* .ARM.attributes .eh_frame*) }
}
ASSERT(__init_start == __init_end, "Codecs have no constructors")
