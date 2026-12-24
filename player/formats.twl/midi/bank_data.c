// The built-in bank, see README.md and tools/gen_bank.py.
#ifdef MUSIC_NTR
#define BANK "bank_ds.bin"
#else
#define BANK "bank_dsi.bin"
#endif

__asm__(
    ".section .rodata.midi_bank, \"a\"\n"
    ".balign 4\n"
    ".global midi_bank\n"
    "midi_bank:\n"
    ".incbin \"" MIDI_DIR BANK "\"\n"
    ".global midi_bank_end\n"
    "midi_bank_end:\n"
    ".balign 4\n"
    ".previous\n");
