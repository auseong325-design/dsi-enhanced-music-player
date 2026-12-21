"""Exercise comic archive import (CBZ/ZIP, CBT/TAR, CB7/7Z, CBR/RAR) of the converter on synthetic inputs.

Every archive holds the same two original solid-colour pages, stored out of order (p10 before p2),
plus members the converter must skip. Each archive is first read back the way the converter reads
it on Windows, through bsdtar re-writing it as a pax stream, so a broken fixture fails here and not
inside the converter.

    python -X utf8 scripts/test_comic_tool.py --fixtures .local/comic --fixtures-only
    python -X utf8 scripts/test_comic_tool.py --exe "dist/DSi Media.exe" --fixtures .local/comic-run
"""
import argparse
import hashlib
import io
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import zipfile
import zlib

from PIL import Image

PAGES = {"p2.jpg": "#20a040", "p10.png": "#2040d0"}      # Natural order: p2 then p10.
ORDER = ["p2.jpg", "p10.png"]
SKIPPED = {".hidden.png": b"junk", "__MACOSX/._p2.jpg": b"junk", "readme.txt": b"text"}
# Stored order differs from natural and plain text order: p10 < p2 as plain strings.
STORED = ["p10.png", ".hidden.png", "__MACOSX/._p2.jpg", "readme.txt", "p2.jpg"]
SEVEN_ZIP = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "7-Zip" / "7z.exe"
PICTURE = ("jpg", "jpeg", "png", "webp", "gif", "bmp", "tif", "tiff", "avif", "heic", "heif")


def bsdtar():
    """Windows ships libarchive's bsdtar as System32\\tar.exe; GNU tar cannot read 7z or RAR."""
    for name in (shutil.which("bsdtar"),
                 Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32" / "tar.exe"):
        if name and Path(name).is_file():
            run = subprocess.run([str(name), "--version"], capture_output=True, text=True)
            if "bsdtar" in run.stdout:
                return str(name)
    raise SystemExit("bsdtar not found (Windows 10 1803+ has C:\\Windows\\System32\\tar.exe)")


def page_bytes():
    out = {}
    for name, color in PAGES.items():
        data = io.BytesIO()
        Image.new("RGB", (300, 400), color).save(data, "JPEG" if name.endswith(".jpg") else "PNG")
        out[name] = data.getvalue()
    return out


def members():
    pages = page_bytes()
    return [(name, pages.get(name, SKIPPED.get(name))) for name in STORED]


def write_zip(path):
    with zipfile.ZipFile(path, "x", zipfile.ZIP_DEFLATED) as z:
        for name, data in members():
            z.writestr(name, data)


def write_tar(path, escape=True):
    """USTAR, with a "../" member and a folder entry that must both be ignored."""
    with tarfile.open(path, "x", format=tarfile.USTAR_FORMAT) as t:
        folder = tarfile.TarInfo("__MACOSX")
        folder.type, folder.mode, folder.mtime = tarfile.DIRTYPE, 0o755, 1767225600
        t.addfile(folder)
        extra = [("../escape.png", page_bytes()["p10.png"])] if escape else []
        for name, data in [*members(), *extra]:
            info = tarfile.TarInfo(name)
            info.size, info.mode, info.mtime = len(data), 0o644, 1767225600
            t.addfile(info, io.BytesIO(data))


def write_7z(path, stage):
    """7-Zip when installed (LZMA2), otherwise bsdtar's own 7zip writer."""
    stage.mkdir()
    for name, data in members():
        (stage / name).parent.mkdir(parents=True, exist_ok=True)
        (stage / name).write_bytes(data)
    names = [name.replace("/", "\\") for name in STORED]
    if SEVEN_ZIP.is_file():
        subprocess.run([str(SEVEN_ZIP), "a", "-t7z", "-mx=5", "-bd", "-bso0", str(path), *names],
                       cwd=stage, check=True)
        return "7z.exe"
    subprocess.run([bsdtar(), "--format=7zip", "-cf", str(path), *STORED], cwd=stage, check=True)
    return "bsdtar"


def dos_time(year=2026, month=1, day=1, hour=12, minute=0, second=0):
    return ((year-1980) << 25 | month << 21 | day << 16 | hour << 11 | minute << 5 | second//2)


def rar_block(kind, flags, body):
    """RAR 1.5-4.x block: CRC16 is the low half of CRC32 over everything after the CRC field."""
    head = struct.pack("<BHH", kind, flags, 7 + len(body)) + body
    return struct.pack("<H", zlib.crc32(head) & 0xFFFF) + head


def write_rar4(path):
    """Uncompressed (Store, method 0x30) RAR4 written from the public format, ASCII names only."""
    out = [b"Rar!\x1a\x07\x00", rar_block(0x73, 0, bytes(6))]
    for name, data in members():
        raw = name.replace("/", "\\").encode("ascii")
        body = struct.pack("<IIBIIBBHI", len(data), len(data), 2, zlib.crc32(data), dos_time(),
                           20, 0x30, len(raw), 0x20) + raw
        # 0x8000: LONG_BLOCK, the packed data follows the header.
        out += [rar_block(0x74, 0x8000, body), data]
    out.append(rar_block(0x7B, 0x4000, b""))
    path.write_bytes(b"".join(out))


def natural(name):
    return [int(part) if part.isdigit() else part.casefold() for part in re.split(r"(\d+)", name)]


def stream(tar, path):
    """Read an archive as the converter does: bsdtar -cf - --format=pax @archive into tarfile."""
    run = subprocess.run([tar, "-cf", "-", "--format=pax", "@" + str(path.resolve())],
                         capture_output=True)
    assert run.returncode == 0, (path.name, run.stderr.decode(errors="replace"))
    found = {}
    with tarfile.open(fileobj=io.BytesIO(run.stdout), mode="r:") as t:
        for info in t:
            if info.isfile():
                found[info.name.replace("\\", "/")] = t.extractfile(info).read()
    return found


def wanted(names):
    keep = [n for n in names if n.rsplit(".", 1)[-1].lower() in PICTURE
            and not any(p.startswith(".") or p in ("__MACOSX", "..") for p in n.split("/"))]
    return sorted(keep, key=natural)


def validate(tar, path, source_hash):
    found = stream(tar, path)
    pages = wanted(found)
    assert pages == ORDER, (path.name, sorted(found), pages)
    assert set(SKIPPED) <= set(found), (path.name, sorted(found))
    for name in pages:
        assert hashlib.sha256(found[name]).hexdigest() == source_hash[name], (path.name, name)
        with Image.open(io.BytesIO(found[name])) as im:
            assert im.size == (300, 400) and near(im.convert("RGB").getpixel((150, 200)), PAGES[name])
    if SEVEN_ZIP.is_file():
        run = subprocess.run([str(SEVEN_ZIP), "t", "-bd", str(path)], capture_output=True, text=True,
                             errors="replace")
        assert run.returncode == 0, (path.name, run.stdout, run.stderr)
    return sorted(found)


def near(rgb, hexcolor, tol=40):
    want = Image.new("RGB", (1, 1), hexcolor).getpixel((0, 0))
    return all(abs(a-b) <= tol for a, b in zip(rgb, want))


def fixtures(root, scratch):
    """Inputs are named <Kind>.<suffix> so every output stem is unique."""
    made = {}
    write_zip(root / "Zip.cbz")
    write_zip(root / "ZipPlain.zip")
    write_tar(root / "Tar.cbt")
    write_tar(root / "TarPlain.tar", escape=False)
    made["7z"] = write_7z(root / "Seven.cb7", scratch / "stage-cb7")
    write_7z(root / "SevenPlain.7z", scratch / "stage-7z")
    write_rar4(root / "Rar.cbr")
    write_rar4(root / "RarPlain.rar")
    # No pictures at all: conversion must fail and leave no output.
    with tarfile.open(root / "Empty.cbt", "x", format=tarfile.USTAR_FORMAT) as t:
        info = tarfile.TarInfo("readme.txt")
        info.size = 4
        t.addfile(info, io.BytesIO(b"text"))
    return made


def check_fixtures(root):
    tar = bsdtar()
    source_hash = {name: hashlib.sha256(data).hexdigest() for name, data in page_bytes().items()}
    archives = sorted(p for p in root.iterdir() if p.is_file() and p.name != "Empty.cbt")
    for path in archives:
        names = validate(tar, path, source_hash)
        print(f"  fixture {path.name:16} {path.stat().st_size:6,} B  {len(names)} files  "
              f"pages {' '.join(ORDER)}")
    assert wanted(stream(tar, root / "Empty.cbt")) == []
    return archives


def test(cmd, root, out):
    from test_photo_tool import overview, read_pages   # Needs the converter's own dependencies.
    inputs = check_fixtures(root)
    before = {p: hashlib.sha256(p.read_bytes()).digest() for p in root.iterdir() if p.is_file()}
    subprocess.run([*cmd, "--no-pause", "--out", str(out), *map(str, inputs)], check=True)
    shapes = set()
    for src in inputs:
        pages = read_pages(out / (src.stem + ".dspg"))
        assert len(pages) == len(ORDER), (src.name, len(pages))
        got = [overview(p).getpixel((overview(p).width//2, 96)) for p in pages]
        assert all(near(c, PAGES[n]) for c, n in zip(got, ORDER)), (src.name, got)
        shapes.add(tuple(tuple(layer[:2]) for p in pages for layer in p))
    # Every container gives the same pages as CBZ.
    assert len(shapes) == 1, shapes
    assert not (root.parent / "escape.png").exists() and not (out.parent / "escape.png").exists()
    assert not any(p.name.startswith(".prepare-") for p in out.iterdir())
    run = subprocess.run([*cmd, "--no-pause", "--out", str(out), str(root / "Empty.cbt")],
                         capture_output=True, text=True, encoding="utf-8", errors="replace")
    assert run.returncode != 0 and not (out / "Empty.dspg").exists(), run.stdout + run.stderr
    # Existing outputs are never replaced.
    old = (out / "Rar.dspg").read_bytes()
    assert subprocess.run([*cmd, "--no-pause", "--out", str(out), str(root / "Rar.cbr")],
                          capture_output=True).returncode != 0
    assert (out / "Rar.dspg").read_bytes() == old
    assert before == {p: hashlib.sha256(p.read_bytes()).digest() for p in root.iterdir() if p.is_file()}
    print(f"Comic PASS: {len(inputs)} archives ({', '.join(sorted({p.suffix for p in inputs}))}), "
          "2 pages each in natural order, junk and ../ skipped, empty archive refused, "
          "originals and existing output intact")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", type=Path)
    parser.add_argument("--fixtures", type=Path, help="New or empty folder to keep inputs and outputs")
    parser.add_argument("--fixtures-only", action="store_true",
                        help="Only write and validate the archives; do not run the converter")
    opts = parser.parse_args()
    sys.path.insert(0, str(Path(__file__).parent))
    command = ([str(opts.exe.resolve())] if opts.exe
               else [sys.executable, str(Path(__file__).with_name("prepare_media.py"))])
    with tempfile.TemporaryDirectory() as scratch:
        base = (opts.fixtures or Path(scratch)).resolve()
        base.mkdir(parents=True, exist_ok=True)
        if any(base.iterdir()):
            raise SystemExit(f"{base} is not empty")
        root = base / "inputs"
        root.mkdir()
        made = fixtures(root, Path(scratch))
        print(f"Fixtures in {root} (7z by {made['7z']}, RAR4 Store by the built-in writer)")
        if opts.fixtures_only:
            check_fixtures(root)
            print("Fixtures PASS: every archive streams through bsdtar with p2, p10 in natural order")
        else:
            test(command, root, base / "DSi Media")
