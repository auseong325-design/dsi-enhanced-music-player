# Music of consoles and computers with a sound chip

`gme.c` plays nsf, nsfe, gbs, kss, ay, hes, sap and spc. These files hold the program of a game, which runs here.
GYM files go to `../vgm`, whose sound chips all machines but the SNES use.

| Files | From | License |
| --- | --- | --- |
| `gme.c`, `machine.h`, `parts.c` | written for this player | project |
| `Nes_Cpu.*`, `Gb_Cpu.*`, `Kss_Cpu.*`, `Hes_Cpu.*`, `Spc_Cpu.*` | Game_Music_Emu 0.6.6, commit e5088858f504c200a65b798fa9553dabff089458, https://github.com/libgme/game-music-emu, changed | LGPL 2.1 or later, `LICENSE` |
| `blargg_common.h`, `blargg_config.h`, `blargg_endian.h`, `blargg_source.h` | the same, shortened | LGPL 2.1 or later |
| `nsf.cpp`, `gbs.cpp`, `kss.cpp`, `ay.cpp`, `hes.cpp`, `sap.cpp`, `spc.cpp` | written here, memory maps and timing follow the `*_Emu` classes of the same | LGPL 2.1 or later |
| `spc_dsp.*`, `spc_mix.s` | rewritten after `Spc_Dsp` of the same | LGPL 2.1 or later |
| `cpu_6502.h`, `Nes_Cpu_arm.s`, `Hes_Cpu_arm.s` | written here, do what `Nes_Cpu` and `Hes_Cpu` do | LGPL 2.1 or later |

There is no GPL code. Not taken from Game_Music_Emu: its sound chips except that of the SNES, `Blip_Buffer`,
`Fir_Resampler`, the effects, the readers and the YM2612 cores (one of them is from MAME and not free for all uses).

## How it works

- A machine has a processor, up to eight chips and one block of memory with all of its state. A saved state is a copy
  of this block. Up to 12 of them make seeking quick where the song has been already.
- Seeking runs the program without making sound, then some frames with sound for the filters.
- Up to 2 s of silence at the start are left out. 6 s of silence end a song; the machine runs ahead to find this out.
  A number without any sound, as KSS and HES files have them, is over after half a second.
- Lengths and fades come from the file (NSFe `time` and `fade`, AY, SAP `TIME`, ID666 and xid6 of SPC) or from an
  `.m3u` beside it with lines like `file.nsf::NSF,1,title,1:23,,5`. Otherwise a song plays 150 s and fades out in 8 s.
- Loops that only wait are skipped on the PC Engine and the SNES: a processor that comes back to the same place with
  the same registers and memory has nothing to do until the next interrupt or timer.
- The usual instructions of the 6502 and the HuC6280 are in assembly, the rest goes back to C++.
- SPC plays at the 32000 Hz of the machine, everything else at the rate of the output.
- NSF chips are mixed as the NSFe description says, `mixe` chunks change it.

## Changes in the processors

- All: input and output through functions of the machine instead of macros, registers in local variables of the full
  width, addresses wrap at 64 KB.
- `Nes_Cpu`: pages marked as memory or as chips, decimal mode for the Atari, reads that touch a chip once and in order.
- `Gb_Cpu`: the time of each instruction (one for all before), half carry of `DEC`, `ADD SP` and others, flags of `RLCA`
  and its kind.
- `Kss_Cpu`: 16-bit writes and ports reach the chips, `LD A,R` counts. It also runs the AY files.
- `Hes_Cpu`: the clocks of block transfers and flags, pages marked as memory or as chips, loops that only wait.
- `Spc_Cpu`: one array for the memory, ports and timers are looked at only from $00F0 on, timers of the console, waits
  for the sound chip only when a program reads or changes it, loops of any length that only wait.

## Limits

- Files up to 3 MiB, 1200 KiB on the DS.
- KSS and HES do not say how many songs they hold: numbers up to 256 are accepted, and one without music is silent.
- KSS: no Majutushi DAC. The samples of MSX-AUDIO work. HES: ADPCM of the CD unit from memory, not from the disc.
- SAP: types B, C and D; no type R and S. AY: only ZXAYEMUL files.
- SPC: differs from the console if a program runs across the end of the memory, writes the echo over its samples, or
  changes samples between two writes to the sound chip.
- On the DS, FM chips run at two thirds of their rate, see `../vgm/README.md`.
