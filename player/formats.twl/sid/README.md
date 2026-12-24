# Music of the Commodore 64: PSID and RSID

Our own player and chips. The program in the file runs on a small C64, and every write to a SID goes to `chip.c`
with the clock at which it happens.

- `sid.c`: header, tags, songs, silence and length, snapshots for seeking, two and three chips.
- `c64.c`: 6510 with all opcodes but the jams, both CIAs with their timers, raster line and raster interrupt, and stubs
  behind the KERNAL addresses that music uses. No ROM of the machine is included. `flags.mk` has why it needs flags.
- `chip.c`, `chip_arm.s`: the 6581 and the 8580. Oscillators, noise, sync, ring modulation and envelopes are exact to the
  clock (rate counter of 15 bits with its delay bug, held levels, test bit). Sound is made only where something changes:
  each jump and bend of a wave is drawn with a band-limited kernel at the output rate, without oversampling.
- `tables.py` writes `tables.c`: these kernels, the unequal steps of the converters of the 6581 (a ladder of R and 2.2 R
  without an end), and its cutoff curve.

Seeking runs the program without sound, from the nearest of 12 snapshots (4 on the DS).

`tests/formats/test_sid.py` compares the chip with a slow model that does each clock, and the processor with a plain model.

Sources of what the chips do:

- Combined waves: the rule of `share()` and its four constants are from jsSID 0.9.1 by Mihaly Horvath (Hermit), 2016.
  Its readme: "The license is the popular WTF license, so 'do what the fukk you want with this code'. [...] I'd be
  grateful if my name/credits won't be removed from it". (The project's page at SourceForge says CC Attribution.)
  The code here is our own, and the tables are computed at load.
- The counter of the envelope: Kevin Horton's notes on the die, with Jonathan Gevaryahu. Its periods were compared with
  `m6581.h` by Andre Weissflog (zlib licence).
- File header: the description of the format by the High Voltage SID Collection.
- The processor was also tested with the vectors of SingleStepTests/65x02 (MIT), which are not included.

No code of reSID, libsidplay or of players that descend from them was read or used.

Not modelled: distortion in the filter of the 6581 and the spread between its specimens, sprites and bad lines that
take clocks from the program, BASIC, the data of Compute's Sidplayer.
