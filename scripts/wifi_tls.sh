#!/usr/bin/env bash
# Pin the official Mbed TLS release archive. The GitHub source snapshot
# omits generated files. Neither builds nor packages contain any credentials.
set -euo pipefail
kind=${1:?arm or host}
dst=${2:?private build directory}
cache=${3:?archive cache}
config=${4:?configuration path}
ver=3.6.8
name=mbedtls-$ver.tar.bz2
hash=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
mkdir -p "$dst" "$cache"
dst=$(realpath "$dst")
cache=$(realpath "$cache")
if [ ! -e "$cache/$name" ]; then
    temp=$(mktemp "$cache/tls.XXXXXXXX")
    trap 'rm -f -- "$temp"' EXIT
    curl -fsSL --retry 2 --proto '=https' --proto-redir '=https' \
        "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$ver/$name" -o "$temp"
    echo "$hash  $temp" | sha256sum --check
    mv -n -- "$temp" "$cache/$name"
fi
echo "$hash  $cache/$name" | sha256sum --check
tar -xjf "$cache/$name" --strip-components=1 -C "$dst"
cp "$config" "$dst/include/mbedtls/mbedtls_config.h"
cd "$dst/library"
# Build from the same release/configuration for the host and console.
flags="-ffunction-sections -fdata-sections -fstack-usage -fno-strict-aliasing"
case "$kind" in
    arm)
        prefix="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-"
        flags="$flags -mcpu=arm946e-s+nofp -marm -mfloat-abi=soft -Os"
        ;;
    host) prefix=""; flags="$flags -O2";;
    *) exit 2;;
esac
make -s -j4 static CC="${prefix}gcc" AR="${prefix}ar" CFLAGS="$flags" 2>&1 || exit 1
