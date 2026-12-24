#!/usr/bin/env bash
# Decoder tests against ffmpeg: FLAC must be bit-exact, MP3 must match ffmpeg's
# gapless length exactly and reach a minimum SNR (Helix is fixed-point, ffmpeg
# is floating point, so they are not bit-identical).
set -euo pipefail
cd "$(dirname "$0")"
B=build
M=$B/media
mkdir -p "$M"
DEC=$B/decode_file
fails=0

ff() { ffmpeg -hide_banner -loglevel error -y "$@"; }

# 12 s of music-like test signal: two tones + pink-ish noise, stereo-different.
SRC="sine=f=220:d=12[a];sine=f=3500:d=12[b];anoisesrc=d=12:c=pink:a=0.25:seed=47605[n];[a][b][n]amix=inputs=3:normalize=0,volume=0.9[m];[m]asplit[l][r0];[r0]adelay=7[r];[l][r]join=inputs=2:channel_layout=stereo"

make_src() {  # rate
    ff -f lavfi -i "$SRC" -ar "$1" -c:a pcm_s32le "$M/src_$1.wav"
}

for r in 44100 48000 96000 22050; do make_src $r; done

ff -i "$M/src_44100.wav" -c:a flac -sample_fmt s16 -metadata title="Test Title 한글" -metadata artist="Artist" -metadata album="Album" "$M/f16_44k.flac"
ff -i "$M/src_48000.wav" -c:a flac -sample_fmt s32 "$M/f24_48k.flac"
ff -i "$M/src_96000.wav" -c:a flac -sample_fmt s32 "$M/f24_96k.flac"
ff -i "$M/src_44100.wav" -ac 1 -c:a flac -sample_fmt s16 "$M/f16_44k_mono.flac"
ff -i "$M/src_44100.wav" -c:a libmp3lame -b:a 128k -id3v2_version 3 -metadata title="MP3 제목" -metadata artist="Artist" "$M/m128_44k.mp3"
ff -i "$M/src_44100.wav" -c:a libmp3lame -b:a 320k "$M/m320_44k.mp3"
ff -i "$M/src_44100.wav" -c:a libmp3lame -q:a 2 "$M/mv2_44k.mp3"
ff -i "$M/src_48000.wav" -c:a libmp3lame -b:a 192k -id3v2_version 4 -metadata title="v2.4" "$M/m192_48k.mp3"
ff -i "$M/src_22050.wav" -ac 1 -c:a libmp3lame -b:a 64k "$M/m64_22k_mono.mp3"

check() { if "$@"; then :; else fails=$((fails+1)); fi; }

for f in f16_44k f24_48k f24_96k f16_44k_mono; do
    echo "== $f.flac"
    $DEC info "$M/$f.flac" | head -2
    ch=$(ffprobe -v error -show_entries stream=channels -of csv=p=0 "$M/$f.flac")
    ff -i "$M/$f.flac" -f s32le -c:a pcm_s32le "$M/$f.ref"
    $DEC raw "$M/$f.flac" "$M/$f.ours" > /dev/null
    check python3 compare_pcm.py exact "$M/$f.ours" "$M/$f.ref"
    $DEC seek "$M/$f.flac" 100000 20000 "$M/$f.seek" > /dev/null 2>&1
    check python3 compare_pcm.py segment "$M/$f.seek" "$M/$f.ref" 100000 "$ch"
done

for f in m128_44k m320_44k mv2_44k m192_48k m64_22k_mono; do
    echo "== $f.mp3"
    $DEC info "$M/$f.mp3" | head -2
    ff -i "$M/$f.mp3" -f s32le -c:a pcm_s32le "$M/$f.ref"
    $DEC raw "$M/$f.mp3" "$M/$f.ours" > /dev/null
    check python3 compare_pcm.py snr "$M/$f.ours" "$M/$f.ref" 60
    ch=$(ffprobe -v error -show_entries stream=channels -of csv=p=0 "$M/$f.mp3")
    for at in 111 200000 248731; do
        n=10000
        check "$DEC" seek "$M/$f.mp3" "$at" "$n" "$M/$f.seek"
        check python3 compare_pcm.py segment "$M/$f.seek" "$M/$f.ours" "$at" "$ch" "$n"
    done
done

echo "== ID3 / Vorbis comments, including ReplayGain and Korean text"
for f in m128_44k.mp3 m192_48k.mp3 f16_44k.flac; do
    args=()
    if [ "$f" = m128_44k.mp3 ]; then args=(-id3v2_version 3); fi
    ff -i "$M/$f" -c copy "${args[@]}" -metadata genre="가요" -metadata track="4/16" -metadata disc=2 \
        -metadata REPLAYGAIN_TRACK_GAIN="-4.57 dB" -metadata replaygain_album_gain="+1.00 dB" \
        -metadata REPLAYGAIN_TRACK_PEAK=0.919435 -metadata REPLAYGAIN_ALBUM_PEAK=1.0351 "$M/rg-$f"
    $DEC info "$M/rg-$f" > "$M/tags.log"
    check grep -Fx "genre=가요 track=4 disc=2 rg=3,-457,100,919435,1035100" "$M/tags.log"
done

echo "== resample to 47.605 kHz"
out=$($DEC resample "$M/f16_44k.flac" "$M/f16_44k.47k")
echo "$out"
frames=$(echo "$out" | sed -n 's/frames=\([0-9]*\).*/\1/p')
src=$((12 * 44100))
# Expected from the table actually used (L/M for 44.1 kHz).
expect=$(python3 -c "print(round($src * 95 / 88))")
python3 -c "import sys; d=abs($frames-$expect); print(('ok' if d<=48 else 'FAIL')+' output length %d, expected about %d' % ($frames, $expect)); sys.exit(d>48)" || fails=$((fails+1))

echo "== embedded cover art location"
ff -f lavfi -i "testsrc=s=300x300:d=1" -frames:v 1 "$M/cover.jpg"
ff -i "$M/m128_44k.mp3" -i "$M/cover.jpg" -map 0:a -map 1:v -c copy -id3v2_version 3 \
    -metadata:s:v title="Album cover" -metadata:s:v comment="Cover (front)" "$M/art.mp3"
ff -i "$M/f16_44k.flac" -i "$M/cover.jpg" -map 0:a -map 1:v -c copy -disposition:v attached_pic "$M/art.flac"
for f in art.mp3 art.flac; do
    loc=$($DEC info "$M/$f" | sed -n 's/^art=//p')
    python3 - "$M/$f" "$M/cover.jpg" "$loc" "$f" <<'PY' || fails=$((fails+1))
import sys
data = open(sys.argv[1], 'rb').read()
cover = open(sys.argv[2], 'rb').read()
off, size = map(int, sys.argv[3].split(','))
ok = size == len(cover) and data[off:off + size] == cover
print(('ok' if ok else 'FAIL') + ' %s art at %d, %d bytes (cover %d bytes)' % (sys.argv[4], off, size, len(cover)))
sys.exit(0 if ok else 1)
PY
done

echo "== embedded JPEG and PNG pixels"
ff -f lavfi -i "testsrc=s=201x197:d=1" -frames:v 1 "$M/tiles.png"
ff -i "$M/m128_44k.mp3" -i "$M/tiles.png" -map 0:a -map 1:v -c copy -id3v2_version 4 \
    -metadata:s:v title="Front" -metadata:s:v comment="Cover (front)" "$M/tiles.mp3"
ff -i "$M/f16_44k.flac" -i "$M/tiles.png" -map 0:a -map 1:v -c copy -disposition:v attached_pic "$M/tiles.flac"
for src in art tiles; do
    for fmt in mp3 flac; do
        $DEC art "$M/$src.$fmt" "$M/$src.$fmt.raw" || fails=$((fails+1))
    done
    cmp "$M/$src.mp3.raw" "$M/$src.flac.raw" || fails=$((fails+1))
done
if cmp -s "$M/art.mp3.raw" "$M/tiles.mp3.raw"; then fails=$((fails+1)); fi

python3 - "$M" <<'PY' || fails=$((fails+1))
from pathlib import Path
from PIL import Image
import numpy as np
import sys
base = Path(sys.argv[1])
p = np.fromfile(base/"art.mp3.raw","<u2").reshape(96,96)
actual = np.stack([((p>>i)&31).astype("f4")*255/31 for i in (0,5,10)],axis=-1)
pixels = np.asarray(Image.open(base/"cover.jpg")).astype("f4").reshape(150,2,150,2,3).mean(axis=(1,3))
edge = np.arange(97)*150//96
ref = np.array([[pixels[edge[y]:edge[y+1],edge[x]:edge[x+1]].mean(axis=(0,1))
                 for x in range(96)] for y in range(96)])
error = np.abs(actual-ref)
print(f"JPEG RGB888 mean absolute error {error.mean():.2f}, max {error.max():.2f}")
assert error.mean() < 4 and error.max() < 64
PY

echo "== s16 path (player) vs Q31 path, bit-exact"
for f in f16_44k.flac f16_44k_mono.flac m128_44k.mp3 m192_48k.mp3 m64_22k_mono.mp3; do
    $DEC resample "$M/$f" "$M/$f.q31" > /dev/null
    $DEC resample16 "$M/$f" "$M/$f.s16" > /dev/null
    if cmp -s "$M/$f.q31" "$M/$f.s16"; then echo "ok $f"; else echo "FAIL $f differs"; fails=$((fails+1)); fi
done

echo "== held in parts (USB from the cartridge) vs the file"
for f in f24_96k.flac f16_44k.flac m320_44k.mp3 mv2_44k.mp3; do
    ok=1
    $DEC raw "$M/$f" "$M/$f.file" > /dev/null
    IN_PARTS=1 $DEC raw "$M/$f" "$M/$f.parts" > /dev/null
    cmp -s "$M/$f.file" "$M/$f.parts" || ok=0
    for at in 90 131072 400001; do
        $DEC seek "$M/$f" $at 9000 "$M/$f.file" > /dev/null 2>&1
        IN_PARTS=1 $DEC seek "$M/$f" $at 9000 "$M/$f.parts" > /dev/null 2>&1
        cmp -s "$M/$f.file" "$M/$f.parts" || ok=0
    done
    if [ $ok = 1 ]; then echo "ok $f"; else echo "FAIL $f differs"; fails=$((fails+1)); fi
done

if [ "$fails" -eq 0 ]; then echo "ALL DECODER TESTS PASS"; else echo "$fails DECODER TEST FAILURES"; fi
exit $fails
