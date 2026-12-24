# Windows Media Audio

WMA 1 and 2, WMA Pro and WMA Lossless in ASF files (.wma, .asf).

## From FFmpeg, LGPL 2.1 or later

After release n8.0.1 (https://ffmpeg.org), see COPYING.LGPLv2.1. Each file keeps the original notice.

| File | After | Changes |
| --- | --- | --- |
| `wmadata.h`, `wmaprodata.h` | `wmadata.h`, `aactab.c`, `wma_freqs.c`, `wmaprodata.h` | Tables only, with smaller types |
| `wmastd.c` | `wma.c`, `wmadec.c` | Fixed point, own bit reader and handling of blocks |
| `wmapro.c` | `wmaprodec.c` | Fixed point, levels as lists, mix of up to 8 channels to stereo |
| `wmalossless.c` | `wmalosslessdec.c` | Own handling of packets, mix to stereo |
| `lms.c`, `lms.h`, `lms_arm.s` | `wmalosslessdec.c`, `lossless_audiodsp.c` | Another layout of the filters, ARM loops |

## Written for this player

`asf.*` (the container), `packets.*`, `bits.*`, `num.*`, `mdct.*`, `mdct_arm.s`, `wmapro_arm.s`, `wma.*`.

## Notes

- The last bit of a frame of Pro and Lossless tells if another one begins in the packet where that frame
  began. So it is always 0 for a frame that crosses packets, though more frames follow.
- A block of WMA 1 and 2 counts the end of the frame before it, even if no bits of that are left. A frame that
  ends with its block belongs to the next one.
- The place in the noise of WMA 1 and 2 follows the place in the song, so that a seek gives the same samples.
  FFmpeg goes on from wherever it was. Files at low bit rates differ from its output by that noise.
- Without a bit reservoir and with more than one block size, each frame needs the one before it. Seeks then
  decode from the start.
- If time stamps are off by more than half a frame, seeks reach about the right place and `gapless` is 0.
- FFmpeg cannot read WMA 1 with more than one block size. Ours was only tested with streams of our own.
- The console refuses lossless files above 250000 samples per second (5.1 at 44.1 kHz).
- Not supported: WMA Voice, the low bit rates of WMA 10 Pro, protected files, arithmetic coding and linear
  prediction in lossless files (muted, no file with them is known to us).
