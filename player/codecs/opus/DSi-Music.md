# Opus for music and movies

Music files in Ogg and MP4 use the same library through
[opus_state.c](../../formats.twl/ogg/opus_state.c). The rest of this page is about movies.

The 64 upstream translation units and supporting headers come from
[libopus 1.6.1](https://downloads.xiph.org/releases/opus/opus-1.6.1.tar.gz).
The SHA-256 of this source archive is
`6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1`.
Keep [COPYING](COPYING) with the source.

The selection follows the objects linked by the single-stream Opus decoder.
[The ARM9 build](../../Makefile.arm9) includes [dsi_opus.h](dsi_opus.h) for
fixed-point processing, hardening checks and ARMv5TE instructions. The build
does not need the encoder, multistream API, float API or a system installation.

[movie_opus.c](movie_opus.c) owns one decoder at a time. The foreground
movie loop supplies one or two channels at 48 kHz. The Matroska index checks
the packet duration before playback. The decoder and its 120,000-byte
pseudo-stack are allocated on open and freed when the movie closes. The
wrapper catches library hardening failures at the decode boundary.

On ARMv5TE, [the build configuration](dsi_opus.h) enables the upstream
small-divisor table. [The Q15 multiply](celt/arm/fixed_armv5e.h) keeps
the low bit of the signed product. [Complex FFT products](celt/_kiss_fft_guts.h)
double the real and imaginary components before multiplying by the twiddle
coefficients when both components fit 31 signed bits. Wider inputs
take the full-precision fallback. [The ARM9 movie test](../../tests/arm_movies.py)
checks decoded PCM against the portable fixed-point build. The SPU
interrupt handler never enters the decoder.
