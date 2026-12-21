#!/usr/bin/env bash
# Generates listening-test material from identical source signals:
#   flac/  -> this player (lossless)
#   mp3/   -> this player (LAME, gapless tags)
#   m4a/   -> built-in DSi Sound (AAC-LC 256 kbps, 44.1 kHz)
# Each test targets one prediction of docs/QUALITY_THEORY.ko.md.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=artifacts/listening_tests
rm -rf "$OUT"
mkdir -p "$OUT/wav" "$OUT/flac" "$OUT/mp3" "$OUT/m4a"
ff() { ffmpeg -hide_banner -loglevel error -y "$@"; }
R=44100

# 01: digital silence - hiss / noise floor.
ff -f lavfi -i "anullsrc=r=$R:cl=stereo" -t 30 -c:a pcm_s16le "$OUT/wav/01_silence.wav"
# 02: 1 kHz at -20 dBFS - distortion, cleanliness.
# (lavfi "sine" has amplitude 1/8 = -18 dBFS by default, so use aevalsrc.)
ff -f lavfi -i "aevalsrc='0.1*sin(2*PI*1000*t)':s=$R:d=20" -ac 2 -c:a pcm_s16le "$OUT/wav/02_1k_-20dB.wav"
# 03: 20 Hz -> 20 kHz log sweep at -12 dBFS - bandwidth, aliasing "birdies".
ff -f lavfi -i "aevalsrc='0.25*sin(2*PI*20*30/log(1000)*(exp(t/30*log(1000))-1))':s=$R:d=30" \
   -ac 2 -c:a pcm_s16le "$OUT/wav/03_sweep_20-20k.wav"
# 04: 15 / 16 / 17 / 18 / 19 kHz, 4 s each, -12 dBFS - where the top end stops.
ff -f lavfi -i "aevalsrc='0.25*sin(2*PI*(15000+1000*floor(t/4))*t)':s=$R:d=20" \
   -ac 2 -c:a pcm_s16le "$OUT/wav/04_hf_15-19k.wav"
# 05: 1 kHz fading -40 -> -90 dBFS - low-level graininess (dither vs truncation).
ff -f lavfi -i "aevalsrc='pow(10,(-40-50*t/30)/20)*sin(2*PI*1000*t)':s=$R:d=30" \
   -ac 2 -c:a pcm_s24le "$OUT/wav/05_fade_-40_-90.wav"
# 06: intersample overs: 11025 Hz at 0 dBFS, 45 deg phase (true peak +3 dBFS).
ff -f lavfi -i "aevalsrc='0.999*sin(2*PI*11025*t+PI/4)':s=$R:d=10" \
   -ac 2 -c:a pcm_s16le "$OUT/wav/06_intersample_over.wav"
# 07: pink noise L only, R only, both - channel separation / balance.
ff -filter_complex "anoisesrc=c=pink:r=$R:a=0.2:d=5,pan=stereo|c0=c0|c1=0*c0[l];\
anoisesrc=c=pink:r=$R:a=0.2:d=5:seed=2,pan=stereo|c0=0*c0|c1=c0[r];\
anoisesrc=c=pink:r=$R:a=0.2:d=5:seed=3,pan=stereo|c0=c0|c1=c0[b];[l][r][b]concat=n=3:v=0:a=1" \
   -c:a pcm_s16le "$OUT/wav/07_pink_L_R_both.wav"
# 08: gapless: one continuous 440 Hz tone split into three tracks. Any click
# or dropout at the joins is a gapless failure.
ff -f lavfi -i "aevalsrc='0.25*sin(2*PI*440*t)':s=$R:d=12" -ac 2 -c:a pcm_s16le "$OUT/wav/gapless_full.wav"
for i in 0 1 2; do
    ff -i "$OUT/wav/gapless_full.wav" -ss $((i * 4)) -t 4 -c:a pcm_s16le "$OUT/wav/08_gapless_part$((i + 1)).wav"
done
rm "$OUT/wav/gapless_full.wav"

for w in "$OUT"/wav/*.wav; do
    n=$(basename "$w" .wav)
    ff -i "$w" -c:a flac -metadata title="$n" -metadata album="DSi listening tests" "$OUT/flac/$n.flac"
    ff -i "$w" -c:a libmp3lame -b:a 320k -metadata title="$n" -metadata album="DSi listening tests" "$OUT/mp3/$n.mp3"
    ff -i "$w" -c:a aac -b:a 256k -ar 44100 -sample_fmt fltp -metadata title="$n" "$OUT/m4a/$n.m4a"
done
rm -rf "$OUT/wav"
# CRC32.txt per folder: the player's storage read check (Y in the list)
# compares its reads with these.
for d in flac mp3; do
    (cd "$OUT/$d" && python3 -c "
import glob, zlib
for f in sorted(glob.glob('*.$d')):
    print('%08x  %s' % (zlib.crc32(open(f, 'rb').read()), f))
" > CRC32.txt)
done
echo "Listening tests written to $OUT"
ls "$OUT"/*
