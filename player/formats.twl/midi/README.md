# MIDI and Recomposer player

Our own code: sequencers for SMF 0/1/2, RIFF MIDI and Recomposer (RCP, R36, G18, G36), a SoundFont 2 reader and a
fixed-point wavetable synthesizer.

- `midi.c`: the decoder: opening, blocks, loops, seeking, channel levels. `seq.c`: the sorted events of a song.
- `smf.c`, `rcp.c`: the file formats. `rcp.c` follows the format description RCPFormat.txt by ValleyBell and compares
  with rcm2smf (MIT) as documentation; no code was taken.
- `synth.c`: channels, controllers, sysex, envelopes, LFOs, voices and their limit. `fx.c`: reverb and chorus.
- `mix.c`, `mix_arm.s`: the inner loops in C (host) and ARM assembly (consoles). Both give the same bits.
- `bank.c`: samples in memory, fitting them into the budget, the built-in bank. `sf2.c`: SoundFonts.
- `tables.c`: written by `tools/gen_tables.py`. `bank_dsi.bin`, `bank_ds.bin`: written by `tools/gen_bank.py`.

A SoundFont takes the place of the built-in bank: `NAME.sf2` next to the song `NAME.mid`, else
`/_dsimusic/soundfont.sf2` on the card of the song. Only what the song plays is loaded, at most 6 MiB (DSi) or 1 MiB (DS).
What does not fit gets a lower rate and shorter loops.

## Third-party data

The built-in banks are derived from MuseScore_General.sf2 0.2 (13 May 2020, SHA-256
ee51d2c4b1525e70f19a45909c4fd7a2e26d91d115fa89dbf5a6bc413d8b9bf3), MIT license, text and notices in
`LICENSE.MuseScore_General.md`. Changes: notes of the programs were rendered with FluidSynth, cut to an attack and a loop,
brought to at most 22 kHz (DSi, cymbals 31 kHz) or 16 kHz (DS, 22 kHz) and coded as 4-bit ADPCM.

- FluidR3 by Frank Wen, copyright 2000-2002, 2008
- Mono conversion FluidR3Mono by Michael Cowgill, copyright 2014-2017
- MuseScore_General by S. Christian Collins, copyright 2018-2019, with own synthesizer samples
- Grand piano: AKAI "Splendid Grand", public domain, edited by S. Christian Collins
- Trumpet: public domain, uncredited. Temple blocks: Ethan Winer, copyright 2002

FluidSynth (LGPL 2.1) is used as a program by `tools/gen_bank.py` and for comparisons. No part of it is in the player.

## Building the banks

    python3 tools/gen_tables.py
    python3 tools/gen_bank.py MuseScore_General.sf2 WORKDIR [--fluidsynth PATH]

Both need numpy, the second also gcc and FluidSynth 2.
