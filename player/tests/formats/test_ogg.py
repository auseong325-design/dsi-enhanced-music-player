"""Ogg Vorbis, Opus and FLAC against ffmpeg's float decoders."""
import base64
import struct
from functools import partial

import numpy as np

from common import DECODE, SAMPLES, SAN, WORK, check, decode, ff, fuzz, info, noise, reference, snr, source, stress


def pages(data):
    at = 0
    while at < len(data):
        n = data[at + 26]
        size = 27 + n + sum(data[at + 27:at + 27 + n])
        yield bytearray(data[at:at + size])
        at += size


def crc(page):
    page[22:26] = bytes(4)
    v = 0
    for b in page:
        v ^= b << 24
        for _ in range(8):
            v = (v << 1 ^ (0x04c11db7 if v >> 31 else 0)) & 0xffffffff
    page[22:26] = struct.pack("<I", v)
    return page


def compare(path, ceiling, jump=2e-6, channels=2, rounds=40, ref=None, trim=0):
    ref = reference(path) if ref is None else ref
    pcm, fields = decode(path)
    check(pcm.shape[1] == channels, str(fields))
    check(int(fields["frames"]) == len(pcm), f"frames {fields['frames']} but {len(pcm)}")
    check(abs(len(ref) - len(pcm)) <= trim, f"length {len(pcm)}, expected {len(ref)}")
    level = noise(pcm, ref)
    check(level < ceiling, f"error {level:.1f} dBFS")
    probe = info(path, "probe")
    check(abs(int(probe["frames"]) - len(pcm)) <= 4096 and probe["codec"] == fields["codec"], f"probe {probe}")
    seek = stress(path, 5)
    check(seek["worst"] <= jump and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, rounds, 6000)
    return f"{fields['codec']} {fields['rate']} Hz {fields['kbps']}k error {level:.1f} dBFS"


def vorbis(quality, rate=44100, channels=2, seconds=12):
    path = WORK / f"v_{quality}_{rate}_{channels}.ogg"
    ff("-i", source(rate, seconds, channels), "-c:a", "libvorbis", "-q:a", quality, path)
    return compare(path, -112, channels=channels)


def other_encoder():
    """ffmpeg's own Vorbis encoder writes other codebooks and residue type 2 only."""
    path = WORK / "native.ogg"
    ff("-i", source(48000, 6), "-c:a", "vorbis", "-strict", -2, "-b:a", "160k", path)
    # ffmpeg decodes the right channel of this file differently from libvorbis.
    return compare(path, -90, ref=reference(path, before=("-c:a", "libvorbis")))


def surround():
    path = WORK / "six.ogg"
    ff("-i", source(48000, 6), "-af", "pan=5.1|FL=FL|FR=FR|FC=0.5*FL|LFE=0.2*FL|BL=0.4*FR|BR=0.4*FL", "-c:a",
       "libvorbis", "-q:a", 4, path)
    ref = reference(path).astype("f8") / 2 ** 31
    k = 1 / (1 + 2 * 0.707)
    mix = np.stack([ref[:, 0] + 0.707 * (ref[:, 2] + ref[:, 4]), ref[:, 1] + 0.707 * (ref[:, 2] + ref[:, 5])], 1) * k
    return compare(path, -108, ref=(mix * 2 ** 31).clip(-2 ** 31, 2 ** 31 - 1), rounds=16)


def opus(kbps, channels=2, frame=20, extra=()):
    path = WORK / f"o_{kbps}_{channels}_{frame}.opus"
    ff("-i", source(48000, 12, channels), "-c:a", "libopus", "-b:a", f"{kbps}k", "-frame_duration", frame, *extra, path)
    # The SILK resampler is part of the decoder, so compare with libopus itself.
    ref = reference(path, before=("-c:a", "libopus"))
    return compare(path, -80, jump=1e-2, channels=channels, ref=ref)


def flac(bits, rate=44100, channels=2, level=5):
    path = WORK / f"f_{bits}_{rate}.oga"
    ff("-i", source(rate, 12, channels), "-c:a", "flac", "-compression_level", level, "-sample_fmt",
       "s16" if bits == 16 else "s32", path)
    ref = reference(path)
    pcm, fields = decode(path)
    check(np.array_equal(pcm, ref) and int(fields["frames"]) == len(ref), f"differs {len(pcm)} {len(ref)}")
    seek = stress(path, 6)
    check(seek["worst"] == 0 and seek["moved"] == 0, f"seek {seek}")
    fuzz(path, 40, 6000)
    return f"FLAC {fields['bits']} bit"


def chain():
    """Three streams in a row, with other serial numbers and another setup header."""
    parts = []
    for i, q in enumerate((2, 6, 3)):
        path = WORK / f"part{i}.ogg"
        ff("-ss", i, "-i", source(44100, 12), "-t", 2 + i, "-c:a", "libvorbis", "-q:a", q, "-serial_offset", 100 * i + 7, path)
        parts.append(path)
    path = WORK / "chain.ogg"
    path.write_bytes(b"".join(p.read_bytes() for p in parts))
    alone = np.concatenate([decode(p)[0] for p in parts])
    pcm, fields = decode(path)
    check(len(pcm) == len(alone) and int(fields["frames"]) == len(pcm), f"{len(pcm)} {len(alone)} {fields}")
    check(np.abs(pcm.astype("i8") - alone).max() <= 256, "differs from the parts")
    seek = stress(path, 9)
    check(seek["worst"] <= 2e-6, f"seek {seek}")
    fuzz(path, 24, len(path.read_bytes()))
    return "3 links"


def offset():
    """A stream cut from a longer one starts at a late position."""
    path, late = WORK / "plain.ogg", WORK / "late.ogg"
    ff("-i", source(44100, 6), "-c:a", "libvorbis", "-q:a", 5, path)
    out = bytearray()
    for p in pages(path.read_bytes()):
        granule = struct.unpack_from("<q", p, 6)[0]
        if granule > 0:
            struct.pack_into("<q", p, 6, granule + 1000000)
        out += crc(p)
    late.write_bytes(out)
    a, b = decode(path)[0], decode(late)[0]
    check(np.array_equal(a, b), f"{len(a)} {len(b)}")
    check(stress(late, 5)["moved"] == 0, "seek")
    # A missing page costs its own samples only.
    keep = list(pages(path.read_bytes()))
    lost = WORK / "lost.ogg"
    lost.write_bytes(b"".join(keep[:5] + keep[6:]))
    c, fields = decode(lost)
    check(len(c) > len(a) * 0.7 and np.abs(c[-9000:].astype("i8") - a[-9000:]).max() <= 256, f"tail after a lost page {len(c)}")


def tags():
    image = WORK / "cover.png"
    ff("-f", "lavfi", "-i", "testsrc2=s=300x300:d=1", "-frames:v", 1, image)
    data = image.read_bytes()
    block = struct.pack(">II", 3, 9) + b"image/png" + struct.pack(">IIIIII", 0, 300, 300, 24, 0, len(data)) + data
    meta = WORK / "meta.txt"
    meta.write_text(";FFMETADATA1\ntitle=제목 하나\nartist=가수\nalbum=Album\ntrack=7\nREPLAYGAIN_TRACK_GAIN=-6.50 dB\n"
                    "METADATA_BLOCK_PICTURE=" + base64.b64encode(block).decode().replace("=", "\\=") + "\n", encoding="utf8")
    for name, codec in (("tags.ogg", "libvorbis"), ("tags.opus", "libopus"), ("tags.oga", "flac")):
        path = WORK / name
        ff("-i", source(48000, 6), "-i", meta, "-map_metadata", 1, "-c:a", codec, path)
        for mode in ("info", "probe"):
            f = info(path, mode)
            check((f["title"], f["artist"], f["album"], f["track"]) == ("제목 하나", "가수", "Album", "7"), f"{name} {f}")
            check(int(f["art"].split(",")[1]) > len(data), f"{name} art {f['art']}")
            check(f["rg"].split(",")[1] == "-650", f"{name} {f['rg']}")
    path = WORK / "r128.opus"
    ff("-i", source(48000, 6), "-c:a", "libopus", "-metadata", "R128_TRACK_GAIN=-1280", path)
    check(info(path)["rg"].split(",")[:2] == ["1", "0"], info(path)["rg"])


def real():
    files = sorted((SAMPLES / "ogg").glob("*.og*")) + sorted((SAMPLES / "ogg").glob("*.opus"))
    if not files:
        return "skipped, no real files"
    for path in files:
        pcm, fields = decode(path)
        ref = reference(path)
        n = min(len(pcm), len(ref))
        check(abs(len(pcm) - len(ref)) <= 4096 and snr(pcm[:n], ref[:n]) > 60, f"{path.name} {len(pcm)} {len(ref)}")
    return f"{len(files)} files"


def covers():
    """Pictures of many pages, as base64 in a comment and as a packet of Ogg FLAC."""
    wav, native, out = source(44100, 3), WORK / "cover.flac", []
    for name, options in ("jpg", ("-q:v", 2, "-pix_fmt", "yuvj420p")), ("png", ("-pix_fmt", "rgb24")):
        image = WORK / f"picture.{name}"
        ff("-f", "lavfi", "-i", "testsrc2=s=400x300,noise=alls=40:all_seed=7", "-frames:v", 1, "-update", 1, *options, image)
        ff("-i", wav, "-i", image, "-map", 0, "-map", 1, "-c:v", "copy", "-c:a", "flac", "-disposition:v", "attached_pic", native)
        raw = WORK / f"cover_{name}.raw"
        info(native, "art", extra=[raw])
        want = raw.read_bytes()
        data, mime = image.read_bytes(), f"image/{'jpeg' if name == 'jpg' else name}".encode()
        block = struct.pack(">II", 3, len(mime)) + mime + struct.pack(">I", 5) + b"front" + struct.pack(">5I", 400, 300, 24, 0, len(data)) + data
        meta = WORK / "cover.txt"
        text = base64.b64encode(block).decode().replace("=", "\\=")
        meta.write_text(f";FFMETADATA1\ntitle=With a cover\nMETADATA_BLOCK_PICTURE={text}\n")
        songs = [WORK / f"cover_{name}.ogg", WORK / f"cover_{name}.oga"]
        ff("-i", wav, "-i", meta, "-map_metadata", 1, "-c:a", "libvorbis", songs[0])
        plain = WORK / "plain.oga"
        ff("-i", wav, "-c:a", "flac", plain)
        page = list(pages(plain.read_bytes()))
        packet = bytes([6]) + struct.pack(">I", len(block))[1:] + block
        laces = [255] * (len(packet) // 255) + [len(packet) % 255]
        extra, at = [], 0
        for i in range(0, len(laces), 255):
            part = laces[i:i + 255]
            head = b"OggS\0" + bytes([1 if i else 0]) + (bytes(8) if i + 255 >= len(laces) else b"\xff" * 8) + page[0][14:18] + bytes(8)
            extra.append(bytearray(head + bytes([len(part)]) + bytes(part) + packet[at:at + sum(part)]))
            at += sum(part)
        page[1:1] = extra
        for i, one in enumerate(page): one[18:22] = struct.pack("<I", i)
        songs[1].write_bytes(b"".join(bytes(crc(one)) for one in page))
        for song in songs:
            check(len(list(pages(song.read_bytes()))) > 4, "too few pages for this test")
            for tool in (DECODE, SAN):
                info(song, "art", tool, [raw])
                check(raw.read_bytes() == want, f"{song.name} differs")
            fuzz(song, 20, 4000)
        out.append(f"{name} {len(data) >> 10}k")
    return ", ".join(out)


def cases():
    out = [(f"Vorbis q{q} {r} {c} ch", partial(vorbis, q, r, c)) for q, r, c in
           [(-1, 44100, 2), (2, 44100, 2), (5, 44100, 2), (10, 44100, 2), (5, 48000, 1), (4, 96000, 2), (3, 22050, 2),
            (3, 8000, 1), (6, 32000, 2)]]
    out += [("Vorbis native encoder", other_encoder), ("Vorbis 5.1", surround), ("chain", chain), ("offset", offset)]
    out += [(f"Opus {k}k {c} ch {f} ms", partial(opus, k, c, f)) for k, c, f in
            [(160, 2, 20), (64, 2, 20), (24, 1, 60), (12, 1, 20), (96, 2, 2.5), (48, 2, 40), (32, 2, 20)]]
    out += [("Ogg FLAC 16", partial(flac, 16)), ("Ogg FLAC 24/96", partial(flac, 24, 96000))]
    return out + [("covers", covers), ("tags", tags), ("real files", real)]
