# WavPack

`wv.c` and `wv_arm.s` are written for this player after the WavPack 5.8.1 library
(https://github.com/dbry/WavPack, Copyright (c) 1998 - 2025 David Bryant, BSD-3-Clause, see LICENSE).
The bit stream, the entropy coder, the decorrelation passes and the treatment of float and 32 bit
data follow `read_words.c`, `entropy_utils.c`, `decorr_utils.c`, `unpack.c` and `unpack_floats.c`.

- Works on chunks of 256 frames from a small input buffer, never on whole blocks.
- The ARM loops use `SMLAWB` with scaled weights. Samples that do not fit take the plain path.
- Not supported: WavPack 3 and older, DSD, more than 8 channels.
