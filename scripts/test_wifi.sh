#!/usr/bin/env bash
# Windows .NET and WSL interop. Each test has a disposable SD, a disposable
# PC identity and a loopback-only endpoint. Never read actual card contents.
set -euo pipefail
{
cd "$(dirname "$0")/.."
root=$PWD
command -v dotnet.exe >/dev/null || { echo "Needs Windows dotnet.exe in WSL PATH" >&2; exit 1; }
stage=$(mktemp -d /tmp/dsimusic.wifi.XXXXXXXX)
mkdir -p .local/wifi
cases=$(mktemp -d "$root/.local/wifi/interop.XXXXXXXX")
trap 'rm -rf -- "$stage" "$cases"' EXIT
tests=player/tests/wifi
lib=player/experiments/wifi
tls="$stage/tls"
export PYTHONDONTWRITEBYTECODE=1
ulimit -c 0
# Prevent new reader extensions from silently landing in the generic inbox.
python3 - <<'PY'
from pathlib import Path
import re
reader = Path("player/rust/queue/src/reader.rs").read_text().split("/// # Safety",1)[0]
wire = Path("tools/wifi/Wire.cs").read_text(encoding="utf8").split("internal static string Classify",1)[1].split("};",1)[0]
types = set(re.findall(r'b"([a-z0-9]+)"', reader))
missing = types - set(re.findall(r'"\.([a-z0-9]+)"', wire))
if missing:
    raise SystemExit(f"Missing Wi-Fi classifications: {sorted(missing)}")
print(f"PASS {len(types)} reader extensions classified")
rust = Path("player/rust/queue/src/formats.rs").read_text().split("pub(crate) fn music(",1)[0].split("const BOTH",1)[1]
table = Path("player/engine/formats.h").read_text().split("#define MUSIC_FORMATS",1)[1].split("#define SONG_MARK",1)[0]
pc = Path("tools/wifi/Wire.cs").read_text(encoding="utf8").split("formats = new(",1)[1].split(").Split",1)[0]
lists = [sorted(re.findall(p, s)) for p, s in ((r'"([a-z0-9]+)"', rust), (r'X\("([a-z0-9]+)"', table), (r'[a-z0-9]+', pc))]
if lists[0] != lists[1] or lists[0] != lists[2]:
    raise SystemExit("The music formats of formats.h, formats.rs and Wire.cs differ")
print(f"PASS {len(lists[0])} music extensions agree")
PY
dotnet.exe build "$tests/Integration.csproj" -c Release --nologo
suite=$(wslpath -w "$root/$tests/bin/Release/net10.0-windows/Integration.dll")
mkdir "$cases/test-host"
dotnet.exe "$suite" "$(wslpath -w "$cases/form")" --form
bash scripts/wifi_tls.sh host "$tls" "$root/tools/downloads" "$lib/music_tls_config.h" \
    >"$stage/tls.log" 2>&1 || { tail -20 "$stage/tls.log"; exit 1; }
flags=(-std=gnu11 -Wall -Wextra -Werror -I"$lib" -Iplayer/engine -Iplayer/codecs/drflac -I"$tls/include" -L"$tls/library")
gcc "${flags[@]}" -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
    -fno-sanitize-recover=all "$lib/files.twl.c" "$lib/match.twl.c" player/engine/formats.twl.c "$tests/test_files.c" \
    -lmbedcrypto -o "$stage/files"
"$stage/files"
gcc "${flags[@]}" -O2 "$lib/files.twl.c" "$lib/match.twl.c" player/engine/formats.twl.c "$lib/tls.twl.c" "$tests/client.c" \
    -lmbedtls -lmbedx509 -lmbedcrypto -o "$stage/client"
dotnet.exe "$suite" "$(wslpath -w "$cases/test-host")" "$stage/client"
bash scripts/test_wifi_sync.sh link "$stage" "$cases" "$tls"
bash scripts/test_wifi_song.sh link "$stage" "$cases" "$tls"
flavor=wifi
. "$root/scripts/melonds_core.sh"
cd "$root"
fixture="$stage/fixture"
bash scripts/wifi_fixture.sh "$fixture" "$stage"
bash scripts/test_wifi_sync.sh dsi "$stage" "$cases" "$fixture"
bash scripts/test_wifi_song.sh dsi "$stage" "$cases" "$fixture"
for path in radio manual; do
    folder="$cases/test-$path"
    mkdir -p "$folder/themes"
    while IFS= read -r theme; do
        cp -R "$root/artifacts/music/themes/${theme%$'\r'}" "$folder/themes/"
    done < "$root/player/tools/themes.txt"
    cp "$fixture/player/dsi_music.nds" "$fixture/A.mp3" "$fixture/choice.mp3" "$folder/"
    dotnet.exe "$suite" "$(wslpath -w "$folder")" "$fixture/run" "--$path"
done
}
