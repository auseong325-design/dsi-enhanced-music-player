#!/usr/bin/env python3
"""Writes tables.c: the kernels for jumps and bends, and the converters of the 6581."""
import math

import numpy as np

HALF, PHASES, FINE = 8, 64, 4096


def kernels(cutoff=0.455, beta=6.2):
    """What a band-limited step and ramp differ by from the plain ones, at 16 samples
    around them. Row i: the first sample after the event comes (i + 0.5) / 64 after it."""
    x = np.arange(-HALF * FINE, HALF * FINE + 1) / FINE
    h = 2 * cutoff * np.sinc(2 * cutoff * x) * np.i0(beta * np.sqrt(np.maximum(0, 1 - (x / HALF) ** 2))) / np.i0(beta)
    mid = (h[1:] + h[:-1]) / 2
    step = np.concatenate([[0], np.cumsum(mid)])
    step /= step[-1]
    plain = (x >= 0).astype(float)
    rest = step - plain
    ramp = np.concatenate([[0], np.cumsum(step[1:] / 2 + step[:-1] / 2) / FINE]) - np.maximum(x, 0)
    ramp -= x * 0 + np.linspace(0, ramp[-1], len(x))        # Both ends are zero but for rounding
    rows = []
    for table, bits in ((rest, 14), (ramp, 17)):
        out = np.zeros((PHASES, 2 * HALF), int)
        for i in range(PHASES):
            at = (np.arange(-HALF, HALF) + (i + 0.5) / PHASES + HALF) * FINE
            out[i] = np.round(table[np.round(at).astype(int)] * 2 ** bits)
        assert abs(out).max() < 32768, abs(out).max()
        rows.append(out)
    return rows


def ladder(bits, ratio=2.2):
    """Weights of the bits, lowest first, in 1 / 65536 of the sum. The converters of the 6581 are R-2R
    ladders whose 2R is 2.2 R and whose end is not terminated."""
    weights = []
    for bit in range(bits):
        # The resistance below the bit, then the voltage of a source of 1 there, on the way up.
        below = math.inf
        for _ in range(bit):
            below = 1 + (ratio if below == math.inf else ratio * below / (ratio + below))
        v = 1.0 if below == math.inf else below / (ratio + below)
        r = ratio if below == math.inf else ratio * below / (ratio + below)
        for _ in range(bit + 1, bits):
            r += 1
            v *= ratio / (ratio + r)
            r = r * ratio / (r + ratio)
        weights.append(v)
    total = sum(weights)
    return [round(w / total * 65536) for w in weights]


def main():
    step, bend = kernels()
    out = ["// Made by tables.py.", '#include "tables.h"', ""]
    for name, rows in (("sid_step", step), ("sid_bend", bend)):
        out.append(f"const int16_t {name}[64][16] __attribute__((aligned(32))) = {{")
        out += ["    {" + ", ".join(map(str, r)) + "}," for r in rows]
        out += ["};", ""]
    for bits in (12, 11, 8):
        out.append(f"const uint16_t sid_ladder{bits}[{bits}] = {{" + ", ".join(map(str, ladder(bits))) + "};")
    curve = [math.tanh(5 * (i / 64 - 0.6)) for i in range(65)]
    low, high = math.tanh(-3), math.tanh(2)
    points = [round(220 + 17780 * (c - low) / (high - low)) for c in curve]
    out += ["// Cutoff of the 6581 in Hz", "const uint16_t sid_curve[65] = {" + ", ".join(map(str, points)) + "};"]
    tangent = [round(math.tan(math.pi / 2 * i / 128) * 2 ** 24) for i in range(122)]
    out += ["// tan(pi / 2 * i / 128), 24 fraction bits", "const uint32_t sid_tan[122] = {" + ", ".join(map(str, tangent)) + "};", ""]
    with open("tables.c", "w", newline="\n") as f:
        f.write("\n".join(out))


if __name__ == "__main__":
    main()
