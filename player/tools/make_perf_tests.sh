#!/usr/bin/env bash
# Worst-case CPU load test files for the player (60 s each).
# Content: pink noise plus a tone sweep at -10 dBFS. Noise is the worst case
# for both codecs: MP3 uses the full bit budget, FLAC gets the largest
# residuals. Written to artifacts/perf_tests with a CRC32.txt for the
# on-device read check.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=artifacts/perf_tests
rm -rf "$OUT"
mkdir -p "$OUT"
ff() { ffmpeg -hide_banner -loglevel error -y "$@"; }

src() {  # rate
    echo "anoisesrc=c=pink:r=$1:a=0.25:d=60[n];aevalsrc='0.1*sin(2*PI*(200+3000*t)*t)|0.1*sin(2*PI*(300+2800*t)*t)':s=$1:d=60[t];[n][t]amix=inputs=2:normalize=0,pan=stereo|c0=c0|c1=c1"
}

ff -filter_complex "$(src 44100)" -c:a libmp3lame -b:a 320k "$OUT/p1_mp3_320k_44k.mp3"
ff -filter_complex "$(src 48000)" -c:a libmp3lame -b:a 192k "$OUT/p2_mp3_192k_48k.mp3"
ff -filter_complex "$(src 44100)" -ac 1 -c:a libmp3lame -b:a 128k "$OUT/p3_mp3_128k_mono.mp3"
ff -filter_complex "$(src 44100)" -c:a flac -sample_fmt s16 "$OUT/p4_flac_16_44k.flac"
ff -filter_complex "$(src 48000)" -c:a flac -sample_fmt s16 "$OUT/p5_flac_16_48k.flac"
ff -filter_complex "$(src 96000)" -c:a flac -sample_fmt s16 "$OUT/p6_flac_16_96k.flac"
ff -filter_complex "$(src 44100)" -c:a flac -sample_fmt s32 -bits_per_raw_sample 24 "$OUT/p7_flac_24_44k.flac"
ff -filter_complex "$(src 96000)" -c:a flac -sample_fmt s32 -bits_per_raw_sample 24 "$OUT/p8_flac_24_96k.flac"

(cd "$OUT" && python3 -c "
import glob, zlib
for f in sorted(glob.glob('*.mp3') + glob.glob('*.flac')):
    print('%08x  %s' % (zlib.crc32(open(f, 'rb').read()), f))
" > CRC32.txt)
ls -l "$OUT"
