#!/usr/bin/env bash
# Runs the ARM9 code paths (Helix ARM asm, SMLAL resampler, dr_flac) under
# qemu-arm and compares them with the host build of the same sources.
# qemu-arm is taken from ~/qemu (extracted from the qemu-user .deb, no root).
set -euo pipefail
cd "$(dirname "$0")"
T=/opt/wonderful/toolchain/gcc-arm-none-eabi
QEMU=${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}
B=build
M=$B/media
mkdir -p $B/arm

SRC="arm_selftest.c ../engine/resampler.c ../engine/src_design.twl.c ../engine/halve.twl.c ../engine/src_tables.c ../engine/drflac_impl.c ../engine/eq.c ../engine/eq_tables.c"
HELIX=$(ls ../codecs/helix/*.c)
INC="-I../engine -I../codecs/helix -I../codecs/drflac -I../common"
COMMON="-O2 -std=gnu11 -fwrapv -fno-strict-aliasing -Wno-unused-parameter"

$T/bin/arm-none-eabi-gcc -mcpu=arm946e-s+nofp -marm -DARM $COMMON $INC \
    -nostartfiles -nostdlib -Wl,--use-blx -Wl,-Ttext=0x10000 \
    -o $B/arm/selftest.elf $SRC $HELIX ../codecs/helix_arm/asmpoly_gcc.s ../engine/src_dot16_arm.s ../engine/eq_arm.s \
    $T/arm-none-eabi/lib/thumb/arm946e-s/libc.a -lgcc >"$B/arm/link.log" 2>&1 || { cat "$B/arm/link.log"; exit 1; }
gcc $COMMON $INC -o $B/arm/selftest.host $SRC $HELIX ../codecs/helix_host/polyphase.c -lm || exit 1

fails=0
cmp_out() {  # name
    python3 - "$B/arm/$1.arm" "$B/arm/$1.host" "$1" <<'EOF'
import array, sys
a = array.array('h'); a.frombytes(open(sys.argv[1], 'rb').read())
b = array.array('h'); b.frombytes(open(sys.argv[2], 'rb').read())
n = min(len(a), len(b))
diff = [abs(a[i] - b[i]) for i in range(n)]
bad = sum(1 for d in diff if d)
print("%-6s %-14s samples arm %d host %d, differing %d, max diff %d" %
      ("ok" if n and len(a) == len(b) and bad == 0 else "DIFF", sys.argv[3], len(a), len(b), bad, max(diff) if diff else 0))
sys.exit(0 if n and len(a) == len(b) and bad == 0 else 1)
EOF
}

for f in m128_44k m320_44k mv2_44k m192_48k; do
    for mode in mp3 mp3r; do
        $QEMU $B/arm/selftest.elf $mode $M/$f.mp3 $B/arm/$f.$mode.arm || { echo "FAIL qemu $f $mode"; fails=$((fails+1)); continue; }
        $B/arm/selftest.host $mode $M/$f.mp3 $B/arm/$f.$mode.host
        cmp_out $f.$mode || fails=$((fails+1))
    done
done
for f in f16_44k f24_48k f24_96k f16_44k_mono; do
    for mode in flacr flace; do
        $QEMU $B/arm/selftest.elf $mode $M/$f.flac $B/arm/$f.$mode.arm || { echo "FAIL qemu $f $mode"; fails=$((fails+1)); continue; }
        $B/arm/selftest.host $mode $M/$f.flac $B/arm/$f.$mode.host
        cmp_out $f.$mode || fails=$((fails+1))
    done
done
for f in m320_44k mv2_44k; do
    $QEMU $B/arm/selftest.elf mp3e $M/$f.mp3 $B/arm/$f.mp3e.arm || { echo "FAIL qemu $f mp3e"; fails=$((fails+1)); continue; }
    $B/arm/selftest.host mp3e $M/$f.mp3 $B/arm/$f.mp3e.host
    cmp_out $f.mp3e || fails=$((fails+1))
done

$QEMU $B/arm/selftest.elf synth $M/f16_44k.flac $B/arm/synth.arm || { echo "FAIL qemu synth"; fails=$((fails+1)); }
$B/arm/selftest.host synth $M/f16_44k.flac $B/arm/synth.host
cmp_out synth || fails=$((fails+1))

[ "$fails" -eq 0 ] && echo "ARM SELFTEST PASS" || echo "$fails ARM SELFTEST DIFFERENCES"
exit $fails
