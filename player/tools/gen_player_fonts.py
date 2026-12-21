#!/usr/bin/env python3
"""Rebuild the two UF12 fonts for DSi Music using the artwork listed in ../fonts/.

All font processing is offline. The ROM keeps the same 1-bit rows and Unicode
lookup table. A normal ROM build uses the checked-in results and needs no network.
"""
import argparse
from collections import Counter
from hashlib import sha256
from pathlib import Path
import struct
import unicodedata
from urllib.request import urlopen
from zipfile import ZipFile

from PIL import Image, ImageFont

HERE = Path(__file__).resolve().parent
DATA = HERE.parent / "arm9/data"
BDF = ("Galmuri-v2.40.4.zip",
       "https://github.com/quiple/galmuri/releases/download/v2.40.4/Galmuri-v2.40.4.zip",
       "c8b3d9861a62ae73c8b1178091401cd79994812437ef386413f6dd54856e60e7")
OTF = ("NotoSansCJKkr-Regular.otf",
       "https://raw.githubusercontent.com/notofonts/noto-cjk/f8d157532fbfaeda587e826d4cd5b21a49186f7c/"
       "Sans/OTF/Korean/NotoSansCJKkr-Regular.otf",
       "6bcb2a0703aa137e874fc2dffa85f6c21ba9a67fa329e81b8c801663af7e992a")

# Four symbols missing from the two families, drawn directly on the pixel grid.
MARKS = {
    0x2302: ("0001000", "0010100", "0100010", "1000001", "1000001", "1000001", "1111111"),
    0x2310: ("1111111", "1000000", "1000000", "1000000"),
    0x2320: ("00110", "01001", "01000", "01000", "01000", "01000", "01000", "01000", "01000"),
    0x2321: ("00010", "00010", "00010", "00010", "00010", "00010", "00010", "10010", "01100"),
}


def get_source(spec, cache, download):
    name, url, digest = spec
    path = cache / name
    if not path.is_file() and download:
        with urlopen(url, timeout=90) as stream:
            raw = stream.read(32 * 1024 * 1024)
        if sha256(raw).hexdigest() != digest:
            raise SystemExit(f"Unexpected download for {name}")
        cache.mkdir(parents=True, exist_ok=True)
        path.write_bytes(raw)
    if not path.is_file() or sha256(path.read_bytes()).hexdigest() != digest:
        raise SystemExit(f"Missing or wrong {name} in {cache}. See player/fonts/README.md")
    return path


def repertoire():
    ranges, han = (HERE / "font-repertoire.txt").read_text("utf8").split("[CJK]\n")
    codes = [ord(ch) for ch in han if not ch.isspace()]
    for line in ranges.splitlines():
        for span in line.partition("#")[0].split():
            start, _, end = span.partition("-")
            codes.extend(range(int(start, 16), int(end or start, 16) + 1))
    if len(codes) != 20454 or len(set(codes)) != len(codes) or not set(range(0xac00, 0xd7a4)) <= set(codes):
        raise ValueError("Invalid UF12 repertoire")
    return sorted(codes)


def read_bdf(archive, size):
    result = {}
    for block in archive.read(f"Galmuri{size}.bdf").decode("utf8").split("STARTCHAR ")[1:]:
        meta, bitmap = block.split("BITMAP\n")
        fields = dict(line.split(" ", 1) for line in meta.splitlines() if " " in line)
        cp = int(fields["ENCODING"])
        advance = int(fields["DWIDTH"].split()[0])
        w, h, left, bottom = map(int, fields["BBX"].split())
        rows = [int(line, 16) >> (-w % 8) for line in bitmap.partition("ENDCHAR")[0].split()]
        if len(rows) != h:
            raise ValueError(f"Truncated BDF at U+{cp:04X}")
        result[cp] = advance, w, left, bottom, rows
    return result


def place(glyph, baseline, height):
    adv, w, left, bottom, rows = glyph
    if not rows:
        return min(height, adv), [0] * height
    # Retain the original strokes. Shift tails up in the cell. A small
    # number of extended accented letters need their tallest rows combined.
    if len(rows) > height:
        scaled = [0] * height
        for i, row in enumerate(rows):
            scaled[i * height // len(rows)] |= row
        rows = scaled
    if w > 16:
        raise ValueError(f"Glyph too wide for UF12 ({w})")
    top = max(0, min(height - len(rows), baseline - bottom - len(rows)))
    x = max(0, min(16 - w, left))
    pixels = [0] * height
    for y, row in enumerate(rows):
        pixels[top + y] = row << (16 - w - x)
    return min(16, max(x + w, adv)), pixels


def fallback(font, cp, height):
    mask = font.getmask(chr(cp), mode="L")
    im = Image.frombytes("L", mask.size, bytes(mask))
    if not im.getbbox():
        raise ValueError(f"Blank fallback at U+{cp:04X}")
    im = im.crop(im.getbbox())
    if im.width >= height or im.height > height:
        im = im.resize((min(im.width, height - 1), min(im.height, height)), Image.Resampling.LANCZOS)
    w, h = im.size
    rows = [sum((im.getpixel((x, y)) >= 103) << (w - 1 - x) for x in range(w)) for y in range(h)]
    return place((height, w, (height - 1 - w) // 2, 0, rows), (height + h) // 2, height)


def compile_font(height, codes, faces, otf):
    main = 11 if height == 12 else 14
    outline = ImageFont.truetype(otf, height, layout_engine=ImageFont.Layout.BASIC)
    missing = bytes(outline.getmask("\uffff"))
    stats = Counter()
    n = len(codes)
    # magic, glyph count, height, offsets of the sorted u16 table,
    # u8 advances and aligned array of u16 rows (MSB is leftmost).
    widths = 24 + 2 * n
    rows = (widths + n + 3) & ~3
    out = bytearray(rows + n * height * 2)
    struct.pack_into("<4sIIIII", out, 0, b"UF12", n, height, 24, widths, rows)
    struct.pack_into(f"<{n}H", out, 24, *codes)
    for i, cp in enumerate(codes):
        code = cp
        if code not in faces[11] and code not in faces[main]:
            # Map a compatibility ideograph to its unified equivalent only
            # when the bitmap has no dedicated variant for that code point.
            code = ord(unicodedata.normalize("NFC", chr(code)))
        if cp in MARKS:
            design = MARKS[cp]
            w = len(design[0])
            adv, bits = place((w + 1, w, 0, 0, [int(row, 2) for row in design]), height - 1, height)
            stats["hand"] += 1
        elif code in faces[main] or code in faces[11]:
            face = main if code in faces[main] else 11
            # Use the smaller hand-drawn Latin cut for dense lists and timers.
            if height == 12 and code < 0x100 and code in faces[9]:
                face = 9
            baseline = (height + face) // 2
            adv, bits = place(faces[face][code], baseline, height)
            stats[f"bdf{face}"] += 1
        else:
            if bytes(outline.getmask(chr(code))) == missing:
                raise ValueError(f"Missing glyph U+{cp:04X}")
            adv, bits = fallback(outline, code, height)
            stats["outline"] += 1
        if not 1 <= adv <= 16 or (not any(bits) and code not in (32, 160, 0x3000)):
            raise ValueError(f"Invalid glyph U+{cp:04X}")
        out[widths + i] = adv
        struct.pack_into(f"<{height}H", out, rows + 2 * height * i, *bits)
    print(f"UF12 {height}px: {n} characters, {len(out)} bytes, {dict(stats)}, SHA256 {sha256(out).hexdigest()}")
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=HERE.parents[1] / "tools/downloads/fonts")
    parser.add_argument("--download", action="store_true", help="download pinned input files if missing")
    parser.add_argument("--check", action="store_true", help="compare with the installed glyph tables")
    args = parser.parse_args()
    codes = repertoire()
    otf = get_source(OTF, args.cache, args.download)
    with ZipFile(get_source(BDF, args.cache, args.download)) as archive:
        faces = {size: read_bdf(archive, size) for size in (9, 11, 14)}
    binaries = {DATA / f"font{h}.bin": compile_font(h, codes, faces, otf) for h in (12, 16)}
    for path, data in binaries.items():
        if args.check:
            if path.read_bytes() != data:
                raise SystemExit(f"Mismatch in {path.name}")
        else:
            path.write_bytes(data)


if __name__ == "__main__":
    main()
