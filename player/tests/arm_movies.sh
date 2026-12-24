#!/usr/bin/env bash
# Use the same linked objects as the player and the portable sanitizer tests.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build/arm
qemu="${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}"
tool="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
prefix="$tool/bin/arm-none-eabi"
lib="$tool/arm-none-eabi/lib/thumb/arm946e-s"
obj=../build/arm9
out=build/arm/movies
common=(-std=gnu11 -O2 -fwrapv -fno-strict-aliasing -ffunction-sections -fdata-sections
        -I../arm9/source -I../engine -I../common -Wall -Wextra -Wno-unused-parameter)
arm=(-mcpu=arm946e-s+nofp -marm -fshort-enums -nostdlib -Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack)
mapfile -t codecs < <(find "$obj"/codecs/{vpx,opus} "$obj"/formats.twl/common/{imdct,trig}.c.o -name '*.c.o' | sort)
"$prefix-gcc" "${common[@]}" "${arm[@]}" -include ../codecs/opus/dsi_opus.h \
    -I../codecs/opus/{include,celt,silk,silk/fixed,src} arm_movies.c \
    "$obj"/arm9/source/{movie_vp8,movie_avc}.c.o "${codecs[@]}" \
    -Wl,--start-group "$lib/libm.a" "$lib/libc.a" -lgcc -Wl,--end-group \
    -o "$out.elf"
mapfile -t codecs < <(find build/ui/codecs/{vpx,opus} build/ui/formats.twl/common/{imdct,trig}.o -name '*.o' | sort)
gcc "${common[@]}" -Inds_mock -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Wl,--gc-sections arm_movies.c build/ui/arm9/source/{movie_vp8,movie_avc,view_stream}.o \
    "${codecs[@]}" -lm -o "$out.host"
python3 arm_movies.py "$out" "$qemu"
