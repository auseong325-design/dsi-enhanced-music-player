#!/usr/bin/env bash
# Compile the production ring writer twice, using host peripherals on both.
set -euo pipefail
cd "$(dirname "$0")"
out=build/arm
mkdir -p "$out"
qemu="$HOME/qemu/root/usr/bin/qemu-arm"
if [[ -n "${QEMU:-}" ]]; then qemu="$QEMU"; fi
tool="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
opts=(-std=gnu11 -O2 -fwrapv -fno-strict-aliasing -ffunction-sections -fdata-sections
      -Inds_mock -I../arm9/source -I../engine -I../common -Wl,--gc-sections spu_selftest.c)
gcc "${opts[@]}" -fsanitize=address,undefined -fno-sanitize-recover=all -o "$out/output.host"
"$tool/bin/arm-none-eabi-gcc" "${opts[@]}" -marm -mcpu=arm946e-s+nofp -fshort-enums \
    -DARM_SPU_TEST -DARM -nostdlib -Wl,-z,noexecstack,-e,_start,-Ttext=0x10000 \
    "$tool/arm-none-eabi/lib/thumb/arm946e-s/libc.a" -lgcc -o "$out/output.elf"
"$out/output.host" > "$out/output.native"
timeout 60s "$qemu" -cpu arm926 "$out/output.elf" > "$out/output.arm"
test "$(wc -c <"$out/output.arm")" -eq 655360
cmp "$out/output.native" "$out/output.arm"
echo 'ARM SPU PASS: all simulated clock and gain checks, 163840 stereo frames byte-identical'
