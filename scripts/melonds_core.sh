# Shared by test_melonds.sh and test_wifi.sh. Requires $stage, $flavor and $root.
# No BIOS, firmware or NAND dumps are used. Direct boot with built-in
# FreeBIOS is tested against this exact API and SD write implementation.
commit=068ef39083b4983819ee4ee25c748ff4be59f049
checkout="${MELONDS_SOURCE:-$root/research/upstream/melonDS-core}"
cd "$stage"
if ! git -C "$checkout" cat-file -e "$commit^{commit}" 2>/dev/null; then
    checkout="$stage/upstream"
    git init -q --bare "$checkout"
    git -C "$checkout" fetch -q --no-tags --depth=1 https://github.com/melonDS-emu/melonDS.git "$commit"
fi
mkdir source
git -C "$checkout" archive "$commit" | tar -C source -xf -
if [[ "$flavor" == teak-dma ]]; then
    echo "Teakra DMA 0x4000 adapter for temporary melonDS sources; original ROM"
    python3 "$root/scripts/teak_dma_test.py" source/src/teakra
fi
echo "Building melonDS $commit (interpreter, software video)"
cmake -S source -B core -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release \
      -DENABLE_OGLRENDERER=OFF -DENABLE_GDBSTUB=OFF -DENABLE_JIT=OFF \
      -DENABLE_LTO_RELEASE=OFF -DBUILD_QT_SDL=OFF >core.log 2>&1 &&
    cmake --build core --target core -j4 >>core.log 2>&1 || { tail -40 core.log; exit 1; }
