#!/usr/bin/env bash
# The pocket telephone out of the ROM (its linked objects) under qemu-arm: the same
# test as on the PC, with the same sum after ten minutes of a script.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build/arm
tool="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
lib="$tool/arm-none-eabi/lib/thumb/arm946e-s"
obj=../build/arm9/toys.twl
"$tool/bin/arm-none-eabi-gcc" -std=gnu11 -O2 -Wall -Wno-unused-function -mcpu=arm946e-s+nofp -marm -fshort-enums -ffunction-sections \
    -nostdlib -Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack \
    arm_pocket.c "$obj"/{lie_core,lie_plane}.c.o -Wl,--start-group "$lib/libm.a" "$lib/libc.a" -lgcc -Wl,--end-group -o build/arm/pocket.elf
"${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}" -cpu arm926 build/arm/pocket.elf | tail -1
