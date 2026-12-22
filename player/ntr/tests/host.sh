#!/usr/bin/env bash
# Host checks for the DS player (ASan + UBSan). usage: host.sh OUTDIR
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
player="$(cd "$here/../.." && pwd)"
out="$1"
mkdir -p "$out"
# Same symbols as the BlocksDS bin2c header used on the console.
python3 - "$player/arm9/data/font12.bin" "$out" <<'EOF'
import sys
data = open(sys.argv[1], "rb").read()
out = sys.argv[2]
open(f"{out}/font12_bin.h", "w").write(
    "#pragma once\n#include <stdint.h>\n"
    f"#define font12_bin_size ({len(data)})\nextern const uint8_t font12_bin[{len(data)}];\n")
with open(f"{out}/font12_bin.c", "w") as f:
    f.write(f'#include "font12_bin.h"\nconst uint8_t font12_bin[{len(data)}] = {{\n')
    for i in range(0, len(data), 32):
        f.write(",".join(str(b) for b in data[i:i + 32]) + ",\n")
    f.write("};\n")
EOF
san="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
gcc -std=gnu11 -O1 -g $san -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
    -I"$out" -I"$player/ntr" -I"$player/ntr/arm9" -I"$player/engine" \
    "$here/host_ntr.c" "$player/ntr/arm9/text.c" "$player/ntr/arm9/lang.c" \
    "$player/engine/resampler.c" "$player/ntr/arm9/src_tables_ntr.c" "$out/font12_bin.c" \
    -lm -o "$out/host_ntr"
"$out/host_ntr"
gcc -std=gnu11 -O1 -g $san -Wall -Wextra -Werror -I"$player/engine" \
    "$here/host_wav.c" "$player/ntr/arm9/wav.c" -o "$out/host_wav"
"$out/host_wav"
# Storage core: settings record, favourites, folder lists, text and scroll
# helpers. rename/remove/malloc are wrapped to follow FAT rules and to fail
# or stop at every step.
gcc -std=gnu11 -O1 -g $san -Wall -Wextra -Werror -Wno-unused-parameter \
    -I"$player/ntr" -I"$player/ntr/arm9" -I"$player/engine" \
    -ffunction-sections -Wl,--gc-sections "$here/host_core.c" "$player/ntr/arm9/library.c" "$player/ntr/arm9/settings.c" \
    "$player/ntr/arm9/util.c" "$player/ntr/arm9/lang.c" \
    -Wl,--wrap=rename,--wrap=remove,--wrap=malloc -o "$out/host_core"
"$out/host_core"
# Compare the visible dirty bands with a full refresh on every test frame.
visual=("$here/skin_probe.c" "$player/ntr/arm9/text.c" "$out/font12_bin.c" -I"$out" -I"$player/ntr")
gcc -std=gnu11 -O2 $san -Wall -Wextra -Werror "${visual[@]}" -o "$out/lcd-host"
"$out/lcd-host" > "$out/host-frames"
echo "DS skin: 404 full vs partial LCD frame pairs and all fill widths passed"
# The ARM run exercises the block stores excluded from the host build.
. "$player/../scripts/wsl_env.sh"
if [[ -x "${QEMU:-}" ]]; then
    t="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
    "$t/bin/arm-none-eabi-gcc" -std=gnu11 -O2 -mcpu=arm946e-s+nofp -marm -nostdlib \
        -ffunction-sections -fdata-sections -Wl,--gc-sections,-z,noexecstack,-e,_start,-Ttext=0x10000 \
        "${visual[@]}" "$t/arm-none-eabi/lib/thumb/arm946e-s/libc.a" -lgcc -o "$out/lcd-arm"
    timeout 60s "$QEMU" -cpu arm926 "$out/lcd-arm" > "$out/arm-frames"
    cmp "$out/arm-frames" "$out/host-frames"
    echo "DS skin: ARMv5TE and host LCD digests match"
else
    echo "SKIPPED: qemu-arm unavailable for DS skin comparison"
fi
# The generated filter tables match the generator.
python3 "$player/ntr/tools/gen_src_tables_ntr.py" "$out/src_tables_ntr.c" >/dev/null
cmp "$out/src_tables_ntr.c" "$player/ntr/arm9/src_tables_ntr.c"
echo "src_tables_ntr.c reproduces"
