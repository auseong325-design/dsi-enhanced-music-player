# Tracker modules

`xmp.c` plays mod, xm, s3m, it, mtm, 669, med, mmd, stm, amf, gdm, ult, uni, asy, imf, okt, stx, far, ptm,
dbm, nst, wow, psm, mdl, umx, rtm, liq, sfx, dsm and mt2.

| Files | From | License |
| --- | --- | --- |
| `xmp.c`, `kernels.*`, `interp_tables.h`, `pitch_tables.h` | written for this player | project |
| `libxmp/` | libxmp 4.7.4+, commit 5c63c2f7809dc6f17342df738a3dde5ca65221c9, https://github.com/libxmp/libxmp | MIT, `libxmp/LICENSE` |
| `libxmp/loaders/itsex.c` | the same, IT sample unpacker by Olivier Lapicque | public domain |
| `libxmp/mixer.c`, `mixer.h`, `tracks.c`, `period.c`, `format.c`, `hio.*`, `load.c` | written or rewritten here behind libxmp's interfaces | MIT |
| `libxmp/loaders/dsm_load.c`, `mt2_load.c` | after OpenMPT's `Load_dsm.cpp`, `Load_mt2.cpp` and MilkyTracker's `LoaderDSM.cpp` | BSD-3-Clause, `libxmp/LICENSE.openmpt`, `LICENSE.milky` |
| `libxmp/loaders/uni_load.c` | written here from the file layout, no code of libmikmod | MIT |

There is no LGPL or GPL code. Not taken from libxmp: `depackers/`, `loaders/prowizard/`, its mixers, `smix.c`,
MD5, file and path functions, and the loaders of formats that the player does not list (abk, arch, coco, digi,
dt, fnk, gal, hmn, ims, mfp, mgt, muse, pt3, stim, sym, xmf).

## How it works

- The loaders read from the card through the file buffer. Only a gzip file is unpacked to memory first, and
  freed once the module is loaded. The scan counts the length in the output frames that the player will make,
  so the length is exact.
- Mixing is in blocks of 256 frames with 32.32 positions. Voices get an 8-tap Kaiser sinc (three cutoffs), a
  4-point spline or linear interpolation, the best for the loudest voices, within a budget of cycles
  (`BUDGET` in `mixer.c`). Loops are unrolled into a window, so the taps see what the loop will play.
- Volumes ramp over 128 frames, new notes over 16, and the last output of a cut voice fades out.
- The output is one block late: a limiter lowers the gain before a loud block instead of clipping.
- Modules with all channels far left or right (MOD and others of the Amiga) play at 60% of that width (`WIDTH`
  in `xmp.c`).
- Seeking starts from saved states of the player and skips frames without mixing them. The result is the same
  as playing there, except for modules that change their samples (EFx), and by the last bits where the limiter
  is at work.
- The console has no clock or file that a module could depend on: two runs are the same.

## Changes in libxmp's files

- `hio.*`: reads through `dio_*` or from memory. `hio_scratch` replaces arrays that are too big for the stack.
- `load.c`, `load_helpers.c`: only what loading from memory needs. The list of single songs by MD5 is gone.
- `scan.c`: time in 1/65536 output frames, reports songs that end, asks `decoder_continue()`.
- `period.c`, `filter.c`, `player.c`: tables and fixed point instead of `pow` and `log`; pitch is passed to the
  mixer in 1/12800 semitones; divisions and doubles removed where a tick does not need them.
- `player.c`: finer vibrato in FT2, ST3 and IT modules, IT moves the vibrato first, tremolo in ST3 and IT is half
  as deep, ST3 retrigger starts ended samples again. A failed start frees everything.
- `effects.c`, `read_event.c`: E9x on rows without a note and E90 like ProTracker, counter of S3M Qxy.
- `virtual.c`: voices fade when they are cut, samples without data are not played.
- `rng.c`: constant seed.
- `common.h`, `player.h`, `virtual.h`, `period.h`: types and members for the above, unused ones removed.
- `extras.c`: no HMN and Startrekker synthesis. `med_extras.c`: reads packed tracks.
- `loaders/sample.c`: guards at both ends, stereo as two planes, 16 bit to 8 bit on request, a limit for the sum of all
  samples.
- `loaders/common.c`: no file search, 8-bit characters stay in names, count of samples right after a failed
  allocation.
- it, xm, s3m, imf, ptm, dbm, gdm, mmd1, mmd3, med4, liq, masi16, rtm: patterns are packed while loading.
- mod, med4: seek to the right place in a module inside another file (MOD in UMX was silent).
- mdl: limit of packed samples is what is left of the file. liq: failed allocation of tracks. mmd_common: no double
  free after a failed allocation. it: a part of the instrument header that nothing used is skipped.
- 669: comment is not kept. All: the name of the tracker is not kept (`libxmp_set_type`).
- mod, stm, med: samples or instruments in other files are not looked for, a MOD or STM song without its samples
  does not open. xm: no Vorbis samples.

## Limits

- 3300 KiB of samples, 1400 KiB on the DS, and 2000 or 700 KiB for an unpacked gzip file. If a module does not
  fit, it is loaded again with 8 bits per sample. After that `open` fails.
- Of a module with several songs the first is played, or a long one behind a short jingle.
- Not supported: Startrekker AM synthesis, DBM echo, MT2 plug-ins and automation, OXM, packed MODs.
