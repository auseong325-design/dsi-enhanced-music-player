#!/usr/bin/env bash
# The console's side of what it shares with the PC: tests/sync/run.sh [OUT N] also writes N random months for the PC's tests.
set -euo pipefail
cd "$(dirname "$0")"
b=../build/sync; mkdir -p "$b"
flags=(-O1 -g -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-format-truncation -fwrapv -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -U_FORTIFY_SOURCE)
gcc "${flags[@]}" -I../../arm9/source -Wl,--wrap=open,--wrap=write,--wrap=rename,--wrap=unlink,--wrap=close \
    test_heard.c ../../arm9/source/heard.twl.c ../../arm9/source/storage.c ../../studio.twl/notes.c -o "$b/test_heard"
gcc "${flags[@]}" -DMUSIC_UI_TEST -DMUSIC_USB -I../../experiments/usb -I../nds_mock -I../../arm9/source -I../../common -I../../engine test_counting.c ../../arm9/source/{heard.twl.c,heard_now.twl.c,storage.c} ../../studio.twl/notes.c -o "$b/test_counting"
cases=$PWD/cases; tool=$PWD/$b/test_heard
w=$(mktemp -d "${TMPDIR:-/tmp}/sync.XXXXXX"); (cd "$w" && ASAN_OPTIONS=detect_leaks=0 "$tool" "$cases"; mkdir c; cd c; ASAN_OPTIONS=detect_leaks=0 "$(dirname "$tool")/test_counting")
[ $# = 2 ] && { mkdir -p "$1"; "$tool" make "$1" "$2"; }
true
