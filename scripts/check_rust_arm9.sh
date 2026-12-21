#!/usr/bin/env bash
# Exercise the same C ABI and Rust staticlib used in the ROM.
set -euo pipefail
cd "$(dirname "$0")/.."
. scripts/wsl_env.sh
export PATH="$HOME/.cargo/bin:$PATH"
export RUSTFLAGS="--remap-path-prefix=$HOME=/builder"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
T="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
prefix="$T/bin/arm-none-eabi-"
target=armv5te-none-eabi
export CARGO_TARGET_DIR="${1:-$tmp/target}"
if cargo +nightly-2026-12-04 clippy --version >/dev/null 2>&1; then
    cargo +nightly-2026-12-04 clippy --manifest-path player/rust/queue/Cargo.toml --locked --release --all-targets -- -D warnings
    echo "Rust Clippy PASS"
else
    echo "SKIPPED: Rust Clippy component unavailable"
fi
cargo +nightly-2026-12-04 test --manifest-path player/rust/queue/Cargo.toml --locked --lib
cargo=(cargo +nightly-2026-12-04 build --manifest-path player/rust/queue/Cargo.toml --release --locked)
src=(-Iplayer/arm9/source -Iplayer/engine -O2 -ffunction-sections -fdata-sections player/arm9/source/playlist.c player/tests/test_queue.c player/tests/test_components.c player/engine/analyzer.c player/arm9/source/music_queue.c -Wl,--wrap=calloc,--wrap=free,--gc-sections)
"${cargo[@]}"
gcc "${src[@]}" "$CARGO_TARGET_DIR/release/libmusic_queue.a" -o "$tmp/queue"
"$tmp/queue"
echo "Rust queue host PASS"
"${cargo[@]}" -Z build-std=core --target "$target"
"${prefix}gcc" -DARM_QUEUE_TEST -marm -mcpu=arm946e-s+nofp -fshort-enums -nostdlib \
    -Wl,-z,noexecstack,-e,_start,-Ttext=0x10000 "${src[@]}" player/engine/fft_arm.s \
    "$CARGO_TARGET_DIR/$target/release/libmusic_queue.a" \
    "$T/arm-none-eabi/lib/thumb/arm946e-s/libc.a" -lgcc -o "$tmp/queue.elf"
"${prefix}readelf" -A "$tmp/queue.elf" | grep 'Tag_CPU_arch: v5TE'
qemu=${QEMU:-"$HOME/qemu/root/usr/bin/qemu-arm"}
if [ -x "$qemu" ]; then
    timeout 30s "$qemu" -cpu arm926 "$tmp/queue.elf"
    echo "Rust queue ARMv5TE PASS (QEMU user mode)"
    echo "Rust/C components + integer spectrum ARMv5TE PASS (QEMU user mode)"
else
    echo "SKIPPED: qemu-arm unavailable"
fi
