#!/usr/bin/env bash
set -euo pipefail
root=${1:?project root}
out=${2:?build log directory}
dest=${3:?license directory}
bash scripts/wifi_tls.sh arm player/build/tls "${MUSIC_TLS_CACHE:-$root/tools/downloads}" \
    player/experiments/wifi/music_tls_config.h >"$out/tls.log" 2>&1 || { tail -25 "$out/tls.log"; exit 1; }
python3 scripts/wifi_sections.py
cp player/build/tls/LICENSE "$dest"/Mbed-TLS-LICENSE.txt
cp "$BLOCKSDS"/libs/dswifi/COPYING "$dest"/DSWifi-LICENSE.txt
cp "$BLOCKSDS"/libs/dswifi/COPYING.lwip "$dest"/lwip-LICENSE.txt
cp "$BLOCKSDS"/libs/dswifi/COPYING.mbedtls "$dest"/DSWifi-Mbed-TLS-LICENSE.txt
