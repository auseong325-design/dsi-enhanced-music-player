# PlayStation music

Plays .psf and .minipsf files of the first PlayStation. All code here is our own, written from the public descriptions
in psx-spx and of the PSF container.

- `psf.c`: the decoder: opening, tags, length, seeks. `container.c`, `unpack.c`: the packed program, its libraries and tags.
- `mips.c`, `mips_glue.s`: translate the program to ARMv5TE. `cpu.c` interprets it on a host, and what is rare on the console.
- `hw.c`, `kernel.c`: memory, counters, DMA, interrupts and the kernel calls that music needs. There is no BIOS image.
- `spu.c`, `spu_mix.s`, `spu_mix.c`: 24 voices with envelopes, noise, modulation and reverb. `gauss.c` has the weights.

The inner loops of the sound chip work in the memory without cache misses (`fast_take` in `codecs/helix`) while no other
decoder has it, and in the heap otherwise. The result is the same. Voices stand still while a seek is muted and catch up
afterwards. With pitch modulation a voice may then be up to a few samples from where it would have been.

DSi only: the program needs up to 2 MiB of memory and the sound chip 512 KiB. PSF2 is not supported. The tests use
programs assembled by `tests/formats/test_psf.py`, not music of games.
