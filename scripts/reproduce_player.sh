#!/usr/bin/env bash
# Run from a working checkout. Never replace the original build, logs or SD.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
head=$(git rev-parse --verify HEAD)
echo "Checking committed sources $head"
if [[ -n "$(git status --porcelain --untracked-files=normal -- player scripts)" ]]; then
    echo "Uncommitted player/scripts changes are excluded from this comparison." >&2
fi
stage=$(mktemp -d /tmp/dsimusic.repro.XXXXXXXX)
trap 'rm -rf -- "$stage"' EXIT
git archive --format=tar "$head" player scripts | tar --no-same-owner -xf - -C "$stage"
base=artifacts/music
files=(dsi_music.nds)
manifests=(player-files.sha256 dsi_music.sha256)
while IFS= read -r theme; do
    files+=("themes/${theme%$'\r'}/theme."{ini,pak})
done < "$stage/player/tools/themes.txt"
for f in "${files[@]}"; do
    if [[ ! -f "$base/$f" ]]; then
        echo "Missing initial build file: $base/$f. Build the selected targets before comparing." >&2
        exit 1
    fi
done

cd "$stage"
export TEAKRA_SOURCE="$root/research/upstream/teakra"
run_build() {
    local name=$1
    shift
    echo "Rebuilding $name"
    if ! "$@" >"$name.log" 2>&1; then
        tail -40 "$name.log" >&2
        exit 1
    fi
}
# The original standard build includes the full host/ARM suite. This pass
# repeats artifact generation and link/ROM checks from the Git tree.
run_build standard env MUSIC_TLS_CACHE="$root/tools/downloads" SKIP_TESTS=1 bash scripts/build_player.sh
for f in "${files[@]}"; do
    cmp "$root/$base/$f" "$base/$f"
    (cd "$base" && sha256sum "$f")
done
for manifest in "${manifests[@]}"; do
    cmp "$root/$base/$manifest" "$base/$manifest"
    (cd "$base/$(dirname "$manifest")" && sha256sum --quiet -c "$(basename "$manifest")")
done
echo "Reproducibility PASS: ${#files[@]} files and ${#manifests[@]} manifests byte-identical to $head"
