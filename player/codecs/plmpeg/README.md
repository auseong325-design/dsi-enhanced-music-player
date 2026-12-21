# PL_MPEG · MPEG-1 video

Modified elementary picture decoder based on Dominic Szablewski’s [pl_mpeg.h, commit c871f2b](https://github.com/phoboslab/pl_mpeg/blob/c871f2be022ece7ef4f64230b4fb8e1fb9eb6023/pl_mpeg.h). Source SHA-256 is `3a8cb30c83c2a1147719c30fe0c8b93da2987aa43140077c575b39aaa75fc2c9`. The upstream source carries the MIT SPDX identifier.

The local decoder keeps the video tables, prediction and IDCT. It accepts a bounded sequence header and one elementary picture at a time. It validates dimensions, allocation, bit reads, motion boundaries, slices and macroblocks and exports the three decoded planes. The [MoonShell input](../../arm9/source/movie_dpg.c) supplies framing, the DPG clock, seek points and display order. The upstream program stream demuxer, audio decoder, floating-point timekeeping and output converters are excluded.

## MIT License

Copyright (c) Dominic Szablewski

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions.

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
