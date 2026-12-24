#!/usr/bin/env bash
# The linked objects of the MPEG-4 Part 2 decoder in qemu-arm against its C code.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build/arm
qemu="${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}"
tool="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
lib="$tool/arm-none-eabi/lib/thumb/arm946e-s"
out=build/arm/m4v
common=(-std=gnu11 -O2 -fwrapv -fno-strict-aliasing -ffunction-sections -fdata-sections
        -I../arm9/source -Wall -Wextra -Wno-unused-parameter)
files=(movie_m4v movie_m4v_dsp movie_m4v_show movie_div3)
"$tool/bin/arm-none-eabi-gcc" "${common[@]}" -mcpu=arm946e-s+nofp -marm -fshort-enums -nostdlib \
    -Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack arm_m4v.c \
    $(printf '../build/arm9/arm9/source/%s.twl.c.o ' "${files[@]}") \
    -Wl,--start-group "$lib/libm.a" "$lib/libc.a" -lgcc -Wl,--end-group -o "$out.elf"
gcc "${common[@]}" -g -fsanitize=address,undefined -fno-sanitize-recover=all arm_m4v.c \
    $(printf '../arm9/source/%s.twl.c ' "${files[@]}") -o "$out.host"
python3 arm_m4v.py "$out" "$qemu"
