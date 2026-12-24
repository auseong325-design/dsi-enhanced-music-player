# Nintendo DS sequences

Plays .sdat, .sseq, .ncsf, .minincsf, .2sf and .mini2sf files with our own replica of the DS sound driver. No DS code
runs. All code here is our own, written from the format descriptions in GBATEK, the documentation of ndspy and the
public descriptions of the PSF, NCSF and 2SF containers.

- `archive.c`: SDAT, SSEQ, SBNK and SWAR data from a file, from memory or from a packed file. Loads only the waves of
  one song.
- `unpack.c`: inflate as a stream, for the packed files.
- `driver.c`: the 16 tracks and 16 channels, 192 updates a second. Finds loops.
- `mixer.c`, `mixer_arm.s`: interpolation, squares, noise and the mix.
- `tables.py` makes `tables.c`: `python3 tables.py > tables.c`.
- `sdat.c`: the decoder: tags, lengths, seeks.
- `nds.h`: the interface between them. A song starts from `nds_archive_t` and a sequence number, for use by others.

It needs `formats.twl/stream` for the STRM entries of an archive and for the IMA ADPCM tables.
