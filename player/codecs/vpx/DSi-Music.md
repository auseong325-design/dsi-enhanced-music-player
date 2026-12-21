# libvpx VP8 decoder

The player uses the portable C decoder from [libvpx v1.16.0](https://github.com/webmproject/libvpx/releases/tag/v1.16.0).
The SHA-256 of the [source archive](https://codeload.github.com/webmproject/libvpx/tar.gz/refs/tags/v1.16.0) is `7a479a3c66b9f5d5542a4c6a1b7d3768a983b1e5c14c60a9396edc9b649e015c`.

Keep the source and dependencies for the VP8 decode path only. The generated
generic headers and vpx_config.c use the following upstream configuration.

```sh
./configure --target=generic-gnu --disable-examples --disable-tools --disable-docs --disable-unit-tests --disable-vp9 --disable-vp8-encoder --disable-multithread --disable-runtime-cpu-detect --disable-webm-io --disable-libyuv --disable-postproc --disable-error-concealment --size-limit=640x640
make
```

For BlocksDS, HAVE_PTHREAD_H and CONFIG_OS_SUPPORT are both 0. The player uses the SPU clock and needs no OS timer or threads.
The single-threaded 16x16 six-tap filter uses a static scratch area to keep the ARM9 stack bounded.

The [loop filter](vp8/common/loopfilter_filters.c) skips a rejected mask
and symmetric centre pixels for which the tap adjustment is zero. The
[ARM bit reader](vp8/decoder/dboolhuff.h) uses CLZ and is inlined for
[coefficient decoding](vp8/decoder/detokenize.c). Whole-word copies in
[inter prediction](vp8/common/reconinter.c) require both addresses and
both strides to be word aligned. [The ARM9 test](../../tests/arm_movies.py)
compares all output pixels to a separate FFmpeg VP8 decode.

See [LICENSE](LICENSE), [PATENTS](PATENTS) and [AUTHORS](AUTHORS).
