#!/usr/bin/env python3
"""Verify only the project's generated listening/performance files. No writes."""
import argparse
from hashlib import sha256
from pathlib import Path
import re
import zlib


def check(root, local):
    files = passes = size = 0
    for folder, count in (("perf_tests",8), ("listening_tests/flac",10), ("listening_tests/mp3",10)):
        base = local / folder
        manifest = (base / "CRC32.txt").read_bytes()
        if manifest != (root / folder / "CRC32.txt").read_bytes():
            raise ValueError(f"Different fixture list in {folder}")
        items = manifest.decode("ascii").splitlines()
        if len(items) != count or len(set(items)) != count:
            raise ValueError(f"Unexpected file count in {folder}")
        for item in items:
            match = re.fullmatch(r"([0-9a-fA-F]{8})  ([a-zA-Z0-9_-]+\.(?:mp3|flac))",item)
            if not match:
                raise ValueError("Unexpected fixture name")
            crc, name = match.groups()
            path = root / folder / name
            length = (base / name).stat().st_size
            expected = sha256((base / name).read_bytes()).digest()
            if not 0 < length < 32 * 1024 * 1024 or path.stat().st_size != length:
                raise ValueError(f"Size mismatch for {name}")
            for block in (16384, 32768, 65536, 131072):
                digest = sha256()
                checksum = 0
                remaining = length
                with path.open("rb", buffering=0) as f:
                    while remaining:
                        chunk = f.read(min(block, remaining))
                        if len(chunk) != min(block, remaining):
                            raise ValueError(f"Short read of {name} in {block} byte passes")
                        remaining -= len(chunk)
                        digest.update(chunk)
                        checksum = zlib.crc32(chunk, checksum)
                if digest.digest() != expected or checksum != int(crc, 16):
                    raise ValueError(f"Readback mismatch for {name}, block {block}")
                passes += 1
            files += 1
            size += length
        print(f"{folder}  {len(items)} files OK")
    print(f"Host file reads only  {files} files, {size} bytes, {passes} CRC32 + SHA-256 matches")
    print("OS caches may be active. DSi/DLDI timing and hardware are untested.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path, help="Explicit SD root or local staging directory")
    p.add_argument("--reference", type=Path, default=Path(__file__).resolve().parents[1] / "artifacts")
    args = p.parse_args()
    check(args.root.resolve(strict=True), args.reference.resolve(strict=True))
