"""Pack DSi artwork (RGB555, no resizing) into the DS VRAM layout."""
import struct
import sys
from pathlib import Path

BUILTIN = ["lagoon", "classicamp", "tape", "luna"]


def compress(raw):
    # Opaque RGB555 words are literals. The other words encode a previous
    # run. Halfword reads/writes work directly on LCD VRAM on the ARM9.
    words = struct.unpack("<%dH" % (len(raw)//2), raw)
    found = {}
    result = []
    i = 0
    while i < len(words):
        pair = words[i:i+3]
        at = found.get(pair)
        n = 1
        if at is not None and i-at <= 1024:
            n = 3
            while n < 65535 and i+n < len(words) and words[i+n] == words[at+n]:
                n += 1
            result.append(((min(n,34)-3) << 10) | (i-at-1))
            if n >= 34:
                result.append(n)
        else:
            result.append(words[i] | 0x8000)
        for j in range(i, i+n):
            found[words[j:j+3]] = j
        i += n
    return struct.pack("<%dH" % len(result), *result)


def skin(folder):
    cfg = dict(line.split("=", 1) for line in (folder/"theme.ini").read_text("utf8").splitlines() if "=" in line)
    def color(key, fallback):
        v = int(cfg.get(key) or fallback, 16)
        return 0x8000 | (v >> 19 & 31) | (v >> 6 & 992) | ((v & 248) << 7)
    colors = [color(k, fallback) for k, fallback in [
        ("button","cccccc"), ("panel","ffffff"), ("sub","445566"), ("text","112233"),
        ("panel","ffffff"), ("line","bfcdef"), ("hilite","1954a5"), ("scroll","1954a5"),
        ("bg","ffffff"), ("line","aaaaaa"), ("sub","445566"), ("bar_text","ffffff"),
        ("scope_bar",cfg["hilite"]), ("scope_peak",cfg["sub"])]]
    data = (folder/"theme.pak").read_bytes()
    assert data[:4] == b"DPAK"
    images = {}
    for i in range(struct.unpack_from("<I", data, 4)[0]):
        name, x, y, w, h, a, offset = struct.unpack_from("<24s4HB3xI", data, 8+40*i)
        images[name.rstrip(b"\0")] = data[offset:offset+2*w*h]
    parts = [images[k] for k in (b"top_now", b"art_note", b"top_lyrics")]
    assert list(map(len, parts)) == [98304,18432,98304]
    return (struct.pack("<4s32s14H", b"DSK1", cfg["name"].encode()[:31], *colors)
            + b"".join(map(compress,parts)))


if __name__ == "__main__":
    source, dest = map(Path, sys.argv[1:])
    dest.mkdir(parents=True, exist_ok=True)
    for folder in sorted(source.iterdir()):
        if (folder/"theme.pak").is_file():
            data = skin(folder)
            print(folder.name, len(data))
            (dest/(folder.name+".dsk")).write_bytes(data)
