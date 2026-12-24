"""AAC (LC, HE, HE v2), and AAC, ALAC and Opus in MP4 and CAF files, against ffmpeg."""
import os
import struct
import subprocess
from functools import partial
from pathlib import Path

import numpy as np

from common import WORK, check, decode, ff, fuzz, info, noise, reference, source, stress

ENCODER = os.environ.get("AACENC", "")         # fdk-aac's aac-enc, for HE-AAC
HALF = 0.707            # The weight in mix.h
MIX = {3: ([1, 0, HALF], [0, 1, HALF]), 6: ([1, 0, HALF, 0, HALF, 0], [0, 1, HALF, 0, 0, HALF])}


def stereo(ref):
    """Our mix of ffmpeg's FL FR FC LFE SL SR, which cannot clip."""
    if ref.shape[1] < 3:
        return ref
    gain = np.array(MIX[ref.shape[1]])
    return np.round(ref.astype("f8") @ (gain / gain.sum(1).max()).T).astype("i4")


def compare(path, ceiling, seek=2e-6, rounds=24, ref=None, frames=None, head=6000):
    ref = stereo(reference(path)) if ref is None else ref
    pcm, fields = decode(path)
    check(int(fields["frames"]) == len(pcm) or path.suffix == ".aac", f"frames {fields['frames']} but {len(pcm)}")
    check(len(pcm) == (len(ref) if frames is None else frames), f"length {len(pcm)}, expected {len(ref) if frames is None else frames}")
    level = noise(pcm, ref)
    check(level < ceiling, f"error {level:.1f} dBFS")
    probe = info(path, "probe")
    check(all(probe[k] == fields[k] for k in ("codec", "frames", "rate", "channels")), f"probe {probe} open {fields}")
    if seek is not None:
        moved = stress(path, 4)
        check(moved["worst"] <= seek and moved["moved"] == 0, f"seek {moved}")
    fuzz(path, rounds, head)
    return f"{fields['codec']} {fields['rate']} Hz {fields['kbps']}k error {level:.1f} dBFS"


def lc(suffix, bitrate, rate=44100, channels=2, extra=()):
    path = WORK / f"lc_{bitrate}_{rate}_{channels}{''.join(extra).replace('-', '_')}.{suffix}"
    ff("-i", source(rate, 6, channels), "-c:a", "aac", "-b:a", f"{bitrate}k", "-aac_pns", 0, *extra, path)
    # ffmpeg does not remove what the encoder added at the end.
    return compare(path, -122, frames=6 * rate if suffix == "m4a" else None)


def surround():
    path = WORK / "lc_surround.m4a"
    ff("-i", source(48000, 5, 2), "-filter_complex",
       "[0]asplit=3[a][b][c];[b]areverse,volume=0.7[r];[c]lowpass=f=900,volume=0.8[s];[a][r][s]amerge=inputs=3,"
       "aformat=channel_layouts=5.1", "-c:a", "aac", "-b:a", "384k", "-aac_pns", 0, path)
    return compare(path, -122, frames=5 * 48000)


def noisy():
    """Perceptual noise is ours, not ffmpeg's, but as strong. It must not depend on seeks."""
    path = WORK / "pns.m4a"
    ff("-f", "lavfi", "-i", "anoisesrc=d=6:c=white:a=0.3:seed=5:r=44100", "-ac", 1, "-c:a", "aac", "-b:a", "24k", "-aac_pns", 1, path)
    ref = reference(path)
    pcm, _ = decode(path)
    a, b = (np.sqrt(np.mean((v[:, 0] / 2.0 ** 31) ** 2)) for v in (pcm, ref))
    check(abs(20 * np.log10(a / b)) < 0.3, f"level {a} {b}")
    moved = stress(path, 4)
    check(moved["worst"] < 2e-6, f"seek {moved}")
    return f"level within {abs(20 * np.log10(a / b)):.2f} dB"


def he(kind, bitrate, rate=44100, suffix="aac"):
    if not Path(ENCODER).is_file():
        return "skipped, set AACENC to fdk-aac's aac-enc"
    wav = WORK / f"he_{rate}.wav"
    if not wav.exists():
        part = wav.with_suffix(f".{os.getpid()}.wav")
        ff("-i", source(rate, 8), "-c:a", "pcm_s16le", part)
        part.replace(wav)
    adts = WORK / f"he{kind}_{bitrate}_{rate}.aac"
    subprocess.run([ENCODER, "-r", str(bitrate * 1000), "-t", str(kind), str(wav), str(adts)], check=True, capture_output=True)
    path = adts
    if suffix != "aac":
        path = adts.with_suffix(".m4a")
        ff("-i", adts, "-c", "copy", path)
    ref = reference(path)
    pcm, fields = decode(path)
    check(fields["codec"] == ("HE-AAC2" if kind == 29 else "HE-AAC") and int(fields["rate"]) == rate, str(fields))
    n = min(len(pcm), len(ref))
    check(abs(len(pcm) - len(ref)) <= 2048, f"length {len(pcm)} {len(ref)}")
    level = noise(pcm[:n], ref[:n])
    check(level < -100, f"error {level:.1f} dBFS")
    stress(path, 4)
    fuzz(path, 24, 6000)
    return f"{fields['codec']} {rate} Hz {fields['kbps']}k error {level:.1f} dBFS"


# --- Files made here, in every layout the format allows ---------------------------------------

def box(kind, *parts):
    body = b"".join(parts)
    return struct.pack(">I", len(body) + 8) + kind.encode("latin-1") + body


def full(kind, *parts, version=0, flags=0):
    return box(kind, struct.pack(">I", version << 24 | flags), *parts)


def words(*values):
    return struct.pack(f">{len(values)}I", *values)


def adts_packets(path):
    data, at, out = path.read_bytes(), 0, []
    while at + 7 <= len(data):
        n = (data[at + 3] & 3) << 11 | data[at + 4] << 3 | data[at + 5] >> 5
        out.append(data[at + (7 if data[at + 1] & 1 else 9):at + n])
        at += n
    rate, channels = data[2] >> 2 & 15, (data[2] & 1) << 2 | data[3] >> 6
    return out, struct.pack(">H", 2 << 11 | rate << 7 | channels << 3)


def esds(setup):
    def desc(tag, body):
        return bytes([tag, 0x80, 0x80, 0x80, len(body)]) + body
    return full("esds", desc(3, b"\0\1\0" + desc(4, b"\x40\x15" + bytes(11) + desc(5, setup)) + desc(6, b"\2")))


def data(kind, value, kind_code=1):
    return box(kind, box("data", words(kind_code, 0), value))


def make(name, packets, setup, *, groups, wide=False, last=False, small=False, edits=b"", extra=b"", scale=44100, quick=False, delta=1024):
    """groups(n): sizes of the chunks of n packets."""
    chunks = groups(len(packets))
    entry = box("mp4a", bytes(6) + struct.pack(">H", 1), struct.pack(">HHI", 1 if quick else 0, 0, 0),
                struct.pack(">HHHHI", 2, 16, 0, 0, 44100 << 16),
                (words(1024, 0, 0, 2) + box("wave", box("frma", b"mp4a"), esds(setup), bytes(8))) if quick else esds(setup))
    runs, first = [], 1
    for i, n in enumerate(chunks):
        if not i or n != chunks[i - 1]:
            runs.append((i + 1, n, 1))
    sizes = [len(p) for p in packets]
    table = (full("stz2", words(16, len(sizes)), struct.pack(f">{len(sizes)}H", *sizes)) if small else
             full("stsz", words(0, len(sizes), *sizes)))
    ftyp = box("ftyp", b"M4A \0\0\2\0M4A mp42isom")

    def movie(base):
        places, at, k = [], base, 0
        for n in chunks:
            places.append(at)
            at += sum(sizes[k:k + n]) + 5          # A gap between the chunks
            k += n
        offsets = (full("co64", words(len(places)), struct.pack(f">{len(places)}Q", *places)) if wide else
                   full("stco", words(len(places), *places)))
        stbl = box("stbl", full("stsd", words(1), entry), full("stts", words(1, len(sizes), delta)),
                   full("stsc", words(len(runs), *sum(runs, ()))), table, offsets)
        time = words(0, 0, scale, len(sizes) * delta)
        minf = box("minf", full("smhd", bytes(4)), stbl)
        trak = box("trak", full("tkhd", words(0, 0, 1, 0, 0), bytes(60), flags=7), edits,
                   box("mdia", full("mdhd", time, bytes(4)), full("hdlr", bytes(4), b"soun", bytes(13)), minf))
        return box("moov", full("mvhd", words(0, 0, 600, len(sizes) * delta * 600 // scale), bytes(80)), trak, extra)
    body, k = b"", 0
    for n in chunks:
        body += b"".join(packets[k:k + n]) + b"\xff" * 5
        k += n
    mdat = struct.pack(">I4sQ", 1, b"mdat", len(body) + 16) + body
    if last:
        out = ftyp + box("free", bytes(100)) + mdat + movie(len(ftyp) + 108 + 16)
    else:
        size = len(movie(0))
        out = ftyp + movie(len(ftyp) + size + 16) + mdat
    path = WORK / f"{name}.m4a"
    path.write_bytes(out)
    return path


def layouts():
    adts = WORK / "layout.aac"
    ff("-i", source(44100, 8), "-c:a", "aac", "-b:a", "128k", "-aac_pns", 0, adts)
    packets, setup = adts_packets(adts)
    whole, _ = decode(adts)
    even = lambda n: [min(17, n - i) for i in range(0, n, 17)]
    odd = lambda n: [3, 1] * (n // 4) + [1] * (n % 4)
    text = lambda *v: b"".join(v)
    cover = b"\xff\xd8\xff\xe0" + bytes(range(256)) * 40
    tags = box("udta", full("meta", full("hdlr", bytes(4), b"mdirappl", bytes(9)), box("ilst", text(
        data("\xa9nam", "제목 하나".encode()), data("\xa9ART", b"Artist"), data("\xa9alb", b"Album"),
        data("gnre", b"\0\x12", 0), data("trkn", b"\0\0\0\7\0\x0b\0\0", 0), data("disk", b"\0\0\0\2\0\2", 0), data("covr", cover, 13),
        box("----", full("mean", b"com.apple.iTunes"), full("name", b"iTunSMPB"),
            box("data", words(1, 0), b" 00000000 00000840 000001C5 000000000005567B 00000000 00000000")),
        box("----", full("mean", b"com.apple.iTunes"), full("name", b"replaygain_track_gain"), box("data", words(1, 0), b"-6.50 dB"))))))
    edit = lambda start, length: box("edts", full("elst", words(2, 300, 0xffffffff, 0x10000, length, start, 0x10000)))
    edit64 = lambda start, length: box("edts", full("elst", words(1), struct.pack(">QQI", length, start, 0x10000), version=1))
    kinds = {
        "even": dict(groups=even), "odd": dict(groups=odd, last=True), "single": dict(groups=lambda n: [n], wide=True),
        "each": dict(groups=lambda n: [1] * n, small=True), "tags": dict(groups=even, extra=tags),
        "edit": dict(groups=even, edits=edit(2112, 1800)), "edit64": dict(groups=odd, edits=edit64(1024, 0), quick=True),
    }
    for name, options in kinds.items():
        path = make(f"layout_{name}", packets, setup, **options)
        pcm, fields = decode(path)
        start, end = {"tags": (0x840, 0x840 + 0x5567b), "edit": (2112, 2112 + 3 * 44100), "edit64": (1024, None)}.get(name, (0, None))
        want = whole[start:end]
        check(len(pcm) == len(want) and int(fields["frames"]) == len(want), f"{name}: length {len(pcm)}, expected {len(want)}, {fields}")
        check((pcm == want).all(), f"{name}: samples differ")
        moved = stress(path, 3)
        check(moved["worst"] == 0 and moved["moved"] == 0, f"{name}: seek {moved}")
        if name == "tags":
            check(fields["title"] == "제목 하나" and fields["artist"] == "Artist" and fields["album"] == "Album" and
                  fields.get("track") == "7", f"tags {fields}")
            at, size = map(int, fields["art"].split(","))
            check(path.read_bytes()[at:at + size] == cover, "cover")
        fuzz(path, 60, 5000)
    return f"{len(kinds)} layouts"


def caf():
    adts = WORK / "caf.aac"
    ff("-i", source(48000, 5), "-c:a", "aac", "-b:a", "96k", "-aac_pns", 0, adts)
    packets, setup = adts_packets(adts)
    chunk = lambda kind, body: kind + struct.pack(">Q", len(body)) + body
    varint = lambda n: bytes([n >> 7 | 128, n & 127]) if n > 127 else bytes([n])
    path = WORK / "made.caf"
    path.write_bytes(b"caff\0\1\0\0" + chunk(b"desc", struct.pack(">d4sIIIII", 48000, b"aac ", 2, 0, 1024, 2, 0)) +
                     chunk(b"kuki", esds(setup)[12:]) + chunk(b"info", b"\0\0\0\2title\0Song\0artist\0Someone\0") +
                     chunk(b"pakt", struct.pack(">QQII", len(packets), 5 * 48000, 1024, 0) + b"".join(varint(len(p)) for p in packets)) +
                     chunk(b"data", bytes(4) + b"".join(packets)))
    whole, _ = decode(adts)
    pcm, fields = decode(path)
    check((pcm == whole[1024:1024 + 5 * 48000]).all() and fields["title"] == "Song", str(fields))
    fuzz(path, 60, 3000)
    return f"{fields['codec']} {fields['kbps']}k"


def container(name, codec, suffix, *options, ceiling=-122, seconds=7, rate=44100, frames=None, seek=2e-6):
    path = WORK / f"in_{name}.{suffix}"
    ff("-i", source(rate, seconds), "-c:a", *codec, *options, path)
    return compare(path, ceiling, seek=seek, frames=frames, head=20000)


def exact(name, codec, bits, *options, suffix="m4a"):
    path = WORK / f"in_{name}.{suffix}"
    ff("-i", source(44100, 6), "-c:a", *codec, *options, path)
    return compare(path, -199, seek=0)


def gapless():
    """Encoder delay and padding are gone: the same samples as before, at the same place."""
    wav = source(44100, 5)
    path = WORK / "gapless.m4a"
    ff("-i", wav, "-c:a", "aac", "-b:a", "320k", path)
    pcm, fields = decode(path)
    ref = reference(wav)
    check(len(pcm) == len(ref), f"length {len(pcm)}, source {len(ref)}")
    a, b = pcm[:, 0].astype("f8"), ref[:, 0].astype("f8")
    c = np.fft.irfft(np.fft.rfft(a, 2 * len(a)) * np.conj(np.fft.rfft(b, 2 * len(a))))
    check(int(np.argmax(c)) == 0, f"shifted by {int(np.argmax(c))}")
    return f"{len(pcm)} frames in place"


def cases():
    aac = ("aac", "-b:a", "128k", "-aac_pns", 0)
    frag = lambda *f: ("-movflags", "+".join(f), "-frag_duration", 700000)
    out = [(f"aac {b}k {r} Hz {c} ch", partial(lc, "aac", b, r, c)) for b, r, c in
           ((256, 44100, 2), (96, 48000, 2), (64, 32000, 1), (48, 22050, 2), (24, 8000, 1), (320, 96000, 2))]
    out += [("aac surround", surround), ("aac noise", noisy), ("aac gapless", gapless), ("mp4 layouts", layouts)]
    for kind, bitrate, rate, suffix in ((5, 64, 44100, "aac"), (5, 48, 48000, "m4a"), (5, 24, 24000, "aac"), (29, 32, 44100, "aac"),
                                        (29, 24, 48000, "m4a")):
        out.append((f"he-aac {'v2 ' if kind == 29 else ''}{bitrate}k {rate} {suffix}", partial(he, kind, bitrate, rate, suffix)))
    out += [
        ("m4a aac", partial(lc, "m4a", 192)), ("m4a faststart", partial(lc, "m4a", 160, 48000, 2, ("-movflags", "faststart"))),
        ("m4a fragments", partial(container, "frag", aac, "m4a", *frag("empty_moov", "frag_custom"), frames=7 * 44100 + 1024)),
        ("m4a dash", partial(container, "dash", aac, "m4a", *frag("dash", "frag_custom"), frames=7 * 44100 + 1024)),
        ("m4a moof base", partial(container, "base", aac, "m4a", *frag("empty_moov", "default_base_moof"), frames=7 * 44100 + 1024)),
        ("m4a alac 16", partial(exact, "alac16", ("alac",), 16, "-sample_fmt", "s16p")),
        ("m4a alac 24", partial(exact, "alac24", ("alac",), 24, "-sample_fmt", "s32p")),
        ("mov alac", partial(exact, "alacmov", ("alac",), 16, "-sample_fmt", "s16p", "-f", "mov")),
        ("caf alac", partial(exact, "alaccaf", ("alac",), 16, "-sample_fmt", "s16p", suffix="caf")),
        ("caf aac", caf),
        ("m4a opus", partial(container, "opus", ("libopus", "-b:a", "128k"), "m4a", "-f", "mp4", ceiling=-85, rate=48000, seek=0.02, frames=7 * 48000)),
    ]
    return out
