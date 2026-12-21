#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/fat:/_dsimusic/themes" "$tmp/sd:/Music" build/screens
cp -R ../../artifacts/themes/* "$tmp/fat:/_dsimusic/themes/"
cp build/media/rg-m128_44k.mp3 "$tmp/fat:/01.mp3"
cp build/media/rg-f16_44k.flac "$tmp/fat:/02.flac"
cp build/media/f24_48k.flac "$tmp/sd:/Music/03.flac"
bin="$PWD/build/test_ui"
mkdir -p "$tmp/view/fat:/_dsimusic/themes"
cp -R "$tmp/fat:/_dsimusic/themes/crystal" "$tmp/view/fat:/_dsimusic/themes/"
cp "$tmp/fat:/01.mp3" "$tmp/fat:/02.flac" "$tmp/view/fat:/"
python3 view_fixtures.py "$tmp/view/fat:/" > "$tmp/before"
(cd "$tmp/view" && "$bin" view)
python3 view_fixtures.py "$tmp/view/fat:/" verify > "$tmp/after"
cmp "$tmp/before" "$tmp/after"
cp "$tmp/view/"*.raw build/screens/
# Test original movie files, including the explicit X-menu paths. Keep
# source checksums independent of the player's own settings and caches.
mkdir "$tmp/movies"
python3 make_movie_extras.py "$tmp/movies/fat:" > "$tmp/clips"
tail -1 "$tmp/clips"
mkdir -p "$tmp/movies/fat:/_dsimusic/themes"
cp -R "$tmp/fat:/_dsimusic/themes/crystal" "$tmp/movies/fat:/_dsimusic/themes/"
(cd "$tmp/movies" && sha256sum fat:/*.* > ../movies.sha256 && "$bin" extras &&
    sha256sum --quiet -c ../movies.sha256)
python3 test_mpeg_frames.py
(cd "$tmp" && "$bin" && "$bin" restore)
skins="$tmp/fat:/_dsimusic/themes"
for name in extra1 zzbad; do
    cp -R "$skins/crystal" "$skins/$name"
done
printf DPAK >"$skins/zzbad/theme.pak"
packs=$(( $(grep -c . ../tools/themes.txt) + 2 ))
(cd "$tmp" && "$bin" many "$packs")
mkdir -p "$tmp/flat/fat:/"
(cd "$tmp/flat" && "$bin" flat)
# Bottom screen composition. The same scripted input once composed and once
# drawn in place (no back buffer): the composed run never shows a state in
# between, the in-place run reproduces them, and both end every frame with
# the same pixels. The Wi-Fi panel runs with a scripted link state.
for run in compose panel; do
    exe="$bin"
    if [ "$run" = panel ]; then exe="$PWD/build/test_panel"; fi
    for mode in composed direct; do
        mkdir -p "$tmp/$run-$mode/fat:/_dsimusic/themes"
        cp -R ../../artifacts/themes/* "$tmp/$run-$mode/fat:/_dsimusic/themes/"
        cp "$tmp/fat:/01.mp3" "$tmp/fat:/02.flac" "$tmp/$run-$mode/fat:/"
    done
    (cd "$tmp/$run-composed" && "$exe" "$run")
    (cd "$tmp/$run-direct" && "$exe" "$run" direct)
    cmp "$tmp/$run-composed/frames.txt" "$tmp/$run-direct/frames.txt"
    echo "$run: $(wc -l < "$tmp/$run-composed/frames.txt") frames pixel-identical composed and in place"
done
# Panel pages for inspection only: not part of the screen gallery.
mkdir -p build/panel-screens
cp "$tmp/panel-composed/"panel-*.raw build/panel-screens/
cp "$tmp/"*.raw build/screens/
cmp "$tmp/fat:/_dsimusic/Play-0001.csv" "$tmp/fat:/_dsimusic/Play-0002.csv"
mkdir -p build/diagnostics
cp "$tmp/fat:/_dsimusic/"{Play-0001.csv,Read-0001.txt} build/diagnostics/
python3 test_diagnostics.py
mkdir -p "$tmp/flow/sd:/_dsimusic/themes" "$tmp/flow/sd:/_dsiplayer" "$tmp/flow/sd:/System Volume Information"
cp -R ../../artifacts/themes/crystal "$tmp/flow/sd:/_dsimusic/themes/"
for i in $(seq 1 35); do
    src=tiles
    if ((i%2)); then src=art; fi
    cp build/media/"$src".mp3 "$tmp/flow/sd:/$i.mp3"
done
(cd "$tmp/flow" && "$bin" covers)
cp "$tmp/flow/"*.raw build/screens/
