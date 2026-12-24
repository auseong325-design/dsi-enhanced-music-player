"""Static identity of the DS-mode (NTR) ROM, without the ARM9 ELF or link map.

usage: check_ds.py ds_music.nds [version]

The ELF and map checks live in player/ntr/tools/check_ds_rom.py and need a
local NTR build. This module only reads the .nds file, so packaging and the
workspace check also work from a copied ROM:

- DS-only header (unit code 0) with a valid header CRC, not the DSi player.
- Exactly one unpatched DLDI stub that advertises and reserves 32 KiB inside
  the ARM9 binary. No storage driver is shipped in the ROM.
- DS Fliptune titles, program version and the RPSL/Helix notices.
- An icon that moves in launchers that play DSi icons and is a plain still
  icon, the same picture, in every other one.
- The decoder files that the program loads, all of the same build.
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
# The decoders, and the two parts of the drawer (player/ntr/drawer.mk)
CODECS = ("ape", "chip", "drawer", "gsf", "midi", "mp4", "mpa", "nds", "note", "ogg", "opus", "sid", "tta", "wma", "wv", "xmp")
CODEC_MAGIC = b"DSC1"
ICON_SIZE = 0x23C0                     # still icon, eight titles, eight pictures and their order


def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def rom_files(data):
    """The files inside a ROM image: {path: bytes}."""
    names, names_size, table, table_size = struct.unpack_from("<4I", data, 0x40)
    found = {}
    if not names_size or names + names_size > len(data) or table + table_size > len(data):
        return found

    def folder(index, path, depth):
        at, file = struct.unpack_from("<IH", data, names + 8 * index)
        at += names
        while depth and at < names + names_size and data[at]:
            size = data[at] & 127
            name = path + data[at + 1:at + 1 + size].decode("ascii", "replace")
            if data[at] & 128:
                folder(struct.unpack_from("<H", data, at + 1 + size)[0] & 0xFFF, name + "/", depth - 1)
                at += 2
            elif 8 * file + 8 <= table_size:
                start, end = struct.unpack_from("<2I", data, table + 8 * file)
                found[name] = data[start:end]
                file += 1
            at += 1 + size
    try:
        folder(0, "", 4)
    except struct.error:
        return {}
    return found


def codec_files(data):
    """The decoder files of a ROM: {file name: bytes}."""
    return {name[7:]: body for name, body in rom_files(data).items() if name.startswith("codecs/")}


def icon_problems(data, version):
    """Return a list of reasons the titles or the moving icon would not show everywhere.

    A launcher that knows only DS icons reads the first 0x840 bytes, as it does
    for any DSi-enhanced game. One that plays moving icons looks at the version
    and at the checksum of the pictures, not at the unit code of the ROM.
    """
    at, = struct.unpack_from("<I", data, 0x68)
    icon = data[at:at + ICON_SIZE]
    if at < 0x200 or len(icon) < ICON_SIZE or icon[:2] != b"\x03\x01":
        return ["expected the moving DS icon (version 0x103)"]
    found = []

    def need(cond, msg):
        if not cond:
            found.append(msg)

    for place, start, end in ((2, 0x20, 0x840), (4, 0x20, 0x940), (6, 0x20, 0xA40), (8, 0x1240, ICON_SIZE)):
        need(struct.unpack_from("<H", icon, place)[0] == crc16(icon[start:end]),
             f"DS icon CRC of 0x{start:x}..0x{end:x}")
    for slot in range(8):
        title = icon[0x240 + 256 * slot:0x340 + 256 * slot].decode("utf-16le", "replace").rstrip("\0").splitlines()
        need(title == ["DS Fliptune", "Music player", "v" + version], f"DS title in slot {slot}")
    steps = struct.unpack_from("<64H", icon, 0x2340)
    count = next((i for i, step in enumerate(steps) if not step & 255), 64)
    need(0 < count < 64 and not any(steps[count:]), "DS icon does not repeat")

    def picture(step):
        bitmap, colours = step >> 8 & 7, step >> 11 & 7
        return icon[0x1240 + 512 * bitmap:][:512] + icon[0x2240 + 32 * colours:][:32]
    need(len({picture(step) for step in steps[:count]}) > 1, "DS icon does not move")
    need(picture(steps[0]) == icon[0x20:0x240] and not steps[0] >> 14, "still DS icon is not the first picture")
    return found


def problems(data, version):
    """Return a list of reasons the bytes are not the expected DS Fliptune ROM."""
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

    found += icon_problems(data, version)
    need(f"DS Fliptune {version}".encode() in data, f"program version {version}")
    need(f"DSi Music {version} unified".encode() not in data, "DSi player instead of the DS edition")
    codecs = codec_files(data)
    need(sorted(codecs) == [name + ".bin" for name in CODECS], f"decoder files {sorted(codecs)}")
    need(all(body[:4] == CODEC_MAGIC and body[4:8] == next(iter(codecs.values()))[4:8] for body in codecs.values()),
         "decoder files of different builds")
    for text in NOTICES:
        need(text in data, f"missing notice: {text.decode()}")
    return found


def verify(data, version):
    found = problems(data, version)
    if found:
        raise SystemExit("Not the DS Fliptune NTR ROM: " + "; ".join(found))


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit(__doc__.split("\n\n")[1])
    version = sys.argv[2] if len(sys.argv) == 3 else re.search(
        r'^#define APP_VERSION "([0-9][0-9.a-z-]+)"$',
        (Path(__file__).resolve().parents[1] / "player/ntr/version.h").read_text("utf8"), re.M)[1]
    verify(Path(sys.argv[1]).read_bytes(), version)
    print(f"OK: DS Fliptune {version} NTR ROM with a 32 KiB DLDI stub")


if __name__ == "__main__":
    main()
