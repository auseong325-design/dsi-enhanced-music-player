DS Music NTR, public alpha

- libxmp-lite from https://github.com/libxmp/libxmp at 5c63c2f7809dc6f17342df738a3dde5ca65221c9. Core build, IT disabled. MIT, see xmp/LICENSE.txt.
- Game_Music_Emu from https://github.com/libgme/game-music-emu at 579fc3b64ae20fe3c1adbd4561c44c9f222136b9. DS-specific gme_types.h selects NSF, GBS and VGM. Uses the GENS backend, fast Blip and base NES APU. LGPL 2.1, see gme/LICENSE.txt. Local fixes restore the fast Blip constructor, omit FDS mappings and a sixth name in the five-voice APU build, and check voice allocation failures.

The DS release includes Source.zip and Relink.zip. You may modify the library and reverse engineer the linked work to debug those modifications. See gme/LICENSE.txt for LGPL terms. The NTR changes listed above were made on 2026-12-23.

To relink, extract Relink.zip at the source root with the player/ directories merged. Install the BlocksDS Wonderful toolchain and source scripts/wsl_env.sh. From player/, run the following with GNU Make. This keeps the supplied Rust archive and recompiles modified GME files.

    make -f ntr/Makefile -o ntr/build/rust/armv5te-none-eabi/release/libmusic_queue.a

The ROM is written to artifacts/music/ds/ds_music.nds under the source root. For a full build use bash scripts/build_ds.sh with the pinned Rust nightly and cached dependencies.
