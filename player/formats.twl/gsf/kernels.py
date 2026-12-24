#!/usr/bin/env python3
"""Writes kernels.c: windowed sinc kernels, each phase with a sum of exactly 1 (Q14)."""
import math
from pathlib import Path


def bessel(x):
    total = term = 1.0
    for k in range(1, 30):
        term *= (x / 2 / k) ** 2
        total += term
    return total


def kernel(taps, phases, first, cutoff, beta):
    rows = []
    for p in range(phases):
        # A tap and its phase: the middle of the phase, so that the error is even.
        at = [k + first - (p + 0.5) / phases for k in range(taps)]
        half = taps / 2
        w = [cutoff * (math.sin(math.pi * cutoff * x) / (math.pi * cutoff * x) if x else 1) *
             bessel(beta * math.sqrt(max(0, 1 - (x / half) ** 2))) / bessel(beta) for x in at]
        row = [round(v / sum(w) * 16384) for v in w]
        row[max(range(taps), key=lambda i: row[i])] += 16384 - sum(row)
        rows.append(row)
    return rows


def emit(name, rows):
    body = "".join("    {" + ", ".join(map(str, r)) + "},\n" for r in rows)
    return f"const int16_t {name}[{len(rows)}][{len(rows[0])}] = {{\n{body}}};\n"


text = "// Made by kernels.py\n#include \"kernels.h\"\n\n"
text += emit("gba_step_kernel", kernel(16, 64, -7, 0.90, 7.5)) + "\n"
text += emit("gba_sample_kernel", kernel(8, 64, -3, 0.92, 5.0))
Path(__file__).with_name("kernels.c").write_text(text, newline="\n")
