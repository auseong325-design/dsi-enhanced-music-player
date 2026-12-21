#!/usr/bin/env bash
# Check the actual linker gates, not just object presence.
set -euo pipefail
kind=${1:?usb, wifi or unified}
dest=${2:?evidence directory}
if [[ $kind == usb || $kind == unified ]]; then
    for symbol in pico_usb_input pico_usb_poll usb_gate_close player_reopen receiver_pump; do
        grep -Eq "[[:space:]]$symbol$" player/build/arm9.map || { echo "Missing $symbol" >&2; exit 1; }
    done
    # USB is reached from the PC panel only. No launch-time chooser, modal
    # picker or separate speaker loop may come back.
    if grep -Eq '[[:space:]](pico_usb_choose|pico_usb_pick|pico_cache_run|pico_speaker_run|usb_menu_open)$' player/build/arm9.map; then
        echo 'Launch-time USB chooser linked' >&2
        exit 1
    fi
    for symbol in uac_watch uac_urgent uac_probe; do
        grep -Eq "[[:space:]]$symbol$" player/build/arm7.map || { echo "Missing $symbol" >&2; exit 1; }
    done
    grep -Eq '[[:space:]]pico_read$' player/build/arm7.map
    grep -Eq '[[:space:]]uac_event$' player/build/arm7.map
    grep -Eq '[[:space:]]mirror_render$' player/build/arm7.map
    bin="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi"
    "$bin"-objdump -d player/build/arm9.elf >disassembly.txt
    # Both of the SDK's disk entry points (status, initialize) must reach
    # the reservation gate. Refuse a new SDK with a different access path.
    [ "$(grep -Ec '[[:space:]]blx?[[:space:]].*<__wrap_dldiGetInternal>' disassembly.txt)" -eq 2 ]
    # The gate itself forwards to the SDK while the slot is not lent out.
    # Nothing else may reach the real entry point.
    direct=$(awk '/^[0-9a-f]+ <.*>:$/ { fn=$2 }
        /[[:space:]]b(l|lx)?[[:space:]].*<(dldiGetInternal|__dldiGetInternal_from_arm)>/ { print fn }' disassembly.txt)
    if [ "$direct" != '<__wrap_dldiGetInternal>:' ]; then
        echo "Unexpected direct DLDI call: ${direct:-none from the gate}" >&2
        exit 1
    fi
    echo "Slot-1 reservation gate PASS"
    "$bin"-nm player/build/arm7.elf >arm7_symbols
    python3 - <<'PY' | tee "$dest"/arm7-memory.txt
from pathlib import Path
symbols={line.split()[2]:int(line.split()[0],16) for line in Path('arm7_symbols').read_text().splitlines()
         if len(line.split())==3 and line.split()[2] in ('__end__','__sp_usr')}
free=symbols['__sp_usr']-symbols['__end__']
assert free>=16384
print(f'ARM7 static end to user stack top: {free} bytes')
frames=[]
for p in Path('player/build/arm7').rglob('*.su'):
    for line in p.read_text().splitlines():
        name,size,kind=line.split('\t')
        assert kind!='dynamic' and int(size)<=1024
        frames.append((int(size),name.rsplit(':',1)[1]))
print('Largest individual ARM7 project frame:',*max(frames))
PY
    if [[ ${SKIP_TESTS:-0} != 1 ]]; then bash player/tests/test_usb.sh | tee "$dest/usb-test.txt"; fi
fi
if [[ $kind == wifi || $kind == unified ]]; then
    bin="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi"
    for symbol in Wifi_ConnectWfcAP link_session link_request mbedtls_ssl_handshake; do
        grep -Eq "[[:space:]]$symbol$" player/build/arm9.map
    done
    "$bin"-objdump -d player/build/arm7.elf >arm7.list
    [ "$(grep -Ec '[[:space:]]blx?[[:space:]].*<(__)?__wrap_Wifi_AccessPointAdd(_veneer)?>' arm7.list)" -eq 2 ]
    [ "$(grep -Ec '[[:space:]]blx?[[:space:]].*<Wifi_AccessPointAdd>' arm7.list)" -eq 1 ]
    python3 scripts/check_wifi_memory.py | tee "$dest"/wifi-memory.txt
    [ "$(grep -Ec '[[:space:]]blx?[[:space:]].*<(__)?__wrap_Wifi_NTR_GetWfcSettings(_veneer)?>' arm7.list)" -eq 2 ]
    if grep -Eq '[[:space:]]blx?[[:space:]].*<(__)?Wifi_NTR_GetWfcSettings' arm7.list; then
        echo "Unexpected NTR profile load" >&2
        exit 1
    fi
    if grep -Eq 'wifi_test_bus|fixture_connect' player/build/arm9.map; then
        echo "Test-only Wi-Fi adapter linked" >&2
        exit 1
    fi
    echo 'WPA2-only ARM7 scan gate and TWL profile selection present'
fi
