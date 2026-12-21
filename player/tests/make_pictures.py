#!/usr/bin/env python3
"""Generate synthetic picture samples for the DSi picture viewer.

Usage: python3 player/tests/make_pictures.py NEW_OUTPUT_DIR

Every image is drawn here (no photos, no external assets). The 160x120 base
pattern has four pure RGB quadrants (top-left red, top-right green,
bottom-left blue, bottom-right yellow) and a white upward triangle with a
black bar above it in the centre, so flips and rotations are easy to spot.
The output directory must not exist or must be empty; files are created
exclusively and never overwritten. A self-check runs at the end.
"""
import io
import os
import struct
import sys
import warnings

from PIL import Image, ImageDraw, ImageOps

W, H = 160, 120
RED, GREEN, BLUE, YELLOW = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0)
WHITE, BLACK = (255, 255, 255), (0, 0, 0)
# Pixels well inside each quadrant, away from the centre mark.
PROBES = [((8, 8), RED), ((W - 9, 8), GREEN), ((8, H - 9), BLUE), ((W - 9, H - 9), YELLOW)]


def pattern(w=W, h=H):
    img = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(img)
    mx, my = w // 2, h // 2
    d.rectangle([0, 0, mx - 1, my - 1], fill=RED)
    d.rectangle([mx, 0, w - 1, my - 1], fill=GREEN)
    d.rectangle([0, my, mx - 1, h - 1], fill=BLUE)
    d.rectangle([mx, my, w - 1, h - 1], fill=YELLOW)
    s = max(1, min(w, h) // 8)
    d.polygon([(mx, my - s), (mx - s, my + s), (mx + s, my + s)], fill=WHITE)
    d.rectangle([mx - s, my - s - max(1, s // 2) - 1, mx + s, my - s - 2], fill=BLACK)
    return img


def save_bytes(img, fmt, **kw):
    buf = io.BytesIO()
    img.save(buf, fmt, **kw)
    return buf.getvalue()


def pixels(img):
    """RGB tuples in raster order without the deprecated getdata()."""
    raw = img.convert("RGB").tobytes()
    return [tuple(raw[i:i + 3]) for i in range(0, len(raw), 3)]


# ---- hand-written encoders (independent of the Pillow version) ----

def qoi_bytes(img):
    img = img.convert("RGB")
    w, h = img.size
    out = bytearray(b"qoif" + struct.pack(">IIBB", w, h, 3, 0))
    index = [(0, 0, 0, 0)] * 64
    prev = (0, 0, 0, 255)
    run = 0
    px = pixels(img)
    for i, (r, g, b) in enumerate(px):
        cur = (r, g, b, 255)
        if cur == prev:
            run += 1
            if run == 62 or i == len(px) - 1:
                out.append(0xC0 | (run - 1))
                run = 0
            continue
        if run:
            out.append(0xC0 | (run - 1))
            run = 0
        h_ = (r * 3 + g * 5 + b * 7 + 255 * 11) % 64
        if index[h_] == cur:
            out.append(h_)
        else:
            index[h_] = cur
            out += bytes((0xFE, r, g, b))
        prev = cur
    out += b"\0" * 7 + b"\1"
    return bytes(out)


def psd_bytes(img):
    img = img.convert("RGB")
    w, h = img.size
    out = bytearray(b"8BPS" + struct.pack(">H6xHIIHH", 1, 3, h, w, 8, 3))
    out += struct.pack(">III", 0, 0, 0)  # colour mode, resources, layers
    out += struct.pack(">H", 0)  # raw composite, planar
    for band in img.split():
        out += band.tobytes()
    return bytes(out)


def dds_bytes(img):
    img = img.convert("RGBA")
    w, h = img.size
    pf = struct.pack("<II4sIIIII", 32, 0x41, b"\0\0\0\0", 32,
                     0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    hdr = struct.pack("<IIIIIII44x", 124, 0x100F, h, w, w * 4, 0, 1) + pf
    hdr += struct.pack("<IIII4x", 0x1000, 0, 0, 0)
    r, g, b, a = img.split()
    data = Image.merge("RGBA", (b, g, r, a)).tobytes()  # BGRA in memory
    return b"DDS " + hdr + data


def xpm_bytes(img):
    img = img.convert("RGB")
    w, h = img.size
    colours = sorted(set(pixels(img)))
    keys = "abcdefghijklmnopqrstuvwxyz"
    cmap = {c: keys[i] for i, c in enumerate(colours)}
    lines = ["/* XPM */", "static char *sample[] = {", '"%d %d %d 1",' % (w, h, len(colours))]
    lines += ['"%s c #%02X%02X%02X",' % (cmap[c], *c) for c in colours]
    px = pixels(img)
    rows = ['"%s"' % "".join(cmap[p] for p in px[y * w:(y + 1) * w]) for y in range(h)]
    lines.append(",\n".join(rows))
    lines.append("};")
    return ("\n".join(lines) + "\n").encode("ascii")


def exif_orientation(value):
    tiff = b"II*\0" + struct.pack("<IH", 8, 1) + struct.pack("<HHIHH", 0x0112, 3, 1, value, 0) + b"\0\0\0\0"
    return b"Exif\0\0" + tiff


# ---- build the sample set ----

def camera_previews(jpeg):
    """Synthetic camera directories, with no actual sensor samples."""
    f = {}
    end = 256
    for ext in ("nef", "arw", "cr2", "pef", "nrw", "sr2", "srw", "dng", "rw2", "orf"):
        order = ">" if ext in ("nef", "nrw", "pef") else "<"
        header = bytearray(end)
        header[:2] = b"MM" if order == ">" else b"II"
        magic = {"rw2": 85, "orf": 0x4f52}.get(ext, 42)
        struct.pack_into(order + "HI", header, 2, magic, 16)
        directory = [(330, 4, 1, 64)]
        if ext == "rw2":
            child = [(46, 7, len(jpeg), end)]
        else:
            a, b = (273, 279) if ext in ("cr2", "dng", "sr2") else (513, 514)
            child = [(a, 4, 1, end), (b, 4, 1, len(jpeg))]
        for off, entries in [(16, directory), (64, child)]:
            struct.pack_into(order+"H", header, off, len(entries))
            for i, field in enumerate(entries):
                struct.pack_into(order+"HHII", header, off+2+12*i, *field)
            struct.pack_into(order+"I", header, off+2+12*len(entries), 16)  # cyclic next IFD
        f["camera."+ext] = bytes(header) + jpeg
    f["camera.raf"] = b"FUJIFILMCCD-RAW " + bytes(68) + struct.pack(">II", 128, len(jpeg)) + bytes(36) + jpeg
    f["broken.range.raf"] = f["camera.raf"][:-1]
    f["broken.nojpeg.nef"] = f["camera.nef"][:end] + bytes(len(jpeg))
    return f


def build():
    base = pattern()
    files = {}
    files["sample.jpg"] = save_bytes(base, "JPEG", quality=95)
    files.update(camera_previews(files["sample.jpg"]))
    files["sample.png"] = save_bytes(base, "PNG")
    files["sample.bmp"] = save_bytes(base, "BMP")
    f2 = base.rotate(180)
    p1 = base.convert("P", palette=Image.ADAPTIVE, colors=8)
    p2 = f2.convert("P", palette=Image.ADAPTIVE, colors=8)
    files["sample.gif"] = save_bytes(p1, "GIF", save_all=True, append_images=[p2], duration=500, loop=0)
    files["sample.apng"] = save_bytes(base, "PNG", save_all=True, append_images=[f2], duration=400, loop=0)
    files["sample.tga"] = save_bytes(base, "TGA")
    files["sample.tif"] = save_bytes(base, "TIFF")
    files["palette.tif"] = save_bytes(p1, "TIFF", compression="tiff_lzw")
    for codec in ("tiff_lzw", "tiff_adobe_deflate"):
        for predict in (1, 2):
            files[f"{codec}-{predict}.tif"] = save_bytes(pattern(520, 311), "TIFF", compression=codec,
                                                         tiffinfo={317: predict})
        files[f"gray-{codec}.tif"] = save_bytes(base.convert("L"), "TIFF", compression=codec)
        files[f"broken.{codec}.tif"] = files[f"{codec}-1.tif"][:67]
    files["sample.pcx"] = save_bytes(base, "PCX")
    files["sample.ppm"] = save_bytes(base, "PPM")
    files["sample.pgm"] = save_bytes(base.convert("L"), "PPM")
    files["sample.pbm"] = save_bytes(base.convert("L").point(lambda v: 255 if v > 100 else 0).convert("1"), "PPM")
    files["sample.qoi"] = qoi_bytes(base)
    files["sample.ico"] = save_bytes(pattern(64, 64), "ICO", sizes=[(64, 64)])
    files["sample.psd"] = psd_bytes(base)
    files["sample.dds"] = dds_bytes(base)
    files["sample.xbm"] = save_bytes(base.convert("L").point(lambda v: 255 if v > 100 else 0).convert("1"), "XBM")
    files["sample.xpm"] = xpm_bytes(base)
    files["index.png"] = save_bytes(p1, "PNG")
    rgba = base.convert("RGBA")
    alpha = Image.new("L", base.size)
    alpha.putdata([int(255 * x / (W - 1)) for _ in range(H) for x in range(W)])
    rgba.putalpha(alpha)
    files["alpha.png"] = save_bytes(rgba, "PNG")
    files["progressive.jpg"] = save_bytes(base, "JPEG", quality=95, progressive=True)
    # Stored rotated: a viewer honouring orientation 6 (rotate 90 CW) shows the base pattern.
    files["exif.jpg"] = save_bytes(base.transpose(Image.ROTATE_90), "JPEG", quality=95, exif=exif_orientation(6))
    files["large.jpg"] = save_bytes(pattern(3200, 2400), "JPEG", quality=85)
    files["large.png"] = save_bytes(pattern(1800, 1400), "PNG")
    files["tiny.png"] = save_bytes(Image.new("RGB", (1, 1), RED), "PNG")
    for name in ("sample.jpg", "sample.png", "sample.gif"):
        data = files[name]
        files["broken." + name.split(".")[1]] = data[: len(data) // 2]
    files.update(build_more(base))
    files.update(build_raster(base))
    try:
        files["sample.webp"] = save_bytes(base, "WEBP", quality=95)
        files["lossless.webp"] = save_bytes(base, "WEBP", lossless=True)
    except (KeyError, OSError, ValueError) as e:
        print("skip webp:", e)
    return files


# ---- self-check ----

def near(a, b, tol):
    return all(abs(x - y) <= tol for x, y in zip(a, b))


def check_probes(img, tol, name, errors):
    img = img.convert("RGB")
    if img.size != (W, H):
        errors.append("%s size %s" % (name, img.size))
        return
    for (x, y), want in PROBES:
        got = img.getpixel((x, y))
        if not near(got, want, tol):
            errors.append("%s (%d,%d) %s != %s" % (name, x, y, got, want))


def decode_qoi(data):
    assert data[:4] == b"qoif" and data[-8:] == b"\0" * 7 + b"\1"
    w, h, _, _ = struct.unpack(">IIBB", data[4:14])
    index = [(0, 0, 0, 0)] * 64
    px, prev, i = [], (0, 0, 0, 255), 14
    while len(px) < w * h:
        b0 = data[i]
        if b0 == 0xFE:
            prev = (data[i + 1], data[i + 2], data[i + 3], 255); i += 4
        elif b0 >> 6 == 3:
            px += [prev] * ((b0 & 63) + 1); i += 1; continue
        elif b0 >> 6 == 0:
            prev = index[b0]; i += 1
        else:
            raise ValueError("unexpected op")
        index[(prev[0] * 3 + prev[1] * 5 + prev[2] * 7 + prev[3] * 11) % 64] = prev
        px.append(prev)
    img = Image.new("RGB", (w, h))
    img.putdata([p[:3] for p in px])
    return img


def self_check(out, files):
    errors = []
    exact = ["sample.png", "sample.bmp", "sample.tga", "sample.tif", "sample.pcx", "sample.ppm",
             "sample.gif", "index.png", "lossless.webp"]
    for name in exact:
        if name in files:
            check_probes(Image.open(os.path.join(out, name)), 0, name, errors)
    for name in ("sample.jpg", "progressive.jpg", "sample.webp"):
        if name in files:
            check_probes(Image.open(os.path.join(out, name)), 40, name, errors)
    check_probes(decode_qoi(files["sample.qoi"]), 0, "sample.qoi(own decoder)", errors)
    for name in ("sample.psd", "sample.dds", "sample.xpm"):
        try:
            check_probes(Image.open(os.path.join(out, name)), 0, name + "(pillow)", errors)
        except Exception as e:  # older Pillow may lack the reader
            print("note: pillow cannot read %s: %s" % (name, e))
    g = Image.open(os.path.join(out, "sample.gif"))
    if getattr(g, "n_frames", 1) != 2:
        errors.append("sample.gif frames %s" % getattr(g, "n_frames", 1))
    if Image.open(os.path.join(out, "index.png")).mode != "P":
        errors.append("index.png not palette")
    a = Image.open(os.path.join(out, "alpha.png"))
    if a.mode != "RGBA" or a.getpixel((0, 0))[3] != 0 or a.getpixel((W - 1, 0))[3] != 255:
        errors.append("alpha.png alpha ramp")
    e = Image.open(os.path.join(out, "exif.jpg"))
    if e.size != (H, W) or b"\x12\x01\x03\x00\x01\x00\x00\x00\x06\x00" not in files["exif.jpg"][:200]:
        errors.append("exif.jpg orientation/size")
    p = Image.open(os.path.join(out, "progressive.jpg"))
    if not p.info.get("progressive") and not p.info.get("progression"):
        errors.append("progressive.jpg not progressive")
    ico = Image.open(os.path.join(out, "sample.ico"))
    if ico.size != (64, 64) or b"\x89PNG" not in files["sample.ico"]:
        errors.append("sample.ico not 64x64 PNG payload")
    for name, size in (("large.jpg", (3200, 2400)), ("large.png", (1800, 1400)), ("tiny.png", (1, 1)),
                       ("sample.pgm", (W, H)), ("sample.pbm", (W, H)), ("sample.xbm", (W, H))):
        if Image.open(os.path.join(out, name)).size != size:
            errors.append(name + " size")
    for name in ("broken.jpg", "broken.png", "broken.gif"):
        try:
            Image.open(os.path.join(out, name)).load()
            errors.append(name + " decoded fully")
        except Exception:
            pass
    errors += self_check_more(out, files)
    errors += self_check_raster(out, files)
    return errors

# ---- additional fixtures: TGA variants, orientation, TIFF PackBits, XPM cpp>1,
# ---- DDS block compression, WBMP and a preview-sized JPEG ----

# EXIF/TIFF orientation: the viewer mirrors horizontally, then turns clockwise.
# Stored = inverse of what Pillow's exif_transpose applies, so display == base.
STORE_FOR = {1: None, 2: Image.FLIP_LEFT_RIGHT, 3: Image.ROTATE_180, 4: Image.FLIP_TOP_BOTTOM,
             5: Image.TRANSPOSE, 6: Image.ROTATE_90, 7: Image.TRANSVERSE, 8: Image.ROTATE_270}


def stored_for(img, orient):
    op = STORE_FOR[orient]
    return img if op is None else img.transpose(op)


def exif_orientation_be(value):
    tiff = b"MM\0*" + struct.pack(">IH", 8, 1) + struct.pack(">HHIHH", 0x0112, 3, 1, value, 0) + b"\0\0\0\0"
    return b"Exif\0\0" + tiff


def ordered(seq, w, h, top, right):
    rows = [seq[y * w:(y + 1) * w] for y in range(h)]
    if not top:
        rows = rows[::-1]
    if right:
        rows = [r[::-1] for r in rows]
    return [v for r in rows for v in r]


def tga_colour(c, bits):
    r, g, b = c
    if bits in (15, 16):
        v = (r >> 3) << 10 | (g >> 3) << 5 | b >> 3 | (0x8000 if bits == 16 else 0)
        return struct.pack("<H", v)
    return bytes((b, g, r, 255)) if bits == 32 else bytes((b, g, r))


def tga_bytes(img, bits=24, rle=False, top=False, right=False, kind="rgb", chunk=None,
              ident=b"", cmap_bits=24, first=0):
    """TGA writer for every origin. chunk=N cuts packets every N pixels, so
    raw packets run across scanlines; greedy RLE crosses rows on equal runs."""
    w, h = img.size
    if kind == "gray":
        seq = list(img.convert("L").tobytes())
        enc = lambda v: bytes((v,)) if bits == 8 else bytes((v, 255))
        itype, cmap = 3, b""
    else:
        seq = pixels(img)
        if kind == "cmap":
            palette = sorted(set(seq))
            index = {c: i + first for i, c in enumerate(palette)}
            enc = lambda c: struct.pack("<H", index[c])[:bits // 8]
            itype, cmap = 1, b"".join(tga_colour(c, cmap_bits) for c in palette)
        else:
            enc = lambda c: tga_colour(c, bits)
            itype, cmap = 2, b""
    stream = ordered(seq, w, h, top, right)
    alpha = {32: 8, 16: 1}.get(bits, 0) if kind == "rgb" else 0
    desc = alpha | (0x20 if top else 0) | (0x10 if right else 0)
    count = len(cmap) // ((cmap_bits + 7) // 8) if cmap else 0
    out = bytearray(struct.pack("<BBBHHBHHHHBB", len(ident), 1 if cmap else 0, itype | (8 if rle else 0),
                                first if cmap else 0, count, cmap_bits if cmap else 0, 0, 0, w, h, bits, desc))
    out += ident + cmap
    n, i = len(stream), 0
    if not rle:
        out += b"".join(enc(v) for v in stream)
        return bytes(out)
    while i < n:
        if chunk:
            k = min(chunk, n - i)
            seg = stream[i:i + k]
            if k > 1 and all(v == seg[0] for v in seg):
                out += bytes((0x80 | (k - 1),)) + enc(seg[0])
            else:
                out += bytes((k - 1,)) + b"".join(enc(v) for v in seg)
            i += k
            continue
        run = 1
        while i + run < n and run < 128 and stream[i + run] == stream[i]:
            run += 1
        if run >= 2:
            out += bytes((0x80 | (run - 1),)) + enc(stream[i])
            i += run
            continue
        k = 1
        while i + k < n and k < 128 and not (i + k + 1 < n and stream[i + k] == stream[i + k + 1]):
            k += 1
        out += bytes((k - 1,)) + b"".join(enc(v) for v in stream[i:i + k])
        i += k
    return bytes(out)


def packbits_row(row, noop=False):
    out = bytearray(b"\x80" if noop else b"")  # 128 is a legal no-op code
    i, n = 0, len(row)
    while i < n:
        run = 1
        while i + run < n and run < 128 and row[i + run] == row[i]:
            run += 1
        if run >= 2:
            out += bytes((257 - run, row[i]))
            i += run
            continue
        j = i + 1
        while j < n and j - i < 128 and not (j + 1 < n and row[j] == row[j + 1]):
            j += 1
        out.append(j - i - 1)
        out += row[i:j]
        i = j
    return bytes(out)


def tiff_mm_packbits(img, rows_per_strip=7, orient=1):
    """Big-endian chunky RGB TIFF, PackBits per row, IFD after the strips."""
    img = img.convert("RGB")
    w, h = img.size
    raw = img.tobytes()
    strips = []
    for y0 in range(0, h, rows_per_strip):
        strips.append(b"".join(packbits_row(raw[y * w * 3:(y + 1) * w * 3], noop=(y == y0))
                               for y in range(y0, min(h, y0 + rows_per_strip))))
    out = bytearray(b"MM\0*\0\0\0\0")
    offsets = []
    for st in strips:
        offsets.append(len(out))
        out += st
        if len(out) & 1:
            out.append(0)
    bps_at = len(out)
    out += struct.pack(">HHH", 8, 8, 8)
    off_at = len(out)
    out += b"".join(struct.pack(">I", o) for o in offsets)
    len_at = len(out)
    out += b"".join(struct.pack(">I", len(st)) for st in strips)
    entries = [(256, 3, 1, w), (257, 3, 1, h), (258, 3, 3, bps_at), (259, 3, 1, 32773), (262, 3, 1, 2),
               (273, 4, len(strips), off_at), (274, 3, 1, orient), (277, 3, 1, 3), (278, 3, 1, rows_per_strip),
               (279, 4, len(strips), len_at), (284, 3, 1, 1)]
    ifd = len(out)
    out[4:8] = struct.pack(">I", ifd)
    out += struct.pack(">H", len(entries))
    for tag, typ, count, value in entries:
        if typ == 3 and count == 1:
            out += struct.pack(">HHIHH", tag, typ, count, value, 0)
        else:
            out += struct.pack(">HHII", tag, typ, count, value)
    out += b"\0\0\0\0"
    return bytes(out)


XPM_CHARS = " .+@#$%&*=-;>,')!~{]^/(_:<[}|0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
# Colour specs as an XPM writer may emit them; every visual key is exercised.
XPM_SPECS = {RED: "s red_sym m black c #FF0000", GREEN: "c green", BLUE: "g4 white c #00000000FFFF",
             YELLOW: "c yellow", WHITE: "c #FFF", BLACK: "m white c black"}


def xpm_keys(cpp, count):
    keys, n = [], len(XPM_CHARS)
    for i in range(count):
        k = ""
        for _ in range(cpp):
            k = XPM_CHARS[i % n] + k
            i //= n
        keys.append(k)
    return keys


def xpm_cpp(img, cpp, extra=0):
    img = img.convert("RGB")
    w, h = img.size
    px = pixels(img)
    colours = sorted(set(px))
    keys = xpm_keys(cpp, len(colours) + extra)
    # Spread the used keys between unused ones so lookups are not trivial.
    used = keys[::max(1, (len(keys) // len(colours)))][:len(colours)]
    cmap = dict(zip(colours, used))
    lines = ["/* XPM */", "static char *cpp%d[] = {" % cpp, "/* columns rows colors chars-per-pixel */",
             '"%d %d %d %d",' % (w, h, len(keys), cpp)]
    spare = ["c None", "c gray50", "c #123", "c navy", "m black g grey"]
    for i, k in enumerate(keys):
        if k in cmap.values():
            c = next(c for c, v in cmap.items() if v == k)
            lines.append('"%s %s",' % (k, XPM_SPECS[c]))
        else:
            lines.append('"%s %s",' % (k, spare[i % len(spare)]))
    lines.append("/* pixels */")
    rows = ['"%s"' % "".join(cmap[p] for p in px[y * w:(y + 1) * w]) for y in range(h)]
    lines.append(",\n".join(rows))
    lines.append("};")
    return ("\n".join(lines) + "\n").encode("ascii"), cmap


def rgb565(c):
    r, g, b = c
    return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3


def from565(v):
    r, g, b = v >> 11, v >> 5 & 63, v & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def bc1_block(cells):
    # c0 > c1 always selects the four-colour block; a flat block keeps index 0.
    vals = sorted({rgb565(c) for c in cells})
    c0, c1 = vals[-1], vals[0]
    if c0 == c1:
        return struct.pack("<HHI", c0, c1, 0)
    e0, e1 = from565(c0), from565(c1)
    pal = [e0, e1, tuple((2 * a + b) // 3 for a, b in zip(e0, e1)), tuple((a + 2 * b) // 3 for a, b in zip(e0, e1))]
    idx = 0
    for i, c in enumerate(cells):
        best = min(range(4), key=lambda k: sum((x - y) ** 2 for x, y in zip(c, pal[k])))
        idx |= best << (2 * i)
    return struct.pack("<HHI", c0, c1, idx)


def dds_header(w, h, pf_flags, fourcc=b"\0\0\0\0", bits=0, masks=(0, 0, 0, 0), linear=0):
    pf = struct.pack("<II4sIIIII", 32, pf_flags, fourcc, bits, *masks)
    hdr = struct.pack("<IIIIIII44x", 124, 0x81007 if linear else 0x100F, h, w, linear, 0, 1) + pf
    return b"DDS " + hdr + struct.pack("<IIII4x", 0x1000, 0, 0, 0)


def dds_bc(img, fourcc, dx10=None):
    img = img.convert("RGB")
    w, h = img.size
    px = pixels(img)
    data = bytearray()
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            cells = [px[min(h - 1, by + y) * w + min(w - 1, bx + x)] for y in range(4) for x in range(4)]
            if fourcc == b"DXT5":
                data += bytes((255, 0, 0, 0, 0, 0, 0, 0))
            data += bc1_block(cells)
    hdr = dds_header(w, h, 4, b"DX10" if dx10 else fourcc, linear=len(data))
    if dx10:
        hdr += struct.pack("<IIIII", dx10, 3, 0, 1, 0)
    return hdr + bytes(data)


def dds_565(img):
    img = img.convert("RGB")
    w, h = img.size
    hdr = dds_header(w, h, 0x40, bits=16, masks=(0xF800, 0x07E0, 0x001F, 0))
    return hdr + b"".join(struct.pack("<H", rgb565(c)) for c in pixels(img))


def mbint(v):
    out = [v & 127]
    v >>= 7
    while v:
        out.append(0x80 | (v & 127))
        v >>= 7
    return bytes(reversed(out))


def wbmp_bytes(img):
    bw = img.convert("L").point(lambda v: 255 if v > 100 else 0)
    w, h = bw.size
    out = bytearray(b"\0\0" + mbint(w) + mbint(h))
    for y in range(h):
        row = bytearray((w + 7) // 8)
        for x in range(w):
            if bw.getpixel((x, y)):
                row[x // 8] |= 128 >> (x & 7)
        out += row
    return bytes(out)


MORE_NAMES = set()


def build_more(base):
    f = {}
    band = Image.new("RGB", (W, H), RED)
    band.paste(BLUE, (0, H // 2, W, H))
    # TGA: every origin corner, raw/RLE, 15/16/24/32 bit, colour-mapped and grey.
    f["tga-rle24-bl.tga"] = tga_bytes(base, 24, rle=True)
    f["tga-rle32-tl.tga"] = tga_bytes(base, 32, rle=True, top=True)
    f["tga-raw16-tr.tga"] = tga_bytes(base, 16, top=True, right=True)
    f["tga-rle16-br.tga"] = tga_bytes(base, 16, rle=True, right=True)
    f["tga-raw15-bl.tga"] = tga_bytes(base, 15, ident=b"synthetic")
    f["tga-raw24-br.tga"] = tga_bytes(base, 24, right=True, ident=b"id")
    f["tga-wrap24-tr.tga"] = tga_bytes(base, 24, rle=True, top=True, right=True, chunk=128)
    f["tga-wrap16-bl.tga"] = tga_bytes(base, 16, rle=True, chunk=100)
    f["tga-cmap-rle-tl.tga"] = tga_bytes(base, 8, rle=True, top=True, kind="cmap", first=16)
    f["tga-cmap16-raw-br.tga"] = tga_bytes(base, 16, right=True, kind="cmap", cmap_bits=16)
    f["gray-rle.tga"] = tga_bytes(base, 8, rle=True, kind="gray")
    f["band-rle.tga"] = tga_bytes(band, 24, rle=True, top=True)
    # EXIF orientation 1..8; little- and big-endian TIFF headers alternate.
    for o in range(1, 9):
        ex = exif_orientation(o) if o & 1 else exif_orientation_be(o)
        f["orient%d.jpg" % o] = save_bytes(stored_for(base, o), "JPEG", quality=95, exif=ex)
    for o in (3, 5, 8):
        f["orient%d.tif" % o] = save_bytes(stored_for(base, o), "TIFF", compression="packbits", tiffinfo={274: o})
    f["orient6-mm.tif"] = tiff_mm_packbits(stored_for(base, 6), orient=6)
    f["mm-packbits.tif"] = tiff_mm_packbits(base)
    f["packbits.tif"] = save_bytes(pattern(400, 300), "TIFF", compression="packbits")
    f["gray-packbits.tif"] = save_bytes(base.convert("L"), "TIFF", compression="packbits")
    f["large.tif"] = save_bytes(pattern(2200, 1700), "TIFF", compression="packbits")
    f["cpp2.xpm"], _ = xpm_cpp(base, 2, extra=40)
    f["cpp3.xpm"], _ = xpm_cpp(base, 3, extra=300)
    f["cpp4.xpm"], _ = xpm_cpp(base, 4, extra=5)
    f["dxt1.dds"] = dds_bc(base, b"DXT1")
    f["dxt1-odd.dds"] = dds_bc(pattern(158, 118), b"DXT1")
    f["dxt5.dds"] = dds_bc(base, b"DXT5")
    f["dx10-bc1.dds"] = dds_bc(base, b"DXT1", dx10=71)
    f["rgb565.dds"] = dds_565(base)
    f["sample.wbmp"] = wbmp_bytes(pattern(161, H))
    # 3000x1500 needs the 1/4 scale but is too short for the 1/8 preview.
    f["wide.jpg"] = save_bytes(pattern(3000, 1500), "JPEG", quality=85)
    for name in ("tga-rle24-bl.tga", "dxt1.dds", "packbits.tif", "sample.wbmp", "cpp2.xpm"):
        f["broken." + name.split(".", 1)[0] + "." + name.rsplit(".", 1)[1]] = f[name][: len(f[name]) // 2]
    MORE_NAMES.update(f)
    return f


def check_quads(img, tol, name, errors, colours=(RED, GREEN, BLUE, YELLOW)):
    """Same probe points as test_pictures.c: one eighth in from each corner."""
    img = img.convert("RGB")
    w, h = img.size
    for q, want in enumerate(colours):
        x = w - 1 - w // 8 if q & 1 else w // 8
        y = h - 1 - h // 8 if q & 2 else h // 8
        got = img.getpixel((x, y))
        if not near(got, want, tol):
            errors.append("%s q%d (%d,%d) %s != %s" % (name, q, x, y, got, want))


def wbmp_decode(data):
    i = 2
    dims = []
    for _ in range(2):
        v = 0
        while True:
            b = data[i]; i += 1
            v = v << 7 | (b & 127)
            if not b & 128:
                break
        dims.append(v)
    w, h = dims
    stride = (w + 7) // 8
    img = Image.new("L", (w, h))
    img.putdata([255 if data[i + y * stride + x // 8] & (128 >> (x & 7)) else 0 for y in range(h) for x in range(w)])
    return img


def xpm_decode(data):
    strings = []
    for line in data.decode("ascii").splitlines():
        if line.startswith('"'):
            strings.append(line[1:line.rindex('"')])
    w, h, n, cpp = map(int, strings[0].split())
    table = {s[:cpp]: s[cpp:].split() for s in strings[1:1 + n]}
    named = {"green": GREEN, "yellow": YELLOW, "black": BLACK}
    img = Image.new("RGB", (w, h))
    out = []
    for row in strings[1 + n:1 + n + h]:
        for x in range(w):
            spec = table[row[x * cpp:(x + 1) * cpp]]
            v = spec[spec.index("c") + 1]
            if v.startswith("#"):
                per = (len(v) - 1) // 3
                out.append(tuple(int(v[1 + k * per:1 + (k + 1) * per], 16) * 255 // (16 ** per - 1) for k in range(3)))
            else:
                out.append(named[v])
    img.putdata(out)
    return img


def tga_reference(data):
    """Plain reading of the TGA layout, used where Pillow lacks a mode
    (15-bit, 16-bit indices) or rejects packets that cross scanlines."""
    idlen, cmtype, itype, first, count, cbits, _, _, w, h, bits, desc = struct.unpack("<BBBHHBHHHHBB", data[:18])
    i = 18 + idlen
    def colour(raw, b):
        if b in (15, 16):
            v = struct.unpack("<H", raw)[0]
            return tuple((c << 3 | c >> 2) for c in (v >> 10 & 31, v >> 5 & 31, v & 31))
        return (raw[2], raw[1], raw[0])
    palette = []
    if cmtype:
        step = (cbits + 7) // 8
        palette = [colour(data[i + k * step:i + (k + 1) * step], cbits) for k in range(count)]
        i += step * count
    step = (bits + 7) // 8
    def value(raw):
        if itype & 7 == 1:
            return palette[int.from_bytes(raw, "little") - first]
        if itype & 7 == 3:
            return (raw[0],) * 3
        return colour(raw, bits)
    seq = []
    while len(seq) < w * h:
        if itype & 8:
            code = data[i]; i += 1
            n = (code & 127) + 1
            if code & 128:
                seq += [value(data[i:i + step])] * n; i += step
                continue
        else:
            n = 1
        for _ in range(n):
            seq.append(value(data[i:i + step])); i += step
    if len(seq) != w * h or i > len(data):
        raise ValueError("tga length")
    rows = [seq[y * w:(y + 1) * w] for y in range(h)]
    if desc & 0x10:
        rows = [r[::-1] for r in rows]
    if not desc & 0x20:
        rows = rows[::-1]
    img = Image.new("RGB", (w, h))
    img.putdata([v for r in rows for v in r])
    return img


def self_check_more(out, files):
    errors = []
    opened = lambda name: Image.open(os.path.join(out, name))
    grey = [tuple([v] * 3) for v in (76, 149, 29, 225)]
    for name in sorted(MORE_NAMES):
        data = files[name]
        if name.startswith("broken."):
            continue
        try:
            if name.endswith(".tga"):
                imgs = [("ref", tga_reference(data))]
                right = bool(data[17] & 0x10)
                if right:  # Pillow rejects right-to-left origins: decode as left, mirror back.
                    data = data[:17] + bytes((data[17] & ~0x10,)) + data[18:]
                try:
                    img = Image.open(io.BytesIO(data))
                    img.load()
                    imgs.append(("pillow", img.transpose(Image.FLIP_LEFT_RIGHT) if right else img))
                except Exception as e:
                    print("note: pillow cannot read %s: %s" % (name, e))
                for how, img in imgs:
                    label = "%s(%s)" % (name, how)
                    if name.startswith("gray"):
                        check_quads(img, 1, label, errors, grey)
                    elif name.startswith("band"):
                        check_quads(img, 0, label, errors, (RED, RED, BLUE, BLUE))
                    else:
                        check_quads(img, 8, label, errors)
            elif name.startswith("orient"):
                img = ImageOps.exif_transpose(opened(name))
                check_quads(img, 40, name, errors)
                if img.size != (W, H):
                    errors.append("%s display size %s" % (name, img.size))
            elif name.endswith(".tif"):
                img = opened(name)
                if img.info.get("compression") != "packbits":
                    errors.append(name + " not packbits")
                if name.startswith("gray"):
                    check_quads(img.convert("RGB"), 1, name, errors, grey)
                else:
                    check_quads(img, 0, name, errors)
            elif name.endswith(".dds"):
                check_quads(opened(name), 8, name, errors)
            elif name.endswith(".xpm"):
                check_quads(xpm_decode(data), 0, name, errors)
            elif name == "sample.wbmp":
                check_quads(wbmp_decode(data).convert("RGB"), 0, name, errors, (BLACK, WHITE, BLACK, WHITE))
            elif name == "wide.jpg":
                check_quads(opened(name), 40, name, errors)
        except Exception as e:
            errors.append("%s: %s: %s" % (name, type(e).__name__, e))
    if opened("large.tif").size != (2200, 1700) or opened("wide.jpg").size != (3000, 1500):
        errors.append("large.tif/wide.jpg size")
    if files["tga-rle24-bl.tga"][2] != 10 or files["tga-cmap-rle-tl.tga"][2] != 9 or files["gray-rle.tga"][2] != 11:
        errors.append("tga RLE image types")
    for name in ("broken.tga-rle24-bl.tga", "broken.dxt1.dds", "broken.packbits.tif"):
        try:
            with warnings.catch_warnings():  # a cut TIFF also trips Pillow's EXIF warning
                warnings.simplefilter("ignore")
                opened(name).load()
            errors.append(name + " decoded fully")
        except Exception:
            pass
    return errors


# ---- SGI image, Sun raster and headerless Windows DIB ----

def sgi_rle_row(row):
    """SGI byte RLE: n<128 repeats the next byte n times, 0x80|n copies n bytes, 0 ends."""
    out, i, n = bytearray(), 0, len(row)
    while i < n:
        run = 1
        while i + run < n and run < 127 and row[i + run] == row[i]:
            run += 1
        if run >= 3:
            out += bytes((run, row[i]))
            i += run
            continue
        j = i + 1
        while j < n and j - i < 127 and not (j + 2 < n and row[j] == row[j + 1] == row[j + 2]):
            j += 1
        out.append(0x80 | (j - i))
        out += row[i:j]
        i = j
    return bytes(out + b"\0")


def sgi_bytes(img, rle=False, bpc=1, zsize=None):
    """SGI with planar 8-bit channels; rows are stored bottom first. RLE rows
    are written last row first and identical rows share one offset, as the
    format allows, so the offset tables are neither monotonic nor unique."""
    mode = {1: "L", 3: "RGB", 4: "RGBA"}
    z = zsize or {"L": 1, "RGB": 3, "RGBA": 4}[img.mode]
    img = img.convert(mode[z])
    w, h = img.size
    hdr = struct.pack(">HBBHHHHII4s80sI", 474, 1 if rle else 0, bpc, 2 if z == 1 else 3, w, h, z, 0, 255,
                      b"", b"synthetic", 0)
    hdr += b"\0" * (512 - len(hdr))
    planes = [band.tobytes() for band in img.split()]
    rows = [planes[c][(h - 1 - y) * w:(h - y) * w] for c in range(z) for y in range(h)]
    if not rle:
        return hdr + b"".join(rows)
    body, seen = bytearray(), {}
    starts, lengths = [0] * len(rows), [0] * len(rows)
    data_at = len(hdr) + 8 * len(rows)
    for k in reversed(range(len(rows))):
        enc = sgi_rle_row(rows[k])
        if enc not in seen:
            seen[enc] = data_at + len(body)
            body += enc
        starts[k], lengths[k] = seen[enc], len(enc)
    return hdr + struct.pack(">%dI" % len(rows), *starts) + struct.pack(">%dI" % len(rows), *lengths) + bytes(body)


def sun_rle(data):
    """Sun byte RLE: 0x80 n v repeats v n+1 times, 0x80 0 is a single 0x80."""
    out, i, n = bytearray(), 0, len(data)
    while i < n:
        v, run = data[i], 1
        while i + run < n and run < 256 and data[i + run] == v:
            run += 1
        if run >= 3 or v == 0x80:
            out += bytes((0x80, 0)) if (v == 0x80 and run == 1) else bytes((0x80, run - 1, v))
            i += run
        else:
            out += bytes((v,)) * run
            i += run
    return bytes(out)


def sun_bytes(img, depth, kind=1, palette=None, zero_length=False):
    """Sun raster, big-endian. Rows pad to 16 bits. 24 bit is BGR (RGB for
    type 3); 32 bit is XBGR / XRGB with the pad byte first. 1 bit: set = black."""
    w, h = img.size
    maptype, cmap = 0, b""
    if depth == 1:
        bw = img.convert("L").point(lambda v: 255 if v > 100 else 0)
        stride = (w + 7) // 8
        raw = bytearray()
        for y in range(h):
            row = bytearray(stride)
            for x in range(w):
                if not bw.getpixel((x, y)):
                    row[x // 8] |= 128 >> (x & 7)
            raw += row + (b"\0" if stride & 1 else b"")
    elif depth == 8:
        if palette is None:  # no colour map: grey levels
            rows = [img.convert("L").tobytes()[y * w:(y + 1) * w] for y in range(h)]
        else:
            maptype = 1
            cmap = bytes(c[0] for c in palette) + bytes(c[1] for c in palette) + bytes(c[2] for c in palette)
            index = {}
            for i, c in enumerate(palette):
                index.setdefault(c, i)
            px = pixels(img)
            rows = [bytes(index[c] for c in px[y * w:(y + 1) * w]) for y in range(h)]
        raw = b"".join(r + (b"\0" if w & 1 else b"") for r in rows)
    else:
        px = pixels(img)
        order = (lambda c: c) if kind == 3 else (lambda c: c[::-1])
        lead = b"\0" if depth == 32 else b""
        raw = bytearray()
        for y in range(h):
            row = b"".join(lead + bytes(order(c)) for c in px[y * w:(y + 1) * w])
            raw += row + (b"\0" if len(row) & 1 else b"")
    body = sun_rle(bytes(raw)) if kind == 2 else bytes(raw)
    return struct.pack(">8I", 0x59A66A95, w, h, depth, 0 if zero_length else len(body), kind, maptype,
                       len(cmap)) + cmap + body


def dib_bytes(img, bits, top_down=False, used=0):
    """Headerless BITMAPINFOHEADER DIB, BI_RGB. Palette entries are BGR0."""
    w, h = img.size
    px = pixels(img)
    palette = []
    if bits <= 8:
        palette = sorted(set(px))
        palette += [(0x40, 0x40, 0x40)] * ((used or 1 << bits) - len(palette))
    index = {c: i for i, c in reversed(list(enumerate(palette)))}
    stride = (w * bits + 31) // 32 * 4
    rows = []
    for y in range(h):
        line = px[y * w:(y + 1) * w]
        if bits == 32:
            row = b"".join(bytes((b, g, r, 0)) for r, g, b in line)
        elif bits == 24:
            row = b"".join(bytes((b, g, r)) for r, g, b in line)
        else:
            acc, n, row = 0, 0, bytearray()
            for c in line:
                acc = acc << bits | index[c]
                n += bits
                if n == 8:
                    row.append(acc); acc = n = 0
            if n:
                row.append(acc << (8 - n))
            row = bytes(row)
        rows.append(row + b"\0" * (stride - len(row)))
    if not top_down:
        rows.reverse()
    hdr = struct.pack("<IiiHHIIiiII", 40, w, -h if top_down else h, 1, bits, 0, stride * h, 2835, 2835, used, 0)
    return hdr + b"".join(bytes((b, g, r, 0)) for r, g, b in palette) + b"".join(rows)


RASTER_NAMES = set()


def build_raster(base):
    f = {}
    band = Image.new("RGB", (W, H), RED)
    band.paste(BLUE, (0, H // 2, W, H))
    # Row orientation: 16x5, only the top row red. A decoder that keeps the
    # bottom-first storage order shows the red row at the bottom instead.
    rows = Image.new("RGB", (16, 5), BLUE)
    rows.paste(RED, (0, 0, 16, 1))
    ramp = base.convert("RGBA")
    ramp.putalpha(Image.linear_gradient("L").rotate(90).resize(base.size))
    # SGI: Pillow writes verbatim files; RLE files are hand-written.
    f["sample.sgi"] = save_bytes(base, "SGI")
    f["gray.bw"] = save_bytes(base.convert("L"), "SGI")
    f["ramp.rgba"] = save_bytes(ramp, "SGI")
    f["rle.rgb"] = sgi_bytes(base, rle=True)
    f["gray-rle.sgi"] = sgi_bytes(base.convert("L"), rle=True)
    f["rle-alpha.sgi"] = sgi_bytes(ramp, rle=True)
    f["band-rle.sgi"] = sgi_bytes(band, rle=True)
    f["rows.sgi"] = sgi_bytes(rows)
    f["rows-rle.sgi"] = sgi_bytes(rows, rle=True)
    # Sun raster. Odd widths exercise the 16-bit row padding.
    odd = pattern(161, H)
    used = sorted(set(pixels(odd)))
    # 256 entries with white at index 0x80, so the RLE stream needs both the
    # escaped single 0x80 and runs of 0x80; the rest of the map is filler.
    pal = [(1, 2, 3)] * 256
    for c, i in zip([WHITE] + [c for c in used if c != WHITE], (0x80, 0x7F, 0x00, 0xFF, 0x81, 0x01)):
        pal[i] = c
    f["sun24.ras"] = sun_bytes(odd, 24, kind=1)
    f["sun24-old.sun"] = sun_bytes(base, 24, kind=0, zero_length=True)
    f["sun-rgb.ras"] = sun_bytes(odd, 24, kind=3)
    f["sun32.ras"] = sun_bytes(base, 32, kind=1)
    f["sun32-rgb.ras"] = sun_bytes(base, 32, kind=3)
    f["sun8.ras"] = sun_bytes(odd, 8, palette=used)
    f["sun-rle8.ras"] = sun_bytes(odd, 8, kind=2, palette=pal)
    f["sun-rle24.ras"] = sun_bytes(base, 24, kind=2)
    f["band-rle.ras"] = sun_bytes(band, 24, kind=2)
    f["gray-sun8.ras"] = sun_bytes(base, 8)
    f["mono.ras"] = sun_bytes(odd, 1)
    f["mono-rle.sun"] = sun_bytes(odd, 1, kind=2)
    # Headerless DIB: Pillow's DIB writer (bottom-up 24/8/1 bit) and hand-written variants.
    f["sample.dib"] = save_bytes(base, "DIB")
    f["index.dib"] = save_bytes(base.convert("P", palette=Image.ADAPTIVE, colors=8), "DIB")
    f["mono.dib"] = save_bytes(odd.convert("L").point(lambda v: 255 if v > 100 else 0).convert("1"), "DIB")
    f["top32.dib"] = dib_bytes(base, 32, top_down=True)
    f["pal4.dib"] = dib_bytes(odd, 4, used=7)
    f["rows.dib"] = dib_bytes(rows, 24)
    f["bmfile.dib"] = save_bytes(base, "BMP")  # a .dib that is really a BMP file
    # Malformed: cut data, unsupported variants and impossible headers.
    for name in ("rle.rgb", "sample.sgi", "sun-rle8.ras", "sun24.ras", "sample.dib"):
        f["broken.cut-" + name] = f[name][: len(f[name]) * 2 // 3]
    hdr = bytearray(f["sample.sgi"])
    hdr[3] = 2  # 16-bit channels, without the data
    f["broken.bpc2.sgi"] = bytes(hdr)
    hdr = bytearray(f["sample.sgi"])
    hdr[10:12] = struct.pack(">H", 2)  # two channels
    f["broken.zsize2.sgi"] = bytes(hdr)
    hdr = bytearray(f["sample.sgi"])
    hdr[6:10] = struct.pack(">HH", 40000, 40000)
    f["broken.huge.sgi"] = bytes(hdr)
    rle = bytearray(f["rle.rgb"])
    rle[512:516] = struct.pack(">I", len(rle) + 100)  # first row starts past the end
    f["broken.offset.rgb"] = bytes(rle)
    rle = bytearray(f["rows-rle.sgi"])
    start, = struct.unpack(">I", rle[512:516])
    rle[start:start + 2] = bytes((127, 0))  # bottom row: 127 pixels into a 16-pixel row
    f["broken.overrun.sgi"] = bytes(rle)
    sun = bytearray(f["sun24.ras"])
    sun[12:16] = struct.pack(">I", 16)
    f["broken.depth16.ras"] = bytes(sun)
    sun = bytearray(f["sun24.ras"])
    sun[20:24] = struct.pack(">I", 4)  # TIFF-converted type
    f["broken.type4.ras"] = bytes(sun)
    sun = bytearray(f["sun8.ras"])
    sun[28:32] = struct.pack(">I", 1000)  # map longer than the file and not a multiple of 3
    f["broken.map.ras"] = bytes(sun)
    sun = bytearray(f["sun24.ras"])
    sun[4:12] = struct.pack(">II", 100000, 100000)
    f["broken.huge.ras"] = bytes(sun)
    dib = bytearray(f["index.dib"])
    dib[16:20] = struct.pack("<I", 1)  # BI_RLE8 is not supported
    f["broken.rle8.dib"] = bytes(dib)
    dib = bytearray(f["sample.dib"])
    dib[8:12] = struct.pack("<i", 0)
    f["broken.empty.dib"] = bytes(dib)
    dib = bytearray(f["index.dib"])
    dib[32:36] = struct.pack("<I", 1000)  # more colours than 8 bits can index
    f["broken.colors.dib"] = bytes(dib)
    RASTER_NAMES.update(f)
    return f


def sgi_reference(data):
    magic, storage, bpc, _, w, h, z = struct.unpack(">HBBHHHH", data[:12])
    assert magic == 474 and bpc == 1 and z in (1, 3, 4)
    planes = []
    for c in range(z):
        rows = []
        for y in range(h):
            k = c * h + y
            if storage:
                at, = struct.unpack(">I", data[512 + 4 * k:516 + 4 * k])
                row = bytearray()
                while True:
                    code = data[at]; at += 1
                    n = code & 127
                    if not n:
                        break
                    if code & 128:
                        row += data[at:at + n]; at += n
                    else:
                        row += bytes((data[at],)) * n; at += 1
                if len(row) != w:
                    raise ValueError("sgi row length")
            else:
                row = data[512 + k * w:512 + (k + 1) * w]
            rows.append(bytes(row))
        planes.append(b"".join(reversed(rows)))
    if z == 1:
        planes *= 3
    img = Image.new("RGB", (w, h))
    img.frombytes(b"".join(bytes(t) for t in zip(*planes[:3])))
    return img


def sun_reference(data):
    magic, w, h, depth, _, kind, maptype, maplen = struct.unpack(">8I", data[:32])
    assert magic == 0x59A66A95 and maptype in (0, 1)
    cmap = data[32:32 + maplen]
    body = data[32 + maplen:]
    if kind == 2:
        raw, i = bytearray(), 0
        while i < len(body):
            if body[i] != 0x80:
                raw.append(body[i]); i += 1
            elif body[i + 1] == 0:
                raw.append(0x80); i += 2
            else:
                raw += bytes((body[i + 2],)) * (body[i + 1] + 1); i += 3
        body = bytes(raw)
    stride = ((w * depth + 7) // 8 + 1) & ~1
    n = len(cmap) // 3
    out = []
    for y in range(h):
        row = body[y * stride:(y + 1) * stride]
        for x in range(w):
            if depth == 1:
                out.append(BLACK if row[x // 8] & (128 >> (x & 7)) else WHITE)
            elif depth == 8:
                v = row[x]
                out.append((cmap[v], cmap[n + v], cmap[2 * n + v]) if maptype else (v, v, v))
            else:
                c = row[x * depth // 8:(x + 1) * depth // 8][-3:]
                out.append(tuple(c) if kind == 3 else tuple(c[::-1]))
    img = Image.new("RGB", (w, h))
    img.putdata(out)
    return img


def self_check_raster(out, files):
    errors = []
    grey = [tuple([v] * 3) for v in (76, 149, 29, 225)]
    mono = (BLACK, WHITE, BLACK, WHITE)
    for name in sorted(RASTER_NAMES):
        if name.startswith("broken."):
            continue
        data = files[name]
        imgs = []
        try:
            if name.endswith((".sgi", ".rgb", ".rgba", ".bw")):
                imgs.append(("ref", sgi_reference(data)))
            elif name.endswith((".ras", ".sun")):
                imgs.append(("ref", sun_reference(data)))
            # Pillow reads 32-bit Sun as BGRX (pad last), and it drops the 16-bit row
            # padding inside RLE data; ImageMagick and netpbm pad after expansion.
            if not name.startswith("sun32") and name not in ("sun-rle8.ras", "mono-rle.sun"):
                with warnings.catch_warnings():
                    warnings.simplefilter("ignore")
                    if name.endswith(".dib") and name != "bmfile.dib":
                        from PIL import BmpImagePlugin
                        img = BmpImagePlugin.DibImageFile(io.BytesIO(data))
                    else:
                        img = Image.open(io.BytesIO(data))
                    img.load()
                imgs.append(("pillow", img))
        except Exception as e:
            errors.append("%s: %s: %s" % (name, type(e).__name__, e))
        for how, img in imgs:
            label = "%s(%s)" % (name, how)
            img = img.convert("RGB")
            if name.startswith("rows"):
                if img.size != (16, 5) or img.getpixel((3, 0)) != RED or img.getpixel((3, 1)) != BLUE \
                        or img.getpixel((3, 4)) != BLUE:
                    errors.append(label + " row order")
            elif name.startswith("gray"):
                check_quads(img, 1, label, errors, grey)
            elif name.startswith("mono"):
                check_quads(img, 0, label, errors, mono)
            elif name.startswith("band"):
                check_quads(img, 0, label, errors, (RED, RED, BLUE, BLUE))
            else:
                check_quads(img, 0, label, errors)
    if b"\x80\x00" not in files["sun-rle8.ras"][32 + 768:] or files["sun-rle8.ras"][23] != 2:
        errors.append("sun-rle8.ras lacks an escaped 0x80")
    if files["rle.rgb"][2] != 1 or files["sample.sgi"][2] != 0 or files["sample.dib"][:4] != b"\x28\0\0\0":
        errors.append("sgi storage / dib header")
    for name in ("broken.cut-rle.rgb", "broken.cut-sun-rle8.ras", "broken.overrun.sgi"):
        try:
            (sgi_reference if name.endswith(("rgb", "sgi")) else sun_reference)(files[name])
            errors.append(name + " decoded fully")
        except Exception:
            pass
    return errors


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: make_pictures.py NEW_OUTPUT_DIR")
    out = sys.argv[1]
    if os.path.exists(out) and (not os.path.isdir(out) or os.listdir(out)):
        sys.exit("refusing: %s exists and is not an empty directory" % out)
    os.makedirs(out, exist_ok=True)
    files = build()
    for name in sorted(files):
        with open(os.path.join(out, name), "xb") as fh:
            fh.write(files[name])
    errors = self_check(out, files)
    for name in sorted(files):
        print("%-16s %8d" % (name, len(files[name])))
    if errors:
        print("SELF-CHECK FAILED:\n  " + "\n  ".join(errors))
        sys.exit(1)
    print("self-check ok: %d files" % len(files))


if __name__ == "__main__":
    main()
