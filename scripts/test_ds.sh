#!/usr/bin/env bash
# DS (NTR) tests: host checks, then the ROM on the native NDS console of the
# pinned melonDS core (no DSi mode, no BIOS/firmware dumps, no network):
# test_ntr.py, then test_codecs.py, test_drawer.py and test_opening.py, then
# lid_race.py.
#   bash scripts/test_ds.sh [host|emulator|all]
# The melonDS source must already be in the local mirror (MELONDS_SOURCE,
# default ../../../research/upstream/melonDS-core from this checkout). The
# built core is cached in a private /tmp directory between runs.
set -euo pipefail
{
cd "$(dirname "$0")/.."
root="$PWD"
export PATH="$HOME/.cargo/bin:$PATH"
what=${1:-all}
rom="$root/artifacts/music/ds/ds_music.nds"
evidence="$root/artifacts/music/ds/emulator"
# Virtual cards and raw captures can fill a RAM-backed /tmp (test_melonds.sh).
scratch="${DSIMUSIC_TEST_TMPDIR:-${XDG_CACHE_HOME:-$HOME/.cache}}"
mkdir -p -- "$scratch"
stage=$(mktemp -d "$(cd -- "$scratch" && pwd -P)/dsmusic-ntr.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT

if [[ "$what" == host || "$what" == all ]]; then
    bash "$root/player/ntr/tests/host.sh" "$stage/host"
fi
[[ "$what" == emulator || "$what" == all ]] || exit 0

python3 "$root/player/ntr/tools/check_ds_rom.py" "$rom" "$root/player/ntr/build/arm9.elf" \
    "$root/player/ntr/build/arm9.map"
commit=068ef39083b4983819ee4ee25c748ff4be59f049   # same pin as scripts/melonds_core.sh
grep -q "$commit" "$root/scripts/melonds_core.sh" || { echo "melonDS pin changed" >&2; exit 1; }
src="${MELONDS_SOURCE:-$(cd "$root/../../.." && pwd)/research/upstream/melonDS-core}"
if ! git -C "$src" cat-file -e "$commit^{commit}" 2>/dev/null; then
    echo "melonDS $commit not in $src (this script never downloads)" >&2
    exit 1
fi
cache=/tmp/dsmusic-ntr-core-$(id -u)-${commit:0:12}
if [[ ! -f "$cache/core/src/libcore.a" ]]; then
    rm -rf -- "$cache.part"
    mkdir -m 700 "$cache.part"
    git -C "$src" archive "$commit" | tar -C "$cache.part" -xf - --one-top-level=source
    echo "Building melonDS $commit (interpreter, software video)"
    cmake -S "$cache.part/source" -B "$cache.part/core" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        -DCMAKE_BUILD_TYPE=Release -DENABLE_OGLRENDERER=OFF -DENABLE_GDBSTUB=OFF -DENABLE_JIT=OFF \
        -DENABLE_LTO_RELEASE=OFF -DBUILD_QT_SDL=OFF >"$cache.part/core.log" 2>&1 &&
    cmake --build "$cache.part/core" --target core -j"$(nproc)" >>"$cache.part/core.log" 2>&1 ||
        { tail -40 "$cache.part/core.log"; exit 1; }
    rm -rf -- "$cache"
    mv "$cache.part" "$cache"
fi
g++ -std=gnu++20 -Wall -Wextra -Werror -DARCHITECTURE_x86_64=1 -O2 -fwrapv -Wno-invalid-offsetof \
    -isystem "$cache/source/src" -isystem "$cache/core/src" -isystem "$cache/source/src/teakra/include" \
    "$root/player/ntr/tests/melonds_ntr.cpp" "$root/player/tests/melonds/platform.cpp" \
    "$cache/core/src/libcore.a" "$cache/core/src/teakra/src/libteakra.a" -pthread -o "$stage/run"
cp "$rom" "$stage/ds_music.nds"
rm -rf -- "$evidence"
mkdir -p "$evidence"
export PYTHONDONTWRITEBYTECODE=1 OPENBLAS_NUM_THREADS=1
ulimit -c 0
python3 -u "$root/player/ntr/tests/test_ntr.py" "$stage" "$evidence" | tee "$evidence/summary.txt"
cmp "$stage/ds_music.nds" "$rom"
(cd "$evidence" && sha256sum "$rom" | sed "s|  .*/|  |" >> summary.txt)

# The decoder files, the drawer and the picture at the start, each in its own folder with the same ROM.
for part in codecs drawer opening; do
    mkdir "$stage/$part"
    ln -s ../run "$stage/$part/run"
    ln "$stage/ds_music.nds" "$stage/$part/ds_music.nds"
    python3 -u "$root/player/ntr/tests/test_$part.py" "$stage/$part" >"$evidence/$part.txt" 2>&1 ||
        { tail -40 "$evidence/$part.txt"; exit 1; }
    tail -3 "$evidence/$part.txt"
    cmp "$stage/ds_music.nds" "$rom"
done

# Lid reopened while entering sleep (lid_race.py): its own empty folder in the
# stage, the same harness and ROM by link, its result next to the summary.
lid="$stage/lid-race"
mkdir "$lid"
ln -s ../run "$lid/run"
ln -s ../ds_music.nds "$lid/ds_music.nds"
python3 -u "$root/player/ntr/tests/lid_race.py" "$lid" 2>&1 | tee "$evidence/lid_race.txt"
cmp "$stage/ds_music.nds" "$rom"
exit 0
}
