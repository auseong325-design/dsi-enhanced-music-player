#!/usr/bin/env python3
"""Compare two s32le PCM files (ours vs ffmpeg reference).

  compare_pcm.py exact <ours> <ref>          must be bit-identical
  compare_pcm.py snr <ours> <ref> <min_db>   SNR over the common length;
                                            lengths must match exactly
  compare_pcm.py segment <seek.raw> <ref> <frame> <channels>
                                            seek output must equal ref[frame:]
"""
import array
import math
import sys


def load(path):
    a = array.array("i")
    with open(path, "rb") as f:
        a.frombytes(f.read())
    return a


def main():
    mode = sys.argv[1]
    ours = load(sys.argv[2])
    ref = load(sys.argv[3])
    if mode == "exact":
        if len(ours) != len(ref):
            print("FAIL length %d vs %d samples" % (len(ours), len(ref)))
            return 1
        for i, (a, b) in enumerate(zip(ours, ref)):
            if a != b:
                print("FAIL first difference at sample %d: %d vs %d" % (i, a, b))
                return 1
        print("ok bit-exact, %d samples" % len(ours))
        return 0
    if mode == "snr":
        min_db = float(sys.argv[4])
        n = min(len(ours), len(ref))
        sig = err = 0.0
        for i in range(n):
            r = ref[i]
            e = ours[i] - r
            sig += r * r
            err += e * e
        snr = 10 * math.log10(sig / err) if err else float("inf")
        same_len = len(ours) == len(ref)
        ok = same_len and snr >= min_db
        print("%s SNR %.1f dB (min %.0f), length %d vs %d samples%s"
              % ("ok" if ok else "FAIL", snr, min_db, len(ours), len(ref),
                 "" if same_len else " (LENGTH MISMATCH)"))
        return 0 if ok else 1
    if mode == "segment":
        frame = int(sys.argv[4])
        ch = int(sys.argv[5])
        start = frame * ch
        seg = ref[start:start + len(ours)]
        if not ours or (len(sys.argv) > 6 and len(ours) != int(sys.argv[6]) * ch) or seg != ours:
            print("FAIL seek segment differs from reference")
            return 1
        print("ok seek to frame %d is sample-exact (%d samples)" % (frame, len(ours)))
        return 0
    return 2


if __name__ == "__main__":
    sys.exit(main())
