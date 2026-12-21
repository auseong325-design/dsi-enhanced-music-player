"""Static identity of the DS-mode (NTR) ROM, without the ARM9 ELF or link map.

usage: check_ds.py ds_music.nds [version]

The ELF and map checks live in player/ntr/tools/check_ds_rom.py and need a
local NTR build. This module only reads the .nds file, so packaging and the
workspace check also work from a copied ROM:

- DS-only header (unit code 0) with a valid header CRC, not the DSi player.
- Exactly one unpatched DLDI stub that advertises and reserves 32 KiB inside
  the ARM9 binary. No storage driver is shipped in the ROM.
- Static DS banner with the DS Music titles, program version and the
  RPSL/Helix notices.
"""
from pathlib import Path
import re
import struct
import sys

DLDI_MAGIC = struct.pack("<I", 0xBF8DA5ED) + b" Chishm\0"
DLDI_LOG2 = 15                         # 32 KiB, the area a launcher may fill
DLDI_STUB = b"Default (No interface)"  # libnds stub before a launcher patches it
NOTICES = (b"Helix DNA Client technology included.", b"RPSL 1.0 source:")
MAIN_RAM = (0x02000000, 0x02400000)


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def problems(data, version):
    """Return a list of reasons the bytes are not the expected DS Music ROM."""
    if len(data) < 0x200:
        return ["ROM header truncated"]
    found = []

    def need(cond, msg):
        if not cond:
            found.append(msg)

    need(data[0x12] == 0, f"unit code {data[0x12]}, expected DS-only (NTR) 0")
    need(struct.unpack_from("<H", data, 0x15E)[0] == crc16(data[:0x15E]), "header CRC")
    arm9, _, _, arm9_size = struct.unpack_from("<4I", data, 0x20)
    need(0x200 <= arm9 and arm9 + arm9_size <= len(data), "ARM9 binary outside the ROM")

    at = data.find(DLDI_MAGIC)
    if at < 0 or data.find(DLDI_MAGIC, at + 1) >= 0 or at + 0x80 > len(data):
        found.append("expected exactly one DLDI stub")
    else:
        stub = data[at:at + 0x80]
        format_, driver, _, area = stub[12:16]
        start, end = struct.unpack_from("<2I", stub, 0x40)
        need(format_ == 1, f"DLDI format {format_}")
        need(area == DLDI_LOG2, f"DLDI area 2^{area} bytes, expected 32 KiB")
        need(driver <= area, "DLDI stub larger than its area")
        need(stub[0x10:0x40].split(b"\0", 1)[0] == DLDI_STUB and stub[0x60:0x64] == b"DLDI",
             "DLDI stub already patched with a driver")
        need(arm9 <= at and at + (1 << DLDI_LOG2) <= arm9 + arm9_size,
             "32 KiB DLDI area not reserved inside the ARM9 binary")
        need(MAIN_RAM[0] <= start < end <= min(start + (1 << DLDI_LOG2), MAIN_RAM[1]),
             "DLDI stub addresses outside main RAM")

    banner = struct.unpack_from("<I", data, 0x68)[0]
    if 0x200 <= banner <= len(data) - 0x840 and data[banner:banner + 2] == b"\x01\x00":
        need(struct.unpack_from("<H", data, banner + 2)[0] == crc16(data[banner + 0x20:banner + 0x840]),
             "DS banner CRC")
        for slot in range(6):
            start = banner + 0x240 + 256 * slot
            title = data[start:start + 256].decode("utf-16le", "replace").rstrip("\0").splitlines()
            need(title == ["DS Music", "MP3 / FLAC", "v" + version], f"DS title in banner slot {slot}")
    else:
        found.append("expected the static DS banner (version 1)")
    need(f"DS Music {version}".encode() in data, f"program version {version}")
    need(f"DSi Music {version} unified".encode() not in data, "DSi player instead of the DS edition")
    for text in NOTICES:
        need(text in data, f"missing notice: {text.decode()}")
    return found


def verify(data, version):
    found = problems(data, version)
    if found:
        raise SystemExit("Not the DS Music NTR ROM: " + "; ".join(found))


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit(__doc__.split("\n\n")[1])
    version = sys.argv[2] if len(sys.argv) == 3 else re.search(
        r'^#define APP_VERSION "([0-9][0-9.a-z-]+)"$',
        (Path(__file__).resolve().parents[1] / "player/arm9/source/app.h").read_text("utf8"), re.M)[1]
    verify(Path(sys.argv[1]).read_bytes(), version)
    print(f"OK: DS Music {version} NTR ROM with a 32 KiB DLDI stub")


if __name__ == "__main__":
    main()
