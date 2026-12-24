#!/usr/bin/env bash
# Host only. Run from the project root: bash player/tests/usb/test_receiver_start.sh
# SURVEY=1 lists every failing case instead of stopping at the first.
set -euo pipefail
usb=player/experiments/usb
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
cc=(gcc -std=gnu11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
    -I"$usb" -Iplayer/engine -Iplayer/arm9/source -Iplayer/common)
if [[ ${SURVEY:-0} == 1 ]]; then cc+=(-DSURVEY); fi
# The receiver's FIR call goes through the test, which lets time pass there.
"${cc[@]}" -Dresampler_pull=timed_pull -c "$usb"/arm9/receiver.c -o "$out/receiver.o"
"${cc[@]}" "$out/receiver.o" player/engine/{resampler,src_design.twl,src_tables,eq,eq_tables,tone}.c player/tests/usb/test_receiver_start.c -lm -o "$out/test"
"$out/test"
