#!/usr/bin/env bash
# Out-of-tree experiments stay separate from the standard player package.
set -euo pipefail
{
cd "$(dirname "$0")/.."
kind=${1:-}
case "$kind" in
    teak) option=MUSIC_TEAK=1 ;;
    usb) echo "USB is a page of the PC panel in the standard build: use scripts/build_player.sh" >&2; exit 2 ;;
    wifi) option=MUSIC_WIFI=1 ;;
    *) echo "usage: $0 teak|wifi" >&2; exit 2 ;;
esac
root=$PWD
out="$root/artifacts/music/experiments/$kind"
mkdir -p "$out"
stage=$(mktemp -d /tmp/dsimusic.lab.XXXXXXXX)
trap 'rm -rf -- "$stage"' EXIT
tar --exclude=build --exclude=target --exclude=player/tests/wifi/bin --exclude=player/tests/wifi/obj --exclude='*.nds' --exclude=__pycache__ --exclude=player/switcher \
    -cf - player scripts | tar -C "$stage" -xf -
cd "$stage"
. scripts/wsl_env.sh
export PATH="$HOME/.cargo/bin:$PATH"
export RUSTFLAGS="--remap-path-prefix=$HOME=/builder"
exec > >(tee "$out/build.log") 2>&1
mkdir -p results
if [ "$kind" = wifi ]; then
    bash scripts/build_links.sh "$root" "$out" results
fi
python3 player/tools/gen_src_tables.py >/dev/null
if ! make -C player -j4 "$option" >"$out/compiler.log" 2>&1; then
    grep -Ei 'error:|undefined reference|cannot find|not within region|region .*overflow|No rule to make' "$out/compiler.log" | tail -24 || tail -20 "$out/compiler.log"
    exit 1
fi
rom=dsi_music_$kind.nds
cp player/dsi_music.nds "results/$rom"
python3 scripts/check_rom.py "results/$rom"
python3 scripts/check_arm9_memory.py >results/arm9-memory.txt
head -1 results/arm9-memory.txt
tail -1 results/arm9-memory.txt
forbidden='arm9/source/(xp/|vista/|shell/|net\.c|sfx\.c)'
if [ "$kind" != wifi ]; then forbidden+='|libdswifi'; fi
if grep -Eq "$forbidden" player/build/arm{7,9}.map; then
    echo 'Unexpected dependency' >&2
    exit 1
fi
if [ "$kind" = teak ]; then
    grep -Eq '[[:space:]]scope_display$' player/build/arm9.map
    grep -Eq '[[:space:]]butterfly$' player/build/teak.map
    bss_end=$(awk '/__bss_end = \./ {print $1}' player/build/teak.map)
    [ -n "$bss_end" ] && (( 0x$bss_end <= 0x10007e00 )) || { echo 'DSP overlaps mailbox'; exit 1; }
    cmp player/build/teak.tlf player/arm9/data/teak_tlf.bin
    python3 -c 'from pathlib import Path as P; assert P("player/dsi_music.nds").read_bytes().count(P("player/build/teak.tlf").read_bytes())==1'
    cp player/build/teak.{map,elf,tlf} results/
    gcc -O1 -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -Iplayer/engine -Iplayer/experiments/teak player/engine/analyzer.c player/experiments/teak/scope.c player/tests/test_scope.c -o test_scope
    for fault in {0..14}; do ./test_scope "$fault" || { echo "failed: fault $fault"; exit 1; }; done
    echo 'Teak fallback PASS: 14 injected failures'

    # Use an immutable archive. Neither the dependency checkout nor ROM
    # sources are modified by the simulator compatibility change.
    commit=3d697a18df504f4677b65129d9ab14c7c597e3eb
    checkout="${TEAKRA_SOURCE:-$root/research/upstream/teakra}"
    if ! git -C "$checkout" cat-file -e "$commit^{commit}" 2>/dev/null; then
        checkout="$stage/upstream"
        git init -q "$checkout"
        git -C "$checkout" fetch --depth=1 https://github.com/wwylele/teakra.git "$commit"
    fi
    mkdir teakra
    git -C "$checkout" archive "$commit" | tar -C teakra -xf -
    echo "Teakra $commit with DSP DMA start adapter 0x4000 (temporary copy only)"
    # DMA_CH_CONTROL_START is bit 14 in the BlocksDS libteak headers.
    # Upstream Teakra only recognizes 0x40c0. Its DMA runs synchronously,
    # so interpreter ticks cannot measure bus stalls or real-time speed.
    python3 scripts/teak_dma_test.py teakra
    cmake -S teakra -B tkbuild -DCMAKE_BUILD_TYPE=Release -DTEAKRA_WARNINGS_AS_ERRORS=OFF \
        -DTEAKRA_BUILD_TOOLS=OFF -DBUILD_TESTING=OFF -DTEAKRA_BUILD_UNIT_TESTS=OFF >>"$out/compiler.log" 2>&1
    cmake --build tkbuild --target teakra -j4 >>"$out/compiler.log" 2>&1
    gcc -Wall -Wextra -O2 -c -Iplayer/engine player/engine/analyzer.c -o analyzer.o
    g++ -std=c++17 -Wall -Wextra -O2 -Iteakra/include -Iplayer/engine -Iplayer/experiments/teak player/tests/test_teak.cpp analyzer.o tkbuild/src/libteakra.a -pthread -o run_fft
    timeout 240 ./run_fft player/build/teak.tlf all >results/teakra.txt || { tail results/teakra.txt; exit 1; }
    tail -1 results/teakra.txt
else
    bash scripts/check_links.sh "$kind" results
fi
cp player/build/arm{7,9}.{map,elf} results/
(cd results && sha256sum "$rom" > "${rom%.nds}.sha256")
cp -R results/. "$out/"
echo "Built experiments/$kind/$rom"
}
