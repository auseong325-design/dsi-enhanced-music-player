#!/usr/bin/env python3
"""Static checks of the DS (NTR) ROM and its ARM9 link.

usage: check_ds_rom.py ds_music.nds arm9.elf arm9.map

- DS-only header (unit code 0), valid header CRC.
- No wireless, USB, Teak/DSP or network code linked.
- ITCM/DTCM fit with stack headroom; main RAM leaves a heap margin.
- One DLDI stub with a 32 KiB driver area, all of it inside the ARM9 binary.
- The static DS banner and the intended skin are present.
- RPSL/Helix notices are present in the ROM.
"""
import re
import struct
import sys
from pathlib import Path

HEAP_MIN = 1536 * 1024          # free main RAM required after the image
ARM7_BASE = 0x02380000          # ds_arm7.specs: ARM7 binary in main RAM
DTCM_STACK_MIN = 6 * 1024       # sbss in DTCM leaves this for the stacks
DLDI_LOG2 = 15                  # 32 KiB driver area (ntr/Makefile: DLDI_SIZE)
DLDI_MAGIC = b"\xED\xA5\x8D\xBF Chishm\0"


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def sections(elf):
    d = elf.read_bytes()
    shoff, = struct.unpack_from("<I", d, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 0x2E)
    hdrs = [struct.unpack_from("<IIIIIIIIII", d, shoff + i * shentsize) for i in range(shnum)]
    stroff = hdrs[shstrndx][4]
    out = {}
    for h in hdrs:
        name = d[stroff + h[0]:d.index(b"\0", stroff + h[0])].decode()
        out[name] = (h[3], h[5])     # address, size
    return out


def main():
    rom, elf, mapf = (Path(p) for p in sys.argv[1:4])
    data = rom.read_bytes()
    errors = []

    def need(cond, msg):
        print(("ok   " if cond else "FAIL ") + msg)
        if not cond:
            errors.append(msg)

    need(data[0x12] == 0, f"unit code 0 (DS only), got {data[0x12]}")
    need(struct.unpack_from("<H", data, 0x15E)[0] == crc16(data[:0x15E]), "header CRC")
    for text in (b"Helix DNA Client technology included.",
                 b"RPSL 1.0 source: Source.zip in DSi Music ", b"DS Music "):
        need(text in data, f"notice present: {text.decode()}")

    secs = sections(elf)
    itcm = secs.get(".itcm", (0, 0))[1]
    dtcm = secs.get(".dtcm", (0, 0))[1] + secs.get(".sbss", (0, 0))[1]
    need(itcm <= 32768, f"ITCM {itcm} / 32768 bytes")
    need(16384 - 256 - dtcm >= DTCM_STACK_MIN, f"DTCM data {dtcm} bytes, stacks keep >= {DTCM_STACK_MIN}")
    end = max(a + s for n, (a, s) in secs.items()
              if 0x02000000 <= a < 0x02400000 and not n.startswith(".twl"))
    heap = ARM7_BASE - end
    need(heap >= HEAP_MIN, f"image ends at 0x{end:08x}; {heap // 1024} KiB main RAM left for the heap")

    # DLDI: launchers look for the stub in the ARM9 binary and refuse a driver
    # larger than the area the stub advertises (byte 15, log2 of its size).
    arm9_off, _, arm9_ram, arm9_size = struct.unpack_from("<IIII", data, 0x20)
    stubs = [i for i in range(0, len(data) - 0x80, 4) if data.startswith(DLDI_MAGIC, i)]
    need(len(stubs) == 1 and data.count(DLDI_MAGIC) == 1, f"one word-aligned DLDI stub, found {len(stubs)}")
    if len(stubs) == 1:
        stub = stubs[0]
        area = 1 << DLDI_LOG2
        need(data[stub + 15] == DLDI_LOG2,
             f"DLDI area 2^{data[stub + 15]} bytes reserved (want 2^{DLDI_LOG2} = {area})")
        need(data[stub + 12] == 1 and data[stub + 13] <= DLDI_LOG2,
             f"DLDI version {data[stub + 12]}, built-in stub 2^{data[stub + 13]} bytes fits the area")
        need(arm9_off <= stub and stub + area <= arm9_off + arm9_size,
             f"DLDI area ROM 0x{stub:x}..0x{stub + area:x} inside the ARM9 binary "
             f"0x{arm9_off:x}..0x{arm9_off + arm9_size:x}")
        start, end = struct.unpack_from("<II", data, stub + 0x40)
        address = arm9_ram + stub - arm9_off
        dldi = secs.get(".dldi", (0, 0))
        need(dldi == (address, area), f".dldi section 0x{dldi[0]:08x} + {dldi[1]} bytes "
             f"(want 0x{address:08x} + {area})")
        need(start == address and address < end <= address + area,
             f"DLDI stub linked at 0x{start:08x}..0x{end:08x}, area ends at 0x{address + area:08x}")
        need(address + area <= ARM7_BASE, "DLDI area below the ARM7 binary")
        used = stub + max(end - address, 0x80)
        need(not any(data[used:stub + area]),
             f"DLDI area behind the {used - stub}-byte built-in stub is empty")

    text = mapf.read_text(errors="replace")
    memory = text[text.index("Linker script and memory map"):]
    for pat in ("dswifi", "Wifi_", "mbedtls", "libteak", "teak", "pico_usb", "usb", "nwram"):
        hits = sorted(set(re.findall(r"\S*" + pat + r"\S*", memory, re.I)))
        hits = [h for h in hits if not h.startswith("0x")]
        need(not hits, f"nothing matching '{pat}' linked" + (f": {hits[:4]}" if hits else ""))
    need("ntr/skin.c.o" in memory and "skin_draw" in memory and "skin_fallback" not in memory,
         "native DS skin")
    banner = struct.unpack_from("<I", data, 0x68)[0]
    valid_banner = 0x200 <= banner <= len(data) - 0x840 and data[banner:banner+2] == b"\x01\x00"
    need(valid_banner, "static DS banner")
    if valid_banner:
        need(crc16(data[banner+0x20:banner+0x840]) == struct.unpack_from("<H", data, banner+2)[0],
             "DS banner CRC")
        src = Path(__file__).resolve().parents[2] / "arm9/source/app.h"
        version = re.search(r'^#define APP_VERSION "([0-9a-z.-]+)"$', src.read_text("utf8"), re.M)[1]
        for slot in range(6):
            start = banner + 0x240 + 256 * slot
            title = data[start:start+256].decode("utf-16le").rstrip("\0").splitlines()
            need(title == ["DS Music", "MP3 / FLAC", "v" + version], f"DS title in slot {slot}")
        need(("DS Music " + version).encode() in data, "DS program version")
    print(f"ARM9: text {secs['.text'][1]} rodata {secs['.rodata'][1]} data {secs['.data'][1]} "
          f"bss {secs['.bss'][1]} itcm {itcm} dtcm {dtcm}; ROM {len(data)} bytes")
    if errors:
        sys.exit(1)


if __name__ == "__main__":
    main()
