#!/usr/bin/env bash
# The parts of test_wifi.sh that keep a card the same as the PC. From the root
# of the sources, in WSL with Windows .NET.
#   test_wifi_sync.sh link STAGE CASES TLS       the console's files and records over real TLS, cut at many bytes
#   test_wifi_sync.sh dsi STAGE CASES FIXTURE    the whole player of wifi_fixture.sh, while it plays
set -euo pipefail
what=$1 stage=$2 cases=$3 from=$4
project=tools/desktop-tests/sync/SyncTests.csproj
out=$cases/sync-build
dotnet.exe build "$project" -c Release --nologo -v q --artifacts-path "$(wslpath -w "$out")"
suite=$(wslpath -w "$(ls "$out"/bin/SyncTests/release*/DesktopTests.dll | head -1)")
if [ "$what" = link ]; then
    lib=player/experiments/wifi app=player/arm9/source tests=player/tests/wifi
    flags=(-std=gnu11 -O2 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-sign-compare -Wno-format-truncation
           -I"$lib" -Iplayer/engine -Iplayer/codecs/drflac -I"$from/include" -L"$from/library")
    link=("$lib"/{files,match,tls}.twl.c player/engine/formats.twl.c "$tests/client.c")
    libs=(-lmbedtls -lmbedx509 -lmbedcrypto)
    # With the records of the card, and as a player before 0.62 answers.
    gcc "${flags[@]}" -DMATCH_CARD -fsanitize=address,undefined -fno-sanitize-recover=all -Iplayer/tests/nds_mock -I"$app" -Iplayer/common \
        "${link[@]}" "$tests/match_player.c" "$lib/match_card.twl.c" "$app"/{heard.twl.c,heard_now.twl.c,storage.c} player/studio.twl/notes.c \
        "${libs[@]}" -o "$stage/match"
    gcc "${flags[@]}" "${link[@]}" "${libs[@]}" -o "$stage/plain"
    bash player/tests/sync/run.sh "$cases/months" 200
    dotnet.exe "$suite" "$(wslpath -w "$cases/sync-files")" "$(wslpath -w "$PWD/player/tests/sync/cases")" "$(wslpath -w "$cases/months")"
    dotnet.exe "$suite" --link "$(wslpath -w "$cases/sync-link")" "$stage/match" "$stage/plain"
else
    in=$cases/sync-in; mkdir -p "$in"
    ffmpeg -loglevel error -nostdin -y -f lavfi -i 'aevalsrc=0.36*sin(2*PI*601*t)|0.24*sin(2*PI*1103*t):s=44100:d=240' \
        -c:a libmp3lame -b:a 192k -metadata title='DSi Link' -metadata artist='ARM9' "$in/A.mp3"
    ffmpeg -loglevel error -nostdin -y -f lavfi -i 'sine=frequency=880:sample_rate=32000:duration=100' \
        -c:a libmp3lame -b:a 64k -metadata title='PC Selection' -metadata artist='Link' "$in/second.mp3"
    cp "$from/player/dsi_music.nds" "$in/"
    dotnet.exe "$suite" --dsi "$(wslpath -w "$cases/sync-dsi")" "$from/run" "$(wslpath -w "$in/dsi_music.nds")" "$(wslpath -w "$in/A.mp3")" \
        "$(wslpath -w "$in/second.mp3")" "$(wslpath -w "$PWD/artifacts/music/themes/crystal")"
fi
