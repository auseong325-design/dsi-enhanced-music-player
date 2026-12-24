# Monkey's Audio

`ape.c` and `ape_arm.s` are written for this player after the Monkey's Audio SDK 13.72
(https://www.monkeysaudio.com, Copyright 2000-2027 Matthew T. Ashland, BSD-3-Clause, see LICENSE).
The file layout, the range coder with its two generations of parameters, the adaptive filters and
the predictors follow `APEHeader.cpp`, `UnBitArray.cpp`, `NNFilter*`, `NewPredictor.cpp` and `Prepare.cpp`.

- Works on chunks of 128 frames from a small input buffer, never on whole blocks.
- The filters change their weights once in four samples and correct the sums for the steps they
  have missed. The results are the same to the last bit. Weights beyond 15 bits take the plain path.
- The console refuses what 134 MHz cannot decode in time: level 5000 above about 13 kHz stereo, 4000 above
  48 kHz, 32 bit stereo at 44.1 kHz.
- Not supported: files from before version 3.93, more than 8 channels.
