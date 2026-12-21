"""Bundle the very same DPAKs and four ADPCM cues per skin for the desktop."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import struct
import sys
import wave
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "player/tools"))
import chimes


def sleeve(pack):
    """Copy the original art_note sprite into a tiny one-entry DPAK for the rack."""
    for i in range(struct.unpack_from("<I", pack, 4)[0]):
        entry = pack[8 + i * 40:48 + i * 40]
        name, _, _, w, h, alpha, pos = struct.unpack("<24sHHHHB3xI", entry)
        if name.rstrip(b"\0") == b"art_note" and w == h == 96 and not alpha:
            return b"DPAK" + struct.pack("<I", 1) + entry[:36] + struct.pack("<I", 48) + pack[pos:pos+2*w*h]
    raise ValueError("missing opaque art_note sprite")


def icon(pack):
    # Use the actual 96 px Crystal record sleeve as a Windows icon.
    for entry in range(struct.unpack_from("<I", pack, 4)[0]):
        name, _, _, w, h, alpha, pos = struct.unpack_from("<24sHHHHB3xI", pack, 8+40*entry)
        if name.rstrip(b"\0") != b"art_note":
            continue
        assert w == h == 96 and not alpha
        bits = bytearray()
        for y in reversed(range(h)):
            for color in struct.unpack_from("<96H", pack, pos+2*w*y):
                bits.extend(((color >> 10 & 31)*255//31, (color >> 5 & 31)*255//31, (color & 31)*255//31, 255))
        dib = struct.pack("<IIIHHIIIIII", 40, w, h*2, 1, 32, 0, len(bits), 0, 0, 0, 0)
        dib += bits + bytes(w*h//8)
        return struct.pack("<HHHBBBBHHII", 0, 1, 1, w, h, 0, 0, 1, 32, len(dib), 22) + dib
    raise ValueError("missing Crystal cover")


def generate(out, music):
    names = (ROOT / "player/tools/themes.txt").read_text("ascii").splitlines()
    profiles = chimes.bank()
    hashes = {k:v for v,k in (s.split("  ", 1) for s in (music/"player-files.sha256").read_text().splitlines())}
    assert len(names) == len(set(names)) > 0 and set(names) == set(profiles)
    out.mkdir(exist_ok=True, parents=True)
    with ZipFile(out/"packs.zip", "w") as archive:
        def add(name, data):
            entry = ZipInfo(name)
            entry.create_system = 3
            archive.writestr(entry, data, compress_type=ZIP_DEFLATED)
        add("index", "\n".join(names).encode("ascii"))
        for name in names:
            for suffix in ("ini", "pak"):
                key = f"themes/{name}/theme.{suffix}"
                data = (music/key).read_bytes()
                if sha256(data).hexdigest() != hashes[key]:
                    raise ValueError(f"theme source mismatch: {key}")
                add(name+"."+suffix, data)
                if suffix == "pak":
                    cover = sleeve(data)
                    add(name+".sleeve", cover)
                    if name == "crystal":
                        (out/"cover.ico").write_bytes(icon(cover))
            for event, raw in profiles[name].items():
                pcm = chimes.decode(raw)
                buffer = BytesIO()
                with wave.open(buffer, "wb") as wav:
                    wav.setparams((1, 2, round(chimes.RATE), 0, "NONE", ""))
                    wav.writeframes(struct.pack(f"<{len(pcm)}h", *(int(x*.34) for x in pcm)))
                add(f"{name}.{event}.wav", buffer.getvalue())
    print(f"{len(names)} original packs and {sum(map(len, profiles.values()))} UI sounds", sha256((out/"packs.zip").read_bytes()).hexdigest())


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("out", type=Path)
    ap.add_argument("--music", type=Path, default=ROOT/"artifacts/music")
    args = ap.parse_args()
    generate(args.out, args.music)
