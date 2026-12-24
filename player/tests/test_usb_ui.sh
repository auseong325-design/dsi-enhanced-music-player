#!/usr/bin/env bash
# The pages next to the PC's sound, on a card of the console and on the cartridge.
# usage: test_usb_ui.sh [sd|fat]     without one: both, side by side
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
one() {
    card=$1
    mkdir -p "$tmp/$card/$card:/_dsimusic/themes" "$tmp/$card/$card:/_dsimusic/toys" "$tmp/$card/$card:/Music"
    cp ../assets/toys/*.toy "$tmp/$card/$card:/_dsimusic/toys/"
    cp -R ../../artifacts/themes/* "$tmp/$card/$card:/_dsimusic/themes/"
    cp build/media/rg-m128_44k.mp3 "$tmp/$card/$card:/Music/01.mp3"
    (cd "$tmp/$card" && ROOT="$card:/" "$OLDPWD/build/test_usb_ui") >"$tmp/$card.log" 2>&1
}
jobs=()
for card in ${@:-sd fat}; do one "$card" & jobs+=($!:"$card"); done
bad=0
for job in "${jobs[@]}"; do
    wait "${job%%:*}" || bad=1
    echo "== ${job#*:}"; cat "$tmp/${job#*:}.log"
done
exit $bad
