#!/usr/bin/env bash
# Build a test-only ROM under an isolated WSL temp directory. Do not copy
# it to artifacts/music or any SD. TLS, pairing, transports and FAT are real.
set -euo pipefail
root=$PWD
stage=${1:?test build directory}
core=${2:?melonDS source and build directory}
src="$root/player/tests/melonds"
. scripts/wsl_env.sh
export PATH="$HOME/.cargo/bin:$PATH"
export RUSTFLAGS="--remap-path-prefix=$HOME=/builder"
mkdir -p "$stage"
tar --exclude=build --exclude=target --exclude=bin --exclude=obj --exclude='*.nds' --exclude=__pycache__ \
    --exclude=player/switcher -cf - player scripts | tar -C "$stage" -xf -
cd "$stage"
if [ ! -f player/build/tls/library/libmbedtls-twl.a ]; then
    bash scripts/wifi_tls.sh arm player/build/tls "$root/tools/downloads" \
        player/experiments/wifi/music_tls_config.h > tls.log 2>&1 || { tail -24 tls.log; exit 1; }
    python3 scripts/wifi_sections.py
fi
cp player/tests/wifi/{test_bus.h,radio_fixture.inc} player/experiments/wifi/
sed -i -e '/#include "ui.h"/a #include "radio_fixture.inc"' \
    -e 's/last_action>=300)/last_action>=(bus()->idle?bus()->idle:300))/' player/experiments/wifi/pc_link.twl.c
python3 player/tools/gen_src_tables.py >/dev/null
if ! make -C player -j4 MUSIC_WIFI=1 MUSIC_USB=1 >compile.log 2>&1; then
    grep -E 'error:|not within region|undefined reference|Error ' compile.log | tail -12
    exit 1
fi
bin="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi"
addr=$("$bin"-nm player/build/arm9.elf | awk '$3=="wifi_test_bus" {print $1}')
[ -n "$addr" ]
cd "$core"
g++ -DTEST_WIFI_ADDRESS="0x$addr" -std=gnu++20 -Wall -Wextra -Werror -DARCHITECTURE_x86_64=1 -O2 -fwrapv \
    -Wno-invalid-offsetof -isystem source/src -isystem core/src -isystem source/src/teakra/include \
    "$src/main.cpp" "$src/platform.cpp" core/src/libcore.a core/src/teakra/src/libteakra.a \
    -pthread -o "$stage/run"
cd "$stage"
ffmpeg -loglevel error -nostdin -y -f lavfi -i \
    'aevalsrc=0.36*sin(2*PI*601*t)|0.24*sin(2*PI*1103*t):s=44100:d=85' \
    -c:a libmp3lame -b:a 192k -metadata title='DSi Link' -metadata artist='ARM9' A.mp3
ffmpeg -loglevel error -nostdin -y -f lavfi -i 'sine=frequency=880:sample_rate=32000:duration=16' \
    -c:a libmp3lame -b:a 64k -metadata title='PC Selection' -metadata artist='Link' choice.mp3
echo "Test mailbox 0x$addr"
