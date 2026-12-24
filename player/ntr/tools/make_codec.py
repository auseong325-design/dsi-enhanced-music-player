#!/usr/bin/env python3
"""Codec files of the DS player: code that is only in memory while it plays.

make_codec.py keep OUT.ld PLAYER_OBJECT... -- CODEC_OBJECT... [-- MODULE_OBJECT...]...
    Linker script for the player: keeps what the codecs use of it, and gives the
    build its number. A module (the drawer) brings the parts of the C library
    that the player does not use itself.
make_codec.py stubs PLAYER.elf OUT.s
    The player's symbols for the codecs. Functions become a jump, so that ARM
    and Thumb code can call them from any address.
make_codec.py link PLAYER.elf OUT.bin LD_COMMAND...
    Links the codec at two addresses. The words that differ are the ones to
    relocate. Checked against a third link.

File: header (8 words, see arm9/codecs.c), image, relocations, padding to 4 bytes.
"""
import hashlib
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

NM = os.environ.get("NM", "arm-none-eabi-nm")
OBJCOPY = os.environ.get("OBJCOPY", "arm-none-eabi-objcopy")
MAGIC = 0x31435344      # "DSC1"
BASES = (0x02100000, 0x02200000, 0x02345660)


def nm(files, *flags):
    out = subprocess.run([NM, "-P", *flags, *files], capture_output=True, text=True, check=True).stdout
    return [line.split() for line in out.splitlines() if line and not line.rstrip().endswith(":")]


def wanted(objects, library):
    have = {s[0] for s in nm(library, "-g", "--defined-only") if s[1] not in "wv"}
    own = {s[0] for s in nm(objects, "-g", "--defined-only")}
    return ({s[0] for s in nm(objects, "-g", "-u")} - own) & have


def keep(out, args):
    groups = [[]]
    for a in args:
        if a == "--":
            groups.append([])
        else:
            groups[-1].append(a)
    player, codecs, *modules = groups
    found = wanted(codecs, player)
    for m in modules:
        found |= wanted(m, [f for f in player if not f.endswith(("/libc.a", "/libmusic_queue.a"))])
    digest = hashlib.sha256()
    for f in player + codecs + sorted({f for m in modules for f in m}):
        digest.update(Path(f).read_bytes())
    number = int.from_bytes(digest.digest()[:4], "little") | 1
    text = "/* Made by make_codec.py */\n" + "".join(f"EXTERN({s})\n" for s in sorted(found))
    Path(out).write_text(text + f"codec_build = {number:#x};\n")


def symbols(elf):
    d = Path(elf).read_bytes()
    shoff, = struct.unpack_from("<I", d, 0x20)
    size, count, _ = struct.unpack_from("<HHH", d, 0x2E)
    sections = [struct.unpack_from("<IIIIIIIIII", d, shoff + i * size) for i in range(count)]
    table = next(s for s in sections if s[1] == 2)
    names = sections[table[6]][4]
    for at in range(table[4], table[4] + table[5], 16):
        name, value, _, info, _, section = struct.unpack_from("<IIIBBH", d, at)
        if not section or info >> 4 == 0:       # Undefined, local. Hidden ones count, memcpy is
            continue
        text = d[names + name:d.index(b"\0", names + name)].decode()
        code = section < 0xff00 and bool(sections[section][2] & 4)
        yield text, value, info & 15, code


def stubs(elf, out):
    lines = [".syntax unified", ".arm"]
    seen = set()
    for name, value, kind, code in sorted(symbols(elf)):
        if name in seen or kind not in (0, 1, 2) or name.startswith(("__codec", "$")):
            continue
        seen.add(name)
        lines.append(f".weak {name}")
        if kind == 2:
            lines += [f'.section .text.stub.{name},"ax",%progbits', ".balign 4", f".type {name},%function",
                      f"{name}: ldr pc,[pc,#-4]", f".word {value:#x}"]
        else:
            lines.append(f".set {name},{value:#x}")
    Path(out).write_text("\n".join(lines) + "\n")


def link(elf, out, command):
    build = next(v for n, v, _, _ in symbols(elf) if n == "codec_build")
    images = []
    for i, base in enumerate(BASES):
        name = f"{out}.{i}.elf"
        r = subprocess.run([*command, f"-Wl,--defsym=BASE={base:#x}", "-o", name], capture_output=True, text=True)
        if r.returncode:
            sys.exit(r.stderr[-4000:])
        subprocess.run([OBJCOPY, "-O", "binary", "-j", ".image", name, f"{out}.{i}.img"], check=True)
        at = {n: v for n, v, _, _ in symbols(name) if n.startswith("__codec_")}
        images.append((Path(f"{out}.{i}.img").read_bytes(), at["__codec_top"] - at["__codec_end"]))
    (a, bss), (b, _), (c, _) = images
    if not len(a) == len(b) == len(c) or len(a) % 32:
        sys.exit(f"{out}: the size depends on the address")
    words = len(a) // 4
    a, b, c = (struct.unpack(f"<{words}I", x) for x in (a, b, c))
    places = [i for i in range(words) if a[i] != b[i]]
    moved = [(x - BASES[0]) & 0xffffffff for x in a]
    for i in range(words):
        if a[i] != b[i]:
            if (b[i] - a[i]) & 0xffffffff != BASES[1] - BASES[0]:
                sys.exit(f"{out}: word {i:#x} is not an address")
            want = (moved[i] + BASES[2]) & 0xffffffff
        else:
            want = a[i]
        if c[i] != want:
            sys.exit(f"{out}: word {i:#x} is wrong after the move")
    # Steps of words since the last one. 0xffff: that far without a relocation.
    table, last = bytearray(), 0
    for i in places:
        step = i - last
        while step >= 0xffff:
            table += b"\xff\xff"
            step -= 0xffff
        table += struct.pack("<H", step)
        last = i
    image = struct.pack(f"<{words}I", *(moved[i] if a[i] != b[i] else a[i] for i in range(words)))
    body = image + bytes(table) + bytes(-len(table) % 4)
    head = struct.pack("<8I", MAGIC, build, len(image), bss, len(table) // 2, zlib.crc32(body), 0, 0)
    Path(out).write_bytes(head + body)
    for i in range(3):
        os.remove(f"{out}.{i}.img")
    print(f"{Path(out).name}: {len(image)} bytes, {bss} bss, {len(places)} relocations")


if __name__ == "__main__":
    mode = sys.argv[1]
    if mode == "keep":
        keep(sys.argv[2], sys.argv[3:])
    elif mode == "stubs":
        stubs(sys.argv[2], sys.argv[3])
    elif mode == "link":
        link(sys.argv[2], sys.argv[3], sys.argv[4:])
    else:
        sys.exit(__doc__)
