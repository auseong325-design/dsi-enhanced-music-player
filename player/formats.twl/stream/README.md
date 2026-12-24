# Console streams

`stream.c` plays .brstm, .bcstm, .bfstm, .brwav, .bcwav, .bfwav, .dsp, .strm, .swav, .adx, .vag,
.bwav and .ast files. `stream_arm.s` is the ADPCM kernel for ARM9. The code is our own.

The layouts of the containers were read from the source of [vgmstream](https://github.com/vgmstream/vgmstream)
(ISC license, Copyright (c) 2008-2025 Adam Gashlin, Fastelbja, Ronny Elfert, bnnm, Christopher Snowhill, NicknineTheEagle,
bxaimc, Thealexbarney, CyberBotX, and others), from the tables of GBATEK, and checked with ffmpeg as a reference.
