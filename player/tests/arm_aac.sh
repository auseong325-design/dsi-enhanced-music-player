#!/usr/bin/env bash
# The ARM9 routines of the AAC decoder against their C versions, under qemu-arm.
set -euo pipefail
cd "$(dirname "$0")"
out="${OUT:-build/arm}"
mkdir -p "$out"
gcc="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-gcc"
flags=(-mcpu=arm946e-s+nofp -marm -O2 -std=gnu11 -fwrapv -fno-strict-aliasing -fno-builtin -fno-tree-loop-distribute-patterns -Wall -Wextra)
aac=../formats.twl/aac
names=(-DQMF_REFERENCE)
for f in qmf_open qmf_analyse qmf_transform qmf_window bands_predict bands_energy bands_level; do names+=("-D$f=ref_$f"); done
"$gcc" "${flags[@]}" "${names[@]}" -r -nostdlib "$aac/qmf.c" "$aac/bands.c" -o "$out/aac_ref.o"
"$gcc" "${flags[@]}" -nostdlib -nostartfiles -Wl,-Ttext=0x10000,-z,noexecstack -o "$out/aac.elf" \
    arm_aac.c "$out/aac_ref.o" "$aac/qmf.c" -x assembler-with-cpp "$aac/qmf_arm.s" "$aac/bands_arm.s" -x none "$aac/sbr_tables.c" ../formats.twl/common/trig.c \
    ../engine/memory_arm.s -lgcc
"${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}" -cpu arm926 "$out/aac.elf" && echo "ARM AAC routines PASS"
