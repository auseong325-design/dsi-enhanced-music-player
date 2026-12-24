# Game Boy Advance music

Plays .gsf and .minigsf files. All code here is our own, written from the public descriptions in GBATEK and of the PSF
container. `../psf/container.c` and `../psf/unpack.c` read the container.

- `gsf.c`: the decoder: opening, tags, length, seeks.
- `gba.c`, `bios.c`: memory, interrupts, timers, DMA and system calls. There is no BIOS image.
- `trans.c`, `glue.s`: translate the program to ARMv5TE. `arm7.c` interprets it on a host, and what is rare on the console.
- `sound.c`: the four tone generators and the two sample channels, with band-limited steps.
- `mp2k.c`, `mix.s`: a mixer at the output rate for the usual sound driver of Nintendo's development kit. It has to
  predict the original one while the file opens. Drivers that differ are emulated as they are.
- `kernels.py` makes `kernels.c` and `kernels.h`.

The mixer keeps its working data in the memory without cache misses (`fast_take` in `codecs/helix`) while no other
decoder has it, and in the heap otherwise. The result is the same.

Limits: data of the cartridge up to 6.25 MiB on the DSi and 1 MiB on the DS. The tests use programs assembled by
`tests/formats/test_gsf.py`, not music of games.
