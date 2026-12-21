# Vorbis movie audio

The fixed-point decoder uses [Xiph Tremor at 820fb323](https://gitlab.xiph.org/xiph/tremor/-/tree/820fb3237ea81af44c9cc468c8b4e20128e3e5ad)
under [COPYING](COPYING). The packet bit reader and Ogg headers come from
[libogg 1.3.6](https://downloads.xiph.org/releases/ogg/libogg-1.3.6.tar.xz)
under [ogg/COPYING](ogg/COPYING). Its source archive has SHA-256
`5c8253428e181840cd20d41f3ca16557a9cc04bad4a3d04cce84808677fa1061`.

- WebM and Matroska already supply packets. Only the Ogg bit reader is needed.
  The project provides fixed-width types and allocator hooks. The ARM9 build
  enables the ARM fixed-point implementation with `_ARM_ASSEM_`.
- [movie_vorbis.c](movie_vorbis.c) accepts mono and stereo at 8–48 kHz.
  It checks the identification and setup headers and skips comment payloads.
  It derives packet overlap and seek positions from block sizes at open.
- The retained window tables cover blocks from 64 to 2,048 samples.
  Codebook entry counts and dimensions are bounded. Mapping and residue
  scratch arrays follow the two-channel limit. Setup uses heap storage for
  large sort arrays. Frame decoding reuses the column pointers and a 128 KiB
  block workspace allocated before playback.
- The decoder has a 2 MiB allocation ceiling. The wrapper unwinds an
  interrupted setup, rejects fresh allocations during frame decoding and
  releases all allocations on close. No decoder runs in the audio interrupt.
