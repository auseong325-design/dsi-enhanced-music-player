# Source from WSL scripts: toolchain paths for BlocksDS + Teak.
export WONDERFUL_TOOLCHAIN=/opt/wonderful
export BLOCKSDS=/opt/wonderful/thirdparty/blocksds/core
export BLOCKSDSEXT=/opt/wonderful/thirdparty/blocksds/external
export PATH="$WONDERFUL_TOOLCHAIN/bin:$PATH"
# Prefer an explicit user-mode emulator, then our extracted copy, then PATH.
if [[ -z "${QEMU:-}" ]]; then
    if [[ -x "$HOME/qemu/root/usr/bin/qemu-arm" ]]; then
        export QEMU="$HOME/qemu/root/usr/bin/qemu-arm"
    elif command -v qemu-arm >/dev/null; then
        QEMU=$(command -v qemu-arm)
        export QEMU
    fi
fi
