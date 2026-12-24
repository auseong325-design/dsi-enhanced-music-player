#!/usr/bin/env bash
# Compare filter output and count retired guest instructions between markers.
# No timing, wait states, IRQ cost, cache misses or DSi bus contention model.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build/arm
qemu="${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}"
tool="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
prefix="$tool/bin/arm-none-eabi"
lib="$tool/arm-none-eabi/lib/thumb/arm946e-s"
obj=../build/arm9/engine
out=build/arm/filters
common=(-std=gnu11 -O2 -fwrapv -fno-strict-aliasing -I../engine -Wall -Wextra arm_filters.c)
arm=(-mcpu=arm946e-s+nofp -marm -fshort-enums -nostdlib -Wl,-e,_start,-Ttext=0x10000,--gc-sections,-z,noexecstack
     "$obj"/{analyzer.c,fft_arm.s,resampler.c,src_design.twl.c,halve.twl.c,src_dot16_arm.s,eq.c,eq_arm.s,src_tables.c,eq_tables.c,tone.c}.o -Wl,--start-group "$lib/libm.a" "$lib/libc.a" -lgcc -Wl,--end-group)
gcc "${common[@]}" ../engine/{analyzer,resampler,src_design.twl,halve.twl,eq,src_tables,eq_tables,tone}.c -o "$out.host" -lm
"$prefix-gcc" "${common[@]}" "${arm[@]}" -o "$out.elf"
"$out.host" >"$out.native"
"$qemu" -cpu arm926 "$out.elf" >"$out.arm"
cmp "$out.native" "$out.arm"
test "$(wc -c < "$out.arm")" -eq 2818784
echo "ARM filters PASS: $(wc -c < "$out.arm") bytes, 1024 FFT windows, 11 rates x 2 channel layouts x 3 depths x 16 modes"
"$prefix-gcc" -DPROFILE "${common[@]}" "${arm[@]}" -o "$out.trace"
"$qemu" -cpu arm926 -one-insn-per-tb -d exec,nochain -D "$out.txt" "$out.trace" >/dev/null
python3 - "$out.txt" <<'PY'
import sys
labels=["s16/44 stereo", "s16/44 mono", "s16/44 raw", "s24/48 stereo", "s24/96 stereo",
        "s24/96 raw", "s24/44 mono", "EQ10 stereo", "quantize stereo", "stereo FFT", "radio", "cassette", "8-bit", "karaoke"]
counts=[]
inside=False
with open(sys.argv[1]) as f:
    for line in f:
        if not line.startswith("Trace "):
            continue
        if line.endswith(" cost_begin\n"):
            if not inside: counts.append(0)
            inside=True
        elif line.endswith(" cost_end\n"):
            inside=False
        elif inside:
            counts[-1]+=1
assert len(counts)==len(labels) and not inside and min(counts)>5000, counts
limits=[243,175,193,288,395,342,175,380,60,205,100,170,70,70]
for label,count,limit in zip(labels,counts,limits):
    frames = 1024 if label == "stereo FFT" else 256
    print(f"ARM {label:<16} {count:>7} / {frames} frames = {count/frames:6.1f} guest instructions/frame")
    if count > limit * frames:
        sys.exit(f"ARM instruction budget exceeded for {label} (limit {limit}/frame). Check the profile.")
PY
rm -f -- "$out.txt"
