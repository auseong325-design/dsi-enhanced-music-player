#!/usr/bin/env bash
# Build a fresh standalone ROM without touching the legacy build or its test files.
set -euo pipefail
# Parse the whole job before compilation. An edit during a long build must
# not change which tests and artifact copy run at the end of that build.
{
cd "$(dirname "$0")/.."
root="$PWD"
out="$root/artifacts/music"
mkdir -p "$out"
# Avoid stale Windows objects and absolute dependency paths from earlier builds.
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
tar --exclude=bin --exclude=obj --exclude=build --exclude=target --exclude='*.nds' --exclude=__pycache__ --exclude=player/switcher \
    -cf - player scripts | tar -C "$stage" -xf -
cd "$stage"
. scripts/wsl_env.sh
export PATH="$HOME/.cargo/bin:$PATH"
export RUSTFLAGS="--remap-path-prefix=$HOME=/builder"
mkdir -p artifacts
exec > >(tee "$out/build-player.log") 2>&1

bash scripts/build_links.sh "$root" "$out" artifacts
python3 player/tools/gen_src_tables.py > /dev/null
if ! make -C player -j4 MUSIC_USB=1 MUSIC_WIFI=1 >"$out/compiler.log" 2>&1; then
    tail -100 "$out/compiler.log"
    exit 1
fi
grep -E '(warning:|error:|NDSTOOL)' "$out/compiler.log" || true

# The DSP program's data must stay below the shared control block.
bss_end=$(awk '/__bss_end = \./ {print $1}' player/build/teak.map)
word_end=$(( (0x$bss_end - 0x10000000) / 2 ))
if [ "$word_end" -ge $((0x3F00)) ]; then
    echo "FAIL: DSP data ends at word $(printf 0x%X $word_end), overlaps IPC_CTRL_ADDR" >&2
    exit 1
fi
printf 'DSP data ends at word 0x%X (limit 0x3F00): ok\n' "$word_end"

# Guard against the Teak LLVM constant-index bug (P[k] emitted as base+2k):
# every absolute operand in the control block must stay within its 32 words (0x3F00-0x3F1F).
"$WONDERFUL_TOOLCHAIN/toolchain/llvm-teak/bin/clang" --target=teak -march=teak -O2 -std=gnu17 \
    -ffreestanding -fno-builtin -nostdlib -D__NDS__ -DTEAK -Iplayer/common \
    -I"$BLOCKSDS/libs/libteak/include" -S player/teak/source/main.c -o player/build/teak_main.s > /dev/null 2>&1
bad=$(grep -oE '\[0x3f[0-9a-f]+\]' player/build/teak_main.s | grep -vE '\[0x3f[01][0-9a-f]\]' || true)
if [ -n "$bad" ]; then
    echo "FAIL: DSP code addresses outside the control block: $bad" >&2
    exit 1
fi
echo "DSP control-block addressing: ok"

if grep -E 'codecs/xvid/|m4v_decode|arm9/source/(xp/|vista/|shell/|net\.c|sfx\.c)|experiments/teak/|scope_display' player/build/arm{7,9}.map; then
    echo "FAIL: excluded desktop, legacy network or Teak lab linked"
    exit 1
fi
for symbol in mq_build mq_order music_collect music_queue_edit music_sort_entries music_next music_move music_mark music_bounds music_elapsed music_seek_frame \
        music_limit music_read_tag music_playlist_line music_lrc_decode music_lrc_parse music_settings \
        music_index_valid music_snapshot_valid music_query music_match music_png analyze_pcm mp3_capture mp3_restore \
        music_text music_ebook_links music_office_links music_hwp_open music_view_kind music_pdf music_tiff_strip music_palm_read music_zip_read music_ebook_text \
        music_mp4 music_packets music_transport avc_picture h264bsdDecode AACDecode mpeg1_decode mp2_decode \
        movie_vp8_decode movie_opus_frame movie_vorbis_frame; do
    grep -Eq "[[:space:]]$symbol$" player/build/arm9.map || { echo "Missing $symbol"; exit 1; }
done
echo "Player + Rust queue link map: ok"
bash scripts/check_links.sh unified artifacts
python3 scripts/check_arm9_memory.py > artifacts/arm9-memory.txt || { tail -45 artifacts/arm9-memory.txt; exit 1; }
head -5 artifacts/arm9-memory.txt
tail -1 artifacts/arm9-memory.txt
python3 player/tools/make_theme.py artifacts/themes
cp player/dsi_music.nds artifacts/dsi_music.nds
"$BLOCKSDS/tools/ndstool/ndstool" -i artifacts/dsi_music.nds > artifacts/player-rom-info.txt
python3 scripts/check_rom.py artifacts/dsi_music.nds
(cd artifacts
    sha256sum dsi_music.nds > dsi_music.sha256
    theme_files=()
    while IFS= read -r theme; do
        theme_files+=("themes/${theme%$'\r'}/theme."{ini,pak})
    done < ../player/tools/themes.txt
    sha256sum dsi_music.nds "${theme_files[@]}" > player-files.sha256
)

if [ "${SKIP_TESTS:-0}" != 1 ]; then
    bash scripts/check_rust_arm9.sh "$PWD/player/rust/queue/target"
    # Use generated themes plus a legacy fixture to test SD isolation.
    gcc -std=gnu11 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Iplayer/arm9/source -Iplayer/engine player/tests/test_music.c \
        player/arm9/source/{skin,config,storage,readcheck}.c player/engine/eq.c player/engine/eq_tables.c \
        player/rust/queue/target/release/libmusic_queue.a -o test_music
    mkdir -p sd/_dsimusic/themes/legacy sd/_dsiplayer
    cp -R artifacts/themes/. sd/_dsimusic/themes/
    cp artifacts/themes/matte/theme.pak sd/_dsimusic/themes/legacy/
    echo layout=xp >sd/_dsimusic/themes/legacy/theme.ini
    echo old >sd/_dsiplayer.cfg
    echo xp >sd/_dsiplayer/theme.txt
    (cd sd && ../test_music "$(grep -c . ../player/tools/themes.txt)" && grep -qx old _dsiplayer.cfg && grep -qx xp _dsiplayer/theme.txt)
    make -C player/tests stream | tail -2
    make -C player/tests all > /dev/null
    player/tests/build/test_dsp | tail -1
    player/tests/build/test_analyzer
    player/tests/build/test_spu | tail -1
    player/tests/build/test_resampler | tail -7
    player/tests/build/test_eq | tail -2
    player/tests/build/test_eq_peak
    player/tests/build/test_tone
    player/tests/build/test_typing
    bash player/tests/test_decoders.sh | tail -1
    make -C player/tests -j4 long | tail -5
    if [ -f "$out/../perf_tests/CRC32.txt" ] && [ -f "$out/../listening_tests/flac/CRC32.txt" ] &&
       [ -f "$out/../listening_tests/mp3/CRC32.txt" ]; then
        python3 player/tests/test_reference.py "$out/.." | tee artifacts/reference.log | tail -1
    else
        echo "SKIPPED: optional generated listening and stress set unavailable"
    fi
    make -C player/tests -j4 covers | tail -5
    make -C player/tests -j4 reading | tail -2
    make -C player/tests -j4 integration | tail -2
    for part in opening drawer flip tapes booth scan docs subs songs films toy_physics pocket presses; do
        make -C player/tests -j4 "$part" | tail -2
    done
    make -C player/tests -j4 ui | tee artifacts/ui-test.log | grep -E "PASS|Leaving directory"
    mkdir -p artifacts/screens
    for raw in player/tests/build/screens/*.raw; do
        name=$(basename "$raw" .raw)
        ffmpeg -v error -y -f rawvideo -pixel_format bgr555le -video_size 256x384 \
            -i "$raw" -frames:v 1 "artifacts/screens/$name.png"
    done
    # ARM9 code paths under the same qemu-arm as the Rust ABI probe.
    if [ -x "${QEMU:-}" ]; then
        bash player/tests/arm_selftest.sh
        bash player/tests/arm_spu.sh
        bash player/tests/arm_filters.sh
        bash player/tests/arm_pipeline.sh
        bash player/tests/arm_movies.sh
        bash player/tests/arm_m4v.sh
        bash player/tests/arm_pocket.sh
    else
        echo "SKIPPED: qemu-arm unavailable"
    fi
else
    echo "SKIPPED: SKIP_TESTS=1"
fi
cp player/build/arm{7,9}.{map,elf} artifacts/
cp -R artifacts/. "$out/"
echo "Built artifacts/music/dsi_music.nds"
# Do not try to parse a new file tail if a later edit lengthens this script.
exit 0
}
