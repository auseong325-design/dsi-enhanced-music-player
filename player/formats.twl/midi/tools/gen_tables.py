#!/usr/bin/env python3
"""Writes ../tables.c: interpolation kernels, exponentials, filter terms. Needs numpy."""
from pathlib import Path

import numpy as np


def kernel(taps, phases, band, edge):
    """Least squares interpolator. Flat up to band and zero on its images, both in
    cycles per input sample and weighted by the usual fall of a music spectrum."""
    n = taps * phases
    t = (np.arange(n // 2) + 0.5) / phases                  # One half, the other is its mirror
    top = 6                                                 # Images beyond are small already
    f, want, weight = [], [], []
    for src in np.linspace(0.002, edge, 90):
        power = 1 / (src + 0.03) * (1 if src < band else 0.15)
        f.append(src), want.append(1.0), weight.append(power)
        for k in range(1, top):
            for image in (k - src, k + src):
                f.append(image), want.append(0.0), weight.append(power * 1.6)
    for k in range(0, phases):                              # Every phase sums to one
        f.append(float(k)), want.append(float(k == 0)), weight.append(300.0)
    f, want, weight = map(np.array, (f, want, weight))
    a = 2 / phases * np.cos(2 * np.pi * np.outer(f, t)) * weight[:, None]
    # A little smoothness keeps the solution unique.
    d = np.diff(np.eye(n // 2), 2, axis=0) * 2.0
    h = np.linalg.lstsq(np.vstack([a, d]), np.concatenate([want * weight, np.zeros(len(d))]), rcond=None)[0]
    full = np.concatenate([h[::-1], h])                     # h(t) for t = -taps/2 .. taps/2
    out = np.zeros((phases, taps), int)
    for p in range(phases):
        # Tap i weighs the sample at i - taps/2 + 1 for the point (p + 0.5) / phases.
        c = np.array([full[(taps - 1 - i) * phases + p] for i in range(taps)])
        c = c / c.sum() * 4096
        q = np.floor(c).astype(int)
        for i in np.argsort(q - c)[:4096 - q.sum()]:
            q[i] += 1
        out[p] = q
    # The mirrored phase has the mirrored weights, so half of each row is enough.
    for p in range(phases):
        out[p, taps // 2:] = out[phases - 1 - p, :taps // 2][::-1]
    for p in range(phases // 2):
        gap = 4096 - out[p].sum()
        out[p, taps // 2 - 1] += gap
        out[phases - 1 - p, taps // 2] = out[p, taps // 2 - 1]
    assert all(row.sum() == 4096 for row in out) and np.abs(out).max() < 32768
    return out


def words(rows):
    half = rows.shape[1] // 2
    return [(int(r[i]) & 0xffff) | (int(r[i + 1]) & 0xffff) << 16 for r in rows for i in range(0, half, 2)]


def show(name, kind, values, per=12):
    text = [str(int(v)) if kind != "uint32_t" else f"{int(v)}u" for v in values]
    lines = [", ".join(text[i:i + per]) for i in range(0, len(text), per)]
    return f"const {kind} {name}[{len(text)}] = {{\n    " + ",\n    ".join(lines) + "\n};\n"


def main():
    out = ["// Made by tools/gen_tables.py.\n#include \"msynth.h\"\n"]
    # The counts of positions keep the copies on the stack below 1 KiB.
    out.append("// Weights 0 and 1 of 4, Q12, for 128 positions. Weights 3 and 2 are those of position 127 - i.\n" +
               show("midi_tap4", "uint32_t", words(kernel(4, 128, 0.25, 0.42))))
    out.append("// Weights 0 to 3 of 8 for 120 positions.\n" +
               show("midi_tap8", "uint32_t", words(kernel(8, 120, 0.36, 0.44))))
    out.append("// 2^(i/256), Q30.\n" + show("midi_exp2", "uint32_t", np.round(2 ** (np.arange(257) / 256) * 2 ** 30)))
    x = np.arange(128)
    with np.errstate(divide="ignore"):
        c = np.minimum(1, 400 / 960 * np.log10(127 / (127.0 - x)))
    out.append("// SoundFont concave curve, Q15.\n" + show("midi_concave", "uint16_t", np.round(c * 32768)))
    out.append("// Quarter sine, Q15.\n" + show("midi_sine", "uint16_t", np.minimum(32767, np.round(np.sin(np.arange(129) / 128 * np.pi / 2) * 32768))))
    # Half-band interpolator: weights at +-0.5, 1.5 ... samples, Q16.
    n = 6
    f = np.linspace(0.001, 0.44, 200)
    a = 2 * np.cos(2 * np.pi * np.outer(f, np.arange(n) + 0.5))
    weight = np.where(f < 0.38, 1, 0.3)[:, None]
    h = np.linalg.lstsq(a * weight, weight[:, 0], rcond=None)[0]
    h = np.round(h / h.sum() * 16384).astype(int)
    h[0] += 16384 - h.sum()
    out.append("// Midpoint of a half rate signal from 6 samples on each side, Q15.\n" + show("midi_half", "int16_t", h))
    Path(__file__).resolve().parent.parent.joinpath("tables.c").write_text("\n".join(out), newline="\n")
    for taps, phases, band, edge in ((4, 128, 0.25, 0.42), (8, 120, 0.36, 0.44)):
        k = kernel(taps, phases, band, edge) / 4096
        full = np.concatenate([k[:, taps - 1 - i] for i in range(taps)])
        t = (np.arange(len(full)) + 0.5) / phases - taps / 2
        def at(f):
            return 20 * np.log10(abs((full * np.cos(2 * np.pi * f * t)).sum() / phases) + 1e-9)
        print(taps, "taps:", " ".join(f"{f}:{at(f):.2f}/{at(1 - f):.0f}" for f in (0.02, 0.05, 0.1, 0.2, 0.3, 0.4, 0.45)))
    print("half band", h / 16384, [round(20 * np.log10(abs(2 * (h / 32768 * np.cos(2 * np.pi * f * (np.arange(n) + 0.5))).sum())), 2) for f in (0.1, 0.3, 0.4, 0.44, 0.47)])


if __name__ == "__main__":
    main()
