# AAC

`aac.c` decodes AAC-LC, `sbr.c` and `qmf.c` spectral band replication (HE-AAC), `ps.c` parametric stereo (HE-AAC v2), all
in 32-bit fixed point. `adts.c` plays raw .aac files, `../m4a` the ones in MP4 and CAF.

The code is our own, after ISO/IEC 14496-3. The Huffman, band, window and SBR tables are those of the Helix decoder in
`codecs/helix_aac` (RPSL 1.0). The movie player still uses that decoder.

Not supported: Main, SSR and LTP profiles, ADIF, LOAS, coupling channels.
