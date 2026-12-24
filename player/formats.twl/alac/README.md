# Apple Lossless

`alac.c` and `alac_arm.s` are written for this player after Apple's reference decoder
(https://github.com/macosforge/alac, Copyright (c) 2011 Apple Inc., Apache License 2.0, see LICENSE).
The packet layout, the entropy coder and the adaptive predictor follow `ALACDecoder.cpp`, `ag_dec.c`,
`dp_dec.c` and `matrix_dec.c`. `mix.h`, the mix of up to 8 channels to stereo, is not from there.

- The predictor orders 4 to 8 have ARM loops of their own.
- Not supported: more than 8 channels.
