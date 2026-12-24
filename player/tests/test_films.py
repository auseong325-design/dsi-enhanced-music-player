#!/usr/bin/env python3
"""Films with our MPEG-4 Part 2, H.263 and DivX 3 decoder against ffmpeg.

usage: test_films.py BUILD [name part ...]    or    test_films.py BUILD -f film ...

Makes short clips in every container, plays them with test_films (movie.c on a
simulated sound clock) and compares each picture that reached the screen with
the picture ffmpeg decodes for that moment, after the same scaling to RGB555.
"""
import concurrent.futures
import os
import re
import struct
import subprocess
import sys

import numpy as np

TONE = ["-f", "lavfi", "-i", "aevalsrc=0.3*sin(2*PI*(200+90*t)*t):s=%d:d=%g"]
MP3 = ["-c:a", "libmp3lame", "-b:a", "64k", "-ac", "2"]
AAC = ["-c:a", "aac", "-b:a", "64k", "-ac", "2"]
Q = ["-c:v", "mpeg4", "-q:v", "4", "-g", "24"]
B = ["-bf", "2"]
# name, size, rate, sound rate, seconds, options, wanted words in the report
CLIPS = [
    ("sp.avi", "320x240", 25, 44100, 5, Q + ["-vtag", "XVID"] + MP3, "m4v mp3"),
    ("asp.avi", "320x240", 25, 48000, 5, Q + B + ["-flags", "+mv4+qpel", "-vtag", "DX50"] + MP3, "m4v mp3"),
    ("packed.avi", "256x192", "24000/1001", 44100, 6, Q + B + ["-vtag", "DIVX", "-bsf:v", "PACK"] + MP3, "m4v mp3"),
    ("fmp4_pcm.avi", "176x144", 15, 22050, 6, Q + B + ["-c:a", "pcm_s16le"], "m4v sound"),
    ("noindex.avi", "176x144", 25, 32000, 12, Q + ["-g", "100", "-vtag", "XVID"] + MP3, "m4v mp3"),
    ("longgop.avi", "176x144", 25, 32000, 30, Q + B + ["-g", "250", "-vtag", "XVID"] + MP3, "m4v mp3"),
    ("onekey.avi", "128x96", 25, 0, 30, Q + ["-g", "5000", "-sc_threshold", "1000000000", "-vtag", "XVID"], "m4v"),
    ("forced.avi", "512x384", 25, 44100, 4, Q + B + ["-vtag", "XVID"] + MP3, "m4v forced mp3"),
    ("wide.avi", "704x304", 25, 0, 3, Q + B + ["-vtag", "XVID"], "m4v forced"),
    ("odd.avi", "175x143", 25, 0, 3, Q + ["-vtag", "XVID"], "m4v"),
    ("div3.avi", "320x240", 25, 44100, 5, ["-c:v", "msmpeg4", "-q:v", "4", "-g", "24"] + MP3, "div3 mp3"),
    ("h263.avi", "176x144", 15, 0, 5, ["-c:v", "h263", "-q:v", "4", "-g", "24"], "h263"),
    ("marks.avi", "176x144", 15, 32000, 20, ["-c:v", "h263", "-q:v", "6", "-g", "60"] + MP3, "h263 mp3"),
    ("vdub.avi", "176x144", "30000/1001", 32000, 20, Q + ["-vtag", "XVID"] + MP3, "m4v mp3"),
    ("sp.mp4", "320x240", 25, 44100, 5, Q + AAC, "m4v sound"),
    ("asp.mp4", "320x240", 25, 44100, 5, Q + B + ["-flags", "+mv4"] + AAC, "m4v sound"),
    ("asp.mov", "240x320", 30, 0, 4, Q + B, "m4v"),
    ("asp.m4v", "256x144", "30000/1001", 44100, 4, Q + B + AAC, "m4v sound"),
    ("s263.3gp", "176x144", 15, 0, 5, ["-c:v", "h263", "-q:v", "6", "-g", "30"], "h263"),
    ("s263.mp4", "352x288", 15, 32000, 4, ["-c:v", "h263", "-q:v", "6", "-g", "30", "-f", "3gp"] + AAC, "h263 sound"),
    ("marks.3gp", "176x144", 15, 32000, 20, ["-c:v", "h263", "-q:v", "6", "-g", "60"] + AAC, "h263 sound"),
    ("amr.3gp", "176x144", 15, 32000, 5, ["-c:v", "mpeg4", "-q:v", "6", "-g", "30", "-f", "mp4"] + AAC + ["AMR"], "m4v forced silent"),
    ("asp.mkv", "320x240", 25, 44100, 5, Q + B + AAC, "m4v sound"),
    ("vfw.mkv", "320x240", 25, 44100, 5, Q + ["-allow_raw_vfw", "1", "-vtag", "XVID"] + MP3, "m4v mp3"),
    ("div3.mkv", "320x240", 25, 0, 4, ["-c:v", "msmpeg4", "-q:v", "4", "-g", "24", "-allow_raw_vfw", "1"], "div3"),
]


def ffmpeg(*args, **more):
    return subprocess.run(["ffmpeg", "-nostdin", "-hide_banner", "-v", "error", *args], check=True, **more)


def chunks(data, pos, end):
    while pos + 8 <= end:
        size, = struct.unpack_from("<I", data, pos + 4)
        yield bytes(data[pos:pos+4]), pos, size
        pos += 8 + size + (size & 1)


def rewrite_avi(data, pack=False, index=True, cut=0):
    """The habits of old writers: a B picture in the packet of the reference after it
    and a stub in its own place, sound cut anywhere, no index."""
    top = {}
    for kind, at, size in chunks(data, 12, len(data)):
        name = bytes(data[at+8:at+12]) if kind == b"LIST" else kind
        top[name] = (at, size)
    at, size = top[b"movi"]
    video, order = [], []
    sound = b""
    for kind, pos, n in chunks(data, at + 12, at + 8 + size):
        body = bytes(data[pos+8:pos+8+n])
        if kind[2:] == b"dc":
            if not body:
                continue  # one the encoder left out: ffmpeg would not show it
            order.append(("v", len(video)))
            video.append(body)
        elif kind[2:] == b"wb":
            order.append(("a", len(body)))
            sound += body
    first, size = top[b"idx1"]
    old = [struct.unpack_from("<4s3I", data, first + 8 + i) for i in range(0, size, 16)]
    keys = [flags & 0x10 for tag, flags, _, n in old if tag[2:] == b"dc" and n]
    if pack:
        kind_of = [v[v.index(b"\0\0\1\xb6")+4] >> 6 for v in video]
        out, i = [], 0
        while i < len(video):
            run = 1
            while i + run < len(video) and kind_of[i+run] == 2:
                run += 1
            if run == 1:
                out.append(video[i])
            else:
                # reference+first B, then each next B, then a stub: "not coded"
                out.append(video[i] + video[i+1])
                out += video[i+2:i+run]
                out.append(stub_of(video[i]))
            i += run
        video = out
    movi, idx, spent = bytearray(b"movi"), bytearray(), 0
    for what, i in order:
        if what == "v":
            tag, body, key = b"00dc", video[i], keys[i]
        else:
            tag, key = b"01wb", True
            n = i if not cut else cut
            body = sound[spent:spent+n]
            spent += len(body)
            if not body:
                continue
        idx += tag + struct.pack("<3I", 0x10 if key else 0, len(movi), len(body))
        movi += tag + struct.pack("<I", len(body)) + body + b"\0" * (len(body) & 1)
    if spent < len(sound):
        body = sound[spent:]
        idx += b"01wb" + struct.pack("<3I", 0x10, len(movi), len(body))
        movi += b"01wb" + struct.pack("<I", len(body)) + body + b"\0" * (len(body) & 1)
    head = bytearray(data[12:at])
    if cut:
        # the header of a constant rate: any number of bytes a packet
        s = head.index(b"auds")
        rate, = struct.unpack_from("<I", head, head.index(b"strf", s) + 8 + 8)
        struct.pack_into("<2I", head, s + 20, 1, rate)
        struct.pack_into("<I", head, s + 32, len(sound))
        struct.pack_into("<I", head, s + 44, 1)
    body = b"AVI " + head + b"LIST" + struct.pack("<I", len(movi)) + movi
    if index:
        body += b"idx1" + struct.pack("<I", len(idx)) + idx
    return b"RIFF" + struct.pack("<I", len(body)) + body


def stub_of(vop):
    """A not coded picture with the time of this one, whose full seconds have already passed"""
    at = vop.index(b"\0\0\1\xb6") + 4
    bits = "".join(f"{b:08b}" for b in vop[at:at+8])
    i = 2
    while bits[i] == "1":
        i += 1
    i += 2  # end of the seconds, marker
    ticks = stub_of.bits
    text = "0101" + bits[i:i+ticks] + "1" + "0"
    text += "0" + "1" * ((-len(text) - 1) % 8)
    return b"\0\0\1\xb6" + bytes(int(text[k:k+8], 2) for k in range(0, len(text), 8))


def make(folder, clip):
    name, size, rate, hz, seconds, options, _ = clip
    path = os.path.join(folder, name)
    options = list(options)
    pack = "PACK" in options
    if pack:
        at = options.index("PACK")
        del options[at-1:at+1]
    args = ["-f", "lavfi", "-i", f"testsrc2=size={size}:rate={rate}:duration={seconds}"]
    amr = options[-1] == "AMR"
    if amr:
        options.pop()
    if hz:
        args += [TONE[0], TONE[1], TONE[2], TONE[3] % (hz, seconds), "-map", "0:v", "-map", "1:a", "-ar", str(hz)]
    ffmpeg("-y", *args, "-pix_fmt", "yuv420p", "-threads", "1", *options, "-fflags", "+bitexact", path)
    if amr:
        # Only the name of the sound counts: there is no decoder for it.
        data = open(path, "rb").read()
        assert data.count(b"mp4a") == 1
        open(path, "wb").write(data.replace(b"mp4a", b"samr"))
    if name.endswith(".avi"):
        data = open(path, "rb").read()
        if pack:
            open(path + ".plain", "wb").write(data)
            stub_of.bits = 15  # 24000 ticks a second
        data = rewrite_avi(data, pack, name != "noindex.avi",
                           1111 if "libmp3lame" in options and name != "sp.avi" else 0)
        if name == "vdub.avi":
            # a rate in units of 100 ns
            at = data.index(b"vids") + 20
            data = data[:at] + struct.pack("<2I", 333667, 10000000) + data[at+8:]
        open(path, "wb").write(data)
    if name.startswith("marks."):
        # Every picture is said to be a key picture.
        data = bytearray(open(path, "rb").read())
        if name.endswith(".avi"):
            at = data.rindex(b"idx1") + 8
            for i in range(at, len(data) - 15, 16):
                data[i+4] |= 0x10
        else:
            at = data.rindex(b"stss")
            data[at:at+4] = b"free"
        open(path, "wb").write(data)
    return path


def fit(w, h):
    if w <= 256 and h <= 192:
        return w, h
    if 3*w >= 4*h:
        return 256, 2*((128*h + w//2)//w)
    return 2*((96*w + h//2)//h), 192


def to_rgb(yuv, w, h, full_w, full_h):
    """The integers of movie_m4v_show()"""
    area = full_w*full_h
    cw, ch = (full_w+1)//2, (full_h+1)//2
    y = yuv[:area].reshape(full_h, full_w)
    u = yuv[area:area+cw*ch].reshape(ch, cw)
    v = yuv[area+cw*ch:].reshape(ch, cw)
    ow, oh = fit(w, h)
    if (ow, oh) == (w, h):
        cols, rows = np.arange(ow), np.arange(oh)
        ccols, crows = cols[::2]//2, rows[::2]//2
    else:
        cols = (2*np.arange(ow)+1)*w//(2*ow)
        rows = (2*np.arange(oh)+1)*h//(2*oh)
        ccols, crows = (cols[::2]+cols[1::2]+1) >> 2, (rows[::2]+rows[1::2]+1) >> 2
    luma = y[np.ix_(rows, cols)].astype(np.int32)
    cb, cr = (p[np.ix_(crows, ccols)].astype(np.int32).repeat(2, 0).repeat(2, 1)-128 for p in (u, v))

    def channel(d):
        return np.clip((298*(luma + (d >> 14) - 16) + 149 + 128) >> 11, 0, 31)
    return (0x8000 | channel(22487*cr) | channel(-5498*cb-11436*cr) << 5 | channel(28369*cb) << 10).astype(np.uint16)


def reference(path):
    size = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                           "stream=width,height", "-of", "csv=p=0", path],
                          check=True, stdout=subprocess.PIPE).stdout.decode().split("\n")[0]
    w, h = (int(x) for x in size.strip(",").split(",")[:2])
    raw = ffmpeg("-threads", "1", "-flags", "+bitexact", "-cpuflags", "0", "-idct", "simple",
                 *os.environ.get("FF", "").split(), "-i", path, "-map", "0:v:0", "-fps_mode", "passthrough",
                 "-pix_fmt", "yuv420p", "-f", "rawvideo", "pipe:1", stdout=subprocess.PIPE).stdout
    step = w*h + 2*((w+1)//2)*((h+1)//2)
    return w, h, np.frombuffer(raw, np.uint8)[:len(raw)//step*step].reshape(-1, step)


def shots(path):
    data = open(path, "rb").read()
    w, h, rate, scale, duration = struct.unpack_from("<5I", data)
    record = np.dtype([("at", "<u4"), ("px", "<u2", (h, w))])
    return np.frombuffer(data, record, offset=20), rate/scale


def compare(program, path, options, ref, want=""):
    out = f"{path}.{'_'.join(options).replace('-', '')}.shots"
    run = subprocess.run([program, *options, path, out], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    text = run.stdout.decode(errors="replace").strip()
    if run.returncode:
        return False, text[-600:]
    w, h, pictures = ref
    got, _ = shots(out)
    os.unlink(out)
    cache = {}

    def same(i, px):
        if not 0 <= i < len(pictures):
            return False
        if i not in cache:
            cache[i] = to_rgb(pictures[i], w & ~1, h & ~1, w, h)
        return cache[i].shape == px.shape and (cache[i] == px).all()
    bad = []
    held = 0
    for at, px in got:
        at = int(at)
        if same(at, px):
            continue
        # After a jump, also one to catch up, the first key picture stands in for
        # the B pictures in front of it. At the end the last picture may stay.
        if options and any(same(at+k, px) for k in (1, 2, 3)) or same(len(pictures)-1, px):
            held += 1
        else:
            bad.append(at)
    good = not bad and all(word in text for word in want.split()) and ("forced" in text) == ("forced" in want)
    extra = f" held {held}" if held else ""
    return good, f"{text} | {len(got)} shots{extra}" + (f" WRONG {len(bad)}: {bad[:12]}" if bad else "")


def sound_offset(program, path, hz):
    """Milliseconds between our sound and the one ffmpeg decodes"""
    pcm = path + ".pcm"
    rate = int(subprocess.run([program, "-pcm", pcm, path, path + ".null"], check=True,
                              stdout=subprocess.PIPE).stdout.split()[0])
    ours = np.fromfile(pcm, "<i2").reshape(-1, 2)[:, 0].astype(np.float64)
    os.unlink(pcm)
    os.unlink(path + ".null")
    theirs = np.frombuffer(ffmpeg("-i", path, "-map", "0:a:0", "-ac", "1", "-ar", str(rate), "-f", "s16le",
                                  "pipe:1", stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout, "<i2").astype(np.float64)
    if path.endswith(".mkv"):
        # It leaves in what lies before the time 0.
        early = float(subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a:0", "-read_intervals", "%+#1",
                                      "-show_entries", "packet=pts_time", "-of", "csv=p=0", path],
                                     check=True, stdout=subprocess.PIPE).stdout.split()[0].strip(b","))
        theirs = theirs[max(0, round(-early*rate)):]
    n = min(len(ours), len(theirs), 1 << 16)
    a, b = ours[:n], theirs[:n]
    size = 2*n
    c = np.fft.irfft(np.fft.rfft(a, size)*np.conj(np.fft.rfft(b, size)))
    k = int(np.argmax(c))
    if k > n:
        k -= size
    return 1000*k/rate


def main():
    build = os.path.abspath(sys.argv[1])
    program = os.path.join(build, "test_films")
    names = sys.argv[2:]
    fails = 0
    pool = concurrent.futures.ThreadPoolExecutor(int(os.environ.get("JOBS", "4")))
    if names[:1] == ["-f"]:
        def one(path):
            # An empty packet moves our clock on but not the count of ffmpeg's pictures.
            ref = reference(path)
            return [(path, o, *compare(program, path, o, ref)) for o in ([], ["-jumps", "12"])]
        for rows in pool.map(one, names[1:]):
            for path, options, good, text in rows:
                print(os.path.basename(path), *options, "" if good else "??", text, flush=True)
        return 0
    folder = os.path.join(build, "films")
    os.makedirs(folder, exist_ok=True)

    def one(clip):
        path = make(folder, clip)
        # Packing changes no picture, and ffmpeg wants to know who did it.
        ref = reference(path + ".plain" * (clip[0] == "packed.avi"))
        rows = [(o, *compare(program, path, o, ref, clip[6]))
                for o in ([], ["-jumps", "20"], ["-cost", "30"], ["-cost", "70"])]
        if clip[3] and "silent" not in clip[6]:
            late = sound_offset(program, path, clip[3])
            rows.append((["sound"], abs(late) < 12, f"{late:.1f} ms from ffmpeg's"))
        return clip[0], rows
    clips = [c for c in CLIPS if not names or any(n in c[0] for n in names)]
    for name, rows in pool.map(one, clips):
        for options, good, text in rows:
            fails += not good
            print("ok  " if good else "FAIL", name, *options, "|", re.sub(r"\s+", " ", text), flush=True)
    print(f"Films: {len(clips)} clips, {fails} failures")
    print("RESULT", "FAIL" if fails else "PASS")
    return fails != 0


if __name__ == "__main__":
    sys.exit(main())
