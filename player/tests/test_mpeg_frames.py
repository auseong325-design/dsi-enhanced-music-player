#!/usr/bin/env python3
"""Compare player/codecs/plmpeg/mpeg1.c with FFmpeg on generated clips.

Run on Linux or WSL with gcc and ffmpeg on PATH:

    python3 player/tests/test_mpeg_frames.py [--keep] [--frames N] [--extras]

The decoder source is copied into a fresh temporary directory and built as a
shared library (gcc -O2 -fwrapv -fPIC -shared), then driven through ctypes
with the same calls movie_dpg.c makes: mpeg1_open on the bytes after the
first sequence header code, mpeg1_decode on each picture (the bytes after
00 00 01 00 up to the next picture start code), and mpeg1_planes after the
second decode, so each call yields the preceding display frame, with a final
flush for the last one.

Clips are encoded from the CPU ffmpeg testsrc2 pattern with the options in
make_movie_extras.py (m2s/m2m/m2mb and MPEG-1). The reference is FFmpeg's
own 8-bit yuv420p decode of the same bitstream. The base cases check frame
count and PSNR and set the exit status. --extras also encodes MPEG-2
nonlinear quantizer, intra DC precision, alternate scan and intra VLC
variants; those are reported only and never fail the run.
"""
import argparse
import ctypes
import math
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CODEC = os.path.join(ROOT, "player", "codecs", "plmpeg")

# Per-frame and average luma PSNR floors against FFmpeg's decode. Both
# decoders read the same bitstream, so only IDCT rounding and its drift
# through a GOP separate them.
MIN_FRAME_DB = 38.0
MIN_MEAN_DB = 45.0
MIN_CHROMA_DB = 38.0


def mpeg2(profile, bframes):
    return ["-c:v", "mpeg2video", "-profile:v", str(profile), "-level:v", "8",
            "-pix_fmt", "yuv420p", "-g", "12", "-bf", str(bframes),
            "-b:v", "600k"]


def mpeg1(bframes):
    return ["-c:v", "mpeg1video", "-pix_fmt", "yuv420p", "-g", "12",
            "-bf", str(bframes), "-b:v", "500k"]


# name, (width, height), fps, codec args
BASE = [
    ("m1_ip", (160, 120), 25, mpeg1(0)),
    ("m1_ipb", (160, 120), 25, mpeg1(2)),
    ("m2s_ip", (160, 120), 25, mpeg2(5, 0)),
    ("m2m_ip", (160, 120), 25, mpeg2(4, 0)),
    ("m2m_ipb", (160, 120), 25, mpeg2(4, 2)),
    ("m2m_ipb_200x150", (200, 150), 25, mpeg2(4, 2)),
    ("m2m_ipb_256x192_fast", (256, 192), 30, mpeg2(4, 2) + ["-b:v", "1200k"]),
]

EXTRAS = [
    # FFmpeg's nonlinear quantizer needs qmax <= 28.
    ("x_nonlinear", mpeg2(4, 2) + ["-non_linear_quant", "1", "-qmax", "28"]),
    ("x_nonlinear_lowrate", mpeg2(4, 2) + ["-non_linear_quant", "1", "-qmax", "28", "-b:v", "100k"]),
    ("x_nonlinear_q28", mpeg2(4, 2)[:-2] + ["-non_linear_quant", "1", "-qmin", "28", "-qmax", "28"]),
    ("x_dc9", mpeg2(4, 2) + ["-dc", "9"]),
    ("x_dc10", mpeg2(4, 2) + ["-dc", "10"]),
    ("x_dc11", mpeg2(4, 2) + ["-dc", "11"]),
    # FFmpeg 8 writes alternate_scan only with an interlaced sequence and
    # field DCT allowed, which the decoder refuses before scanning starts.
    ("x_alternate_scan", mpeg2(4, 2) + ["-alternate_scan", "1"]),
    ("x_nonlinear_dc10", mpeg2(4, 2) + ["-non_linear_quant", "1", "-qmax", "28", "-dc", "10"]),
    ("x_all_three", mpeg2(4, 2) + ["-non_linear_quant", "1", "-qmax", "28", "-alternate_scan", "1", "-dc", "10"]),
    ("x_intra_vlc", mpeg2(4, 2) + ["-intra_vlc", "1"]),
]

# Existing clips from make_movie_extras.py, compared when present.
LOCAL = [os.path.join(ROOT, ".local", "extra-movies-opus", "wsl", n)
         for n in ("m2s.m2v", "m2m.m2v", "m2mb.m2v")]


def run(cmd):
    return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)


def build(scratch):
    src = os.path.join(scratch, "src")
    os.mkdir(src)
    for name in ("mpeg1.c", "mpeg1.h"):
        shutil.copy(os.path.join(CODEC, name), src)
    lib = os.path.join(scratch, "libmpeg1.so")
    r = run(["gcc", "-O2", "-fwrapv", "-fPIC", "-shared", "-I", src,
             os.path.join(src, "mpeg1.c"), "-o", lib])
    if r.returncode:
        sys.exit("gcc failed:\n" + r.stderr.decode(errors="replace"))
    so = ctypes.CDLL(lib)
    so.mpeg1_open.restype = ctypes.c_void_p
    so.mpeg1_open.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint]
    so.mpeg1_is_mpeg2.restype = ctypes.c_bool
    so.mpeg1_is_mpeg2.argtypes = [ctypes.c_void_p]
    so.mpeg1_close.restype = None
    so.mpeg1_close.argtypes = [ctypes.c_void_p]
    so.mpeg1_decode.restype = ctypes.c_bool
    so.mpeg1_decode.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint, ctypes.c_bool]
    so.mpeg1_planes.restype = None
    so.mpeg1_planes.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p), ctypes.c_bool]
    return so


def encode(path, size, fps, frames, args):
    w, h = size
    cmd = ["ffmpeg", "-hide_banner", "-nostdin", "-loglevel", "error", "-y",
           "-f", "lavfi", "-i", "testsrc2=size=%dx%d:rate=%d" % (w, h, fps),
           "-frames:v", str(frames), "-threads", "1", "-flags", "+bitexact",
           "-an"] + args + ["-f", "mpeg2video" if "mpeg2video" in args else "mpeg1video", path]
    r = run(cmd)
    return r.returncode == 0, r.stderr.decode(errors="replace").strip()


def reference(path):
    r = run(["ffmpeg", "-hide_banner", "-nostdin", "-loglevel", "error",
             "-threads", "1", "-i", path, "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"])
    if r.returncode:
        raise RuntimeError("ffmpeg decode failed: " + r.stderr.decode(errors="replace"))
    return r.stdout


def start_codes(data):
    i = data.find(b"\0\0\1")
    while i >= 0 and i + 3 < len(data):
        yield i, data[i + 3]
        i = data.find(b"\0\0\1", i + 3)


def split(data):
    """Return sequence bytes, picture packets and stream facts."""
    codes = list(start_codes(data))
    if not codes or codes[0][1] != 0xB3:
        raise RuntimeError("stream does not start with a sequence header")
    w = (data[4] << 4) | (data[5] >> 4)
    h = ((data[5] & 15) << 8) | data[6]
    pics = [p for p, c in codes if c == 0]
    seq = data[4:min(pics[0], 4 + 131072)]
    packets = []
    for k, p in enumerate(pics):
        end = pics[k + 1] if k + 1 < len(pics) else len(data)
        packets.append(data[p + 4:end])
    flags = coding_flags(data, codes)
    ext = data.find(b"\0\0\1\xb5", 4)
    if 0 < ext < pics[0] and data[ext + 4] >> 4 == 1:
        flags["progressive_sequence=%d" % ((data[ext + 5] >> 3) & 1)] = 1
    return seq, packets, w, h, flags


def coding_flags(data, codes):
    """Summarise every picture coding extension (MPEG-2 only)."""
    seen = {}
    for p, c in codes:
        if c != 0xB5 or (data[p + 4] >> 4) != 8:
            continue
        bits = int.from_bytes(data[p + 4:p + 9], "big")  # 40 bits
        # id(4) fcode(16) dc(2) struct(2) tff fpfd cmv qst ivf alt rff c420 progressive
        dc = (bits >> 18) & 3
        fpfd = (bits >> 14) & 1
        qst = (bits >> 12) & 1
        ivf = (bits >> 11) & 1
        alt = (bits >> 10) & 1
        prog = (bits >> 7) & 1
        key = "dc=%d q_scale_type=%d intra_vlc=%d alternate_scan=%d frame_dct=%d progressive=%d" % (
            8 + dc, qst, ivf, alt, fpfd, prog)
        seen[key] = seen.get(key, 0) + 1
    return seen


def psnr(a, b):
    if len(a) != len(b):
        raise ValueError("plane size")
    se = sum((x - y) * (x - y) for x, y in zip(a, b))
    if not se:
        return float("inf"), 0
    worst = max(abs(x - y) for x, y in zip(a, b))
    return 10 * math.log10(255 * 255 * len(a) / se), worst


def crop(ptr, stride, w, h):
    raw = ctypes.string_at(ptr, stride * h)
    if stride == w:
        return raw
    return b"".join(raw[y * stride:y * stride + w] for y in range(h))


def decode(so, seq, packets, w, h):
    """Yield (display frame planes, picture type letter) as movie_dpg.c does."""
    v = so.mpeg1_open(seq, len(seq), w, h)
    if not v:
        raise RuntimeError("mpeg1_open rejected the sequence header")
    try:
        mpeg2 = so.mpeg1_is_mpeg2(v)
        lw = (w + 15) & ~15
        cw, ch = lw // 2, ((h + 15) & ~15) // 2
        planes = (ctypes.c_void_p * 3)()
        letters = "?IPB"
        ref = None  # type of the reference waiting for display
        out = []

        def grab(flush, kind):
            so.mpeg1_planes(v, planes, flush)
            y = crop(planes[0], lw, w, h)
            u = crop(planes[1], cw, w // 2, h // 2)
            q = crop(planes[2], cw, w // 2, h // 2)
            out.append(((y, u, q), kind))

        for k, pkt in enumerate(packets):
            kind = letters[(pkt[1] >> 3) & 7] if len(pkt) > 1 else "?"
            if not so.mpeg1_decode(v, pkt, len(pkt), k == 0):
                raise RuntimeError("mpeg1_decode failed at decode index %d (%s)" % (k, kind))
            if k == 0:
                ref = kind
                continue
            if kind == "B":
                grab(False, "B")
            else:
                grab(False, ref)
                ref = kind
        if packets:
            grab(True, ref)
        return mpeg2, out
    finally:
        so.mpeg1_close(v)
    _ = ch


def compare(so, path, label):
    data = open(path, "rb").read()
    seq, packets, w, h, flags = split(data)
    ref = reference(path)
    ysz, csz = w * h, (w // 2) * (h // 2)
    fsz = ysz + 2 * csz
    ref_frames = len(ref) // fsz
    result = {"label": label, "size": (w, h), "packets": len(packets),
              "ffmpeg_frames": ref_frames, "flags": flags, "bad": [], "error": None}
    try:
        mpeg2, frames = decode(so, seq, packets, w, h)
    except RuntimeError as e:
        result["error"] = str(e)
        return result
    result["mpeg2"] = mpeg2
    result["decoded"] = len(frames)
    ys, cs, worst = [], [], 0
    for i, ((y, u, q), kind) in enumerate(frames[:ref_frames]):
        base = i * fsz
        py, dy = psnr(y, ref[base:base + ysz])
        pu, du = psnr(u, ref[base + ysz:base + ysz + csz])
        pv, dv = psnr(q, ref[base + ysz + csz:base + fsz])
        ys.append(py)
        cs.append(min(pu, pv))
        worst = max(worst, dy, du, dv)
        if py < MIN_FRAME_DB or min(pu, pv) < MIN_CHROMA_DB:
            result["bad"].append((i, kind, py, pu, pv, max(dy, du, dv)))
    fin = [p for p in ys if p != float("inf")]
    result["mean_y"] = sum(fin) / len(fin) if fin else float("inf")
    result["min_y"] = min(ys) if ys else 0
    result["min_c"] = min(cs) if cs else 0
    result["exact"] = sum(1 for p in ys if p == float("inf"))
    result["max_diff"] = worst
    result["types"] = "".join(k for _, k in frames)
    return result


def verdict(r):
    if r["error"]:
        return False
    return (r["decoded"] == r["ffmpeg_frames"] == r["packets"] and not r["bad"]
            and r["mean_y"] >= MIN_MEAN_DB)


def show(r):
    db = lambda x: "inf" if x == float("inf") else "%.2f" % x
    head = "%-24s %dx%d" % (r["label"], r["size"][0], r["size"][1])
    if r["flags"]:
        head += "  [" + "; ".join("%s x%d" % kv for kv in sorted(r["flags"].items())) + "]"
    print(head)
    if r["error"]:
        print("    ERROR: %s (packets %d, ffmpeg frames %d)" % (r["error"], r["packets"], r["ffmpeg_frames"]))
        return
    print("    frames: packets %d, decoded %d, ffmpeg %d; display types %s"
          % (r["packets"], r["decoded"], r["ffmpeg_frames"], r["types"]))
    print("    Y PSNR mean %s min %s, chroma min %s, bit-exact frames %d, max |diff| %d"
          % (db(r["mean_y"]), db(r["min_y"]), db(r["min_c"]), r["exact"], r["max_diff"]))
    for i, kind, py, pu, pv, d in r["bad"][:12]:
        print("    frame %3d %s: Y %s U %s V %s max|diff| %d" % (i, kind, db(py), db(pu), db(pv), d))
    if len(r["bad"]) > 12:
        print("    ... %d more frames below the floor" % (len(r["bad"]) - 12))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--frames", type=int, default=50)
    ap.add_argument("--extras", action="store_true", help="also try MPEG-2 coding tool variants (report only)")
    ap.add_argument("--local", action="store_true", help="also compare existing .local m2s/m2m/m2mb clips (report only)")
    ap.add_argument("--keep", action="store_true", help="keep the scratch directory")
    a = ap.parse_args()
    for tool in ("gcc", "ffmpeg"):
        if not shutil.which(tool):
            sys.exit("%s is not on PATH; run this under Linux or WSL" % tool)
    scratch = tempfile.mkdtemp(prefix="mpeg-frames-")
    ok = True
    try:
        so = build(scratch)
        print("scratch %s" % scratch)
        print("-- base cases (gate) --")
        for name, size, fps, args in BASE:
            path = os.path.join(scratch, name + ".m2v")
            good, err = encode(path, size, fps, a.frames, args)
            if not good:
                print("%-24s ENCODE FAILED: %s" % (name, err))
                ok = False
                continue
            r = compare(so, path, name)
            show(r)
            passed = verdict(r)
            print("    %s" % ("PASS" if passed else "FAIL"))
            ok &= passed
        if a.extras:
            print("-- MPEG-2 coding tools (report only) --")
            for name, args in EXTRAS:
                path = os.path.join(scratch, name + ".m2v")
                good, err = encode(path, (160, 120), 25, a.frames, args)
                if not good:
                    print("%-24s encoder refused: %s" % (name, err.splitlines()[-1] if err else "?"))
                    continue
                r = compare(so, path, name)
                show(r)
                print("    %s" % ("match" if verdict(r) else "REJECTED" if r["error"] else "MISMATCH"))
        if a.local:
            print("-- existing .local clips (report only) --")
            for path in LOCAL:
                if not os.path.exists(path):
                    print("%-24s missing" % os.path.basename(path))
                    continue
                r = compare(so, path, os.path.basename(path))
                show(r)
                print("    %s" % ("match" if verdict(r) else "differs"))
    finally:
        if a.keep:
            print("kept %s" % scratch)
        else:
            shutil.rmtree(scratch, ignore_errors=True)
    print("RESULT %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
