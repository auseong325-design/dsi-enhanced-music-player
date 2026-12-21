#!/usr/bin/env bash
set -euo pipefail
# Run in WSL Ubuntu. Uses an existing official Wonderful installation.
if [[ ! -x /opt/wonderful/bin/wf-pacman ]]; then
    printf 'Install Wonderful first: https://wonderful.asie.pl/wiki/doku.php?id=getting_started\n' >&2
    exit 1
fi
export PATH="/opt/wonderful/bin:$PATH"
wf-pacman -S --needed --noconfirm blocksds-toolchain blocksds-docs toolchain-llvm-teak-llvm
wf-pacman -Q blocksds-toolchain blocksds-docs toolchain-llvm-teak-llvm
