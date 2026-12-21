# MP2 audio

The allocation, scale and quantizer tables in [mp2_tables.inc](mp2_tables.inc) are adapted from Martin J. Fiedler’s [kjmp2 1.1](https://keyj.emphy.de/kjmp2/). The original notice is preserved in the table file. The upstream ZIP SHA-256 is `281542dce731a46efe6ddb7ed703f788cb6369333b3a9ee89a3d94e9b212fd1f`. No executable from the archive is used.

[mp2.c](mp2.c) implements packet validation, a bounded bit reader, grouped quantization, per-channel scale factors for joint stereo, and Q23 input to the existing Helix FDCT32 and polyphase filter. The ARM9 and host share the same packet decoder and use their existing ARM and reference C synthesis implementations respectively. Each movie has its own history and subband buffers.
