#!/usr/bin/env bash
# The ARM9 copy routines against byte loops, under qemu-arm.
set -euo pipefail
cd "$(dirname "$0")"
out="${OUT:-build/arm}/memory.elf"
mkdir -p "$(dirname "$out")"
"$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-gcc" -mcpu=arm946e-s+nofp -marm -O2 -std=gnu11 -fno-builtin \
    -fno-tree-loop-distribute-patterns -Wall -Wextra -nostdlib -nostartfiles -Wl,-Ttext=0x10000,-z,noexecstack \
    -o "$out" arm_memory.c ../engine/memory_arm.s -lgcc
"${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}" -cpu arm926 "$out" && echo "ARM copy routines PASS: all alignments up to 199 bytes"
