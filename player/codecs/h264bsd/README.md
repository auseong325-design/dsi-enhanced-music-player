# h264bsd · AVC Baseline

Based on the Android Open Source Project decoder in [oneam/h264bsd, commit 42bcb5d](https://github.com/oneam/h264bsd/tree/42bcb5d753ad86d84903354bf3c68423c28adb7b/src). See the upstream [Apache License 2.0](LICENSE.txt) and [NOTICE](NOTICE.txt).

The DSi Music adaptation limits the sequence to Baseline, progressive pictures up to 22 × 18 or 18 × 22 macroblocks and four reference frames. Picture parameter sets with multiple slice groups are rejected. Interpolation uses a shared 1,344-byte working area for a single decoder thread. Other edits initialize temporary values and remove unused dispatch code. Local modifications are for the ARM9 player. The [AVC adapter](../../arm9/source/movie_avc.c) validates one SPS/PPS pair, picture sizes, NAL lengths, IDR restarts and output planes.
