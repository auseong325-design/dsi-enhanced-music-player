#!/usr/bin/env bash
# The parts of test_wifi.sh for the song of the PC over the link (LINK_SONG).
# From the root of the sources, in WSL with Windows .NET.
#   test_wifi_song.sh link STAGE CASES TLS       the console's song over real TLS: keys, notes, files between, cuts, an older player
#   test_wifi_song.sh dsi STAGE CASES FIXTURE    the whole player of wifi_fixture.sh, playing FLAC 24/96, cut 20 times, left alone,
#                                                the page of the remote control in both languages. PARTS="page page-en": only these
set -euo pipefail
what=$1 stage=$2 cases=$3 from=$4
out=$cases/song-build
dotnet.exe build tools/desktop-tests/song/SongTests.csproj -c Release --nologo -v q --artifacts-path "$(wslpath -w "$out")"
suite=$(wslpath -w "$(ls "$out"/bin/SongTests/release*/SongTests.dll | head -1)")
if [ "$what" = link ]; then
    lib=player/experiments/wifi app=player/arm9/source tests=player/tests/wifi usb=player/experiments/usb
    flags=(-std=gnu11 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-sign-compare -Wno-format-truncation
           -I"$lib" -Iplayer/engine -Iplayer/codecs/drflac -I"$from/include" -L"$from/library")
    link=("$lib"/{files,match,tls}.twl.c player/engine/formats.twl.c)
    libs=(-lmbedtls -lmbedx509 -lmbedcrypto)
    gcc "${flags[@]}" -DMUSIC_USB -DMUSIC_UI_TEST -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all \
        -Wl,--wrap=malloc -Iplayer/tests/nds_mock -I"$app" -Iplayer/common -I"$usb" \
        "${link[@]}" "$lib/song_link.twl.c" "$usb/arm9/song.twl.c" "$tests/song_client.c" "${libs[@]}" -o "$stage/song"
    # Without a handler: it answers like a player that does not know the song.
    gcc "${flags[@]}" "${link[@]}" "$tests/client.c" "${libs[@]}" -o "$stage/songless"
    dotnet.exe "$suite" --link "$(wslpath -w "$cases/song-link")" "$stage/song" "$stage/songless"
else
    in=$cases/song-in; mkdir -p "$in"
    # Two tones, and noise above all that is heard: it is read and decoded like dense music.
    ffmpeg -loglevel error -nostdin -y -f lavfi -i 'aevalsrc=0.36*sin(2*PI*601*t)|0.24*sin(2*PI*1103*t):s=96000:d=300' \
        -f lavfi -i 'anoisesrc=r=96000:a=0.25:d=300:s=7' -filter_complex \
        '[1]highpass=f=36000:p=2,highpass=f=36000:p=2,highpass=f=36000:p=2,highpass=f=36000:p=2,aformat=channel_layouts=mono,pan=stereo|c0=c0|c1=c0[n];[0][n]amix=inputs=2:normalize=0' \
        -c:a flac -sample_fmt s32 -bits_per_raw_sample 24 -metadata title='DSi Link' -metadata artist='ARM9' "$in/A.flac"
    cp "$from/player/dsi_music.nds" "$in/"
    for part in ${PARTS:-song cuts idle page page-en}; do
        dotnet.exe "$suite" --dsi "$(wslpath -w "$cases/song-$part")" "$from/run" "$(wslpath -w "$in/dsi_music.nds")" "$(wslpath -w "$in/A.flac")" "$part"
    done
fi
