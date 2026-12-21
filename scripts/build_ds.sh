#!/usr/bin/env bash
# Builds the DS (NTR) ROM: artifacts/music/ds/ds_music.nds.
# WSL Ubuntu with BlocksDS (Wonderful) and the pinned Rust nightly; no network.
# Leaves the DSi build (player/build, artifacts/music/dsi_music.nds) untouched.
set -euo pipefail
cd "$(dirname "$0")/../player"
jobs=$(nproc 2>/dev/null || echo 4)
make -f ntr/Makefile -j"$jobs" "$@"
rom=../artifacts/music/ds/ds_music.nds
if [[ "${1:-}" != clean && -f "$rom" ]]; then
    python3 ntr/tools/check_ds_rom.py "$rom" ntr/build/arm9.elf ntr/build/arm9.map
    (cd ../artifacts/music/ds && sha256sum ds_music.nds > ds_music.sha256)
fi
