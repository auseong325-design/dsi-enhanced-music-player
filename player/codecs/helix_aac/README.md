# Helix DNA · AAC-LC

Fixed-point AAC decoder by RealNetworks from the `aac` and `aac_pub` directories of [Gericom/YoutubeDS, commit ce58f05](https://github.com/Gericom/YoutubeDS/tree/ce58f052e5eb2485a8459054402cb12fa8eaf775/arm9/source). Each source file retains its license notice. Refer to the [RPSL](../helix/RPSL.txt) and [RCSL](../helix/RCSL.txt) texts.

The local build uses raw AAC-LC packets, one or two channels, with fixed tables. SBR, floating-point table generation and the platform compatibility header are excluded. Port changes include standard C integer and allocation headers, avoiding MP3/AAC error-name collisions and removing an unused local in PNS. Only one movie owns this decoder. There is no new audio-file library format.
