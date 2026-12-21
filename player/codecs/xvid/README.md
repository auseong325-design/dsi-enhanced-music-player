# Xvid Core · MPEG-4 Part 2

Local decoder subset of [Xvid Core 1.3.7](https://downloads.xvid.com/downloads/xvidcore-1.3.7.tar.gz). Source archive SHA-256 is `abbdcbd39555691dd1c9b4d08f0a031376a3b211652c0d8b3b8aa9be1303ce2d`. See [AUTHORS](AUTHORS.txt), [GPL](LICENSE.txt) and the license notices in each source file.

DSi Music uses a modified single-threaded C decoder behind [m4v.h](m4v.h). Changes include a fixed-size progressive I/P path, two YUV frame sets, heap-backed scratch space for intra blocks, bounded dimensions and bitstream checks. The ARM9 adapter owns packet framing and RGB555 conversion. The port omits the encoder, threading, postprocessing, quarter-pel and global motion compensation paths. Some declarations originally shared with the encoder are still needed by the decoder.

This is a local development build. Review the terms for the combined application, including the other codecs, before any public distribution.
