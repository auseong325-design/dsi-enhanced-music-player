#!/usr/bin/env bash
# Build after the ROM and host fixture tests. Reuse the shipping objects.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build/arm
qemu="${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}"
tool="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
prefix="$tool/bin/arm-none-eabi"
lib="$tool/arm-none-eabi/lib/thumb/arm946e-s"
obj=../build/arm9
app="$obj/arm9/source"
out=build/arm/pipeline
common=(-std=gnu11 -O2 -fwrapv -fno-strict-aliasing -ffunction-sections -fdata-sections
        -I../arm9/source -I../engine -I../common -Wall -Wextra -Wno-unused-parameter)
arm=(-mcpu=arm946e-s+nofp -marm -fshort-enums -nostdlib -Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack)
# By source name: a build folder can hold objects of files that are gone.
# Only MP3 and FLAC take part, so the table of formats gets weak references.
parts=()
for file in ../engine/*.[cs]; do
    [[ $file == */formats.twl.c ]] || parts+=("$obj/${file#../}.o")
done
"$prefix-gcc" "${common[@]}" "${arm[@]}" -DMUSIC_FORMATS_ALL arm_pipeline.c ../engine/formats.twl.c \
    "$app"/{browser,music_queue,player,playlist,profile}.c.o "${parts[@]}" \
    "$obj"/codecs/{helix,helix_arm,tjpgd}/*.o ../rust/queue/target/armv5te-none-eabi/release/libmusic_queue.a \
    -Wl,--start-group "$lib/libm.a" "$lib/libc.a" -lgcc -Wl,--end-group \
    -o "$out.elf"
if [[ "${ARM_ONLY:-0}" != 1 ]]; then
    make build/arm/pipeline.host >build/arm/host-build.log 2>&1 || { tail -30 build/arm/host-build.log; exit 1; }
    "$out.host" >"$out.native" 2>"$out.host.log" || { tail -22 "$out.host.log"; exit 1; }
fi
timeout 90s "$qemu" -cpu arm926 "$out.elf" >"$out.arm" 2>"$out.log" || { status=$?; cat "$out.log"; exit $status; }
cat "$out.log"
cmp "$out.native" "$out.arm"
echo "ARM player pipeline PASS: $(wc -c < "$out.arm") PCM and image bytes identical"
