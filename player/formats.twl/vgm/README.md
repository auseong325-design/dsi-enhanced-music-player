# VGM and GYM player

Our own engine: the command set of VGM 1.72, GYM and GYMX files.

- `vgm.c`: file format, data blocks, DAC streams, seeking, tags, volumes.
- `fm.c`, `fm_arm.s`: operator engine of the OPN, OPM, OPL and OPLL families. `yamaha.c`: these chips as units, ADPCM-B.
- `psg.c`: SN76489, AY-3-8910/YM2149, K051649, SAA1099. `apu.c`: NES and FDS, Game Boy, HuC6280, WonderSwan, POKEY, PWM.
- `sample.c`: SegaPCM, RF5C68/164, C140, K054539, K053260, OKIM6295, OKIM6258, uPD7759, QSound, ADPCM-A.
- `step.c`, `step_arm.s`, `step_table.c`: band-limited steps and polyphase filters for sources at any rate.
- `rack.c`: the chips of a machine side by side, for `../gme`. Chips with the same rate, level and sides share a filter.

On the DS the FM chips make two frames for three of the hardware (`FM_THIN` in `fm.h`): envelopes, pitch and LFO stay
exact, treble above 5 kHz differs a little. Strong feedback weighs its two last values 3:1 there, or it would whistle.

Third-party data: the tables in `fm_tables.c` were generated from ymfm by Aaron Giles, commit
7c14828549bcfc0fde5347aa32518eb25386d68b, BSD 3-Clause (`LICENSE`). The code is ours. It was compared with
ymfm and with libvgm as black boxes.

The rhythm memory of the YM2608 is copyrighted and not included: `drums_make` in `sample.c` synthesizes a replacement.
