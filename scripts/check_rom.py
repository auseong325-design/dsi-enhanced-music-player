"""Static ROM validation only: no emulation or hardware execution."""
from pathlib import Path
import struct
import sys


def crc16(data):
    crc = 0xffff
    for value in data:
        crc ^= value
        for _ in range(8):
            crc = (crc >> 1) ^ (0xa001 if crc & 1 else 0)
    return crc


rom = Path(sys.argv[1]).read_bytes()
if len(rom) < 0x1000:
    raise SystemExit("ROM too short")
assert rom[0x12] == 3, "ROM must be DSi-exclusive (unit code 3)"
assert struct.unpack_from("<H", rom, 0x15e)[0] == crc16(rom[:0x15e]), "Bad header CRC"
assert struct.unpack_from("<H", rom, 0x15c)[0] == crc16(rom[0xc0:0x15c]), "Bad logo CRC"
for name, offset in (("ARM9", 0x20), ("ARM7", 0x30), ("ARM9i", 0x1c0), ("ARM7i", 0x1d0)):
    address, _, _, size = struct.unpack_from("<4I", rom, offset)
    assert size > 0 and address + size <= len(rom), f"Invalid {name} section"
    print(f"{name}: offset=0x{address:x}, bytes={size}")
print("PASS: DSi-only header, CRCs, ARM9/ARM7/ARM9i/ARM7i bounds. Runtime NOT tested.")
