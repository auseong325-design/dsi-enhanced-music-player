#!/usr/bin/env python3
"""Generate rational polyphase resampler tables for the DSi player.

Output rate is the DSi I2S rate in 47 kHz mode: 33513982 / 704 Hz
(= 47605.09 Hz). For each supported input rate we pick a rational ratio L/M
(L output phases, M input step) so that every phase has an exactly designed
filter (no coefficient interpolation error).

The prototype filter is symmetric, so phase L-p is exactly phase p reversed:
only phases 0..L/2 are stored ((L/2 + 1) x taps x 4 bytes). L is limited
(where that costs <= 200 ppm) so the stored table fits the 12 KB ITCM buffer
the ARM9 copies it into: the inner loop then never misses the cache.
Measured on hardware, fetching a 31 KB table from main RAM made resampling
cost 40-47% of the ARM9. The resulting ratio errors are 30-110 ppm for the
common rates (0.05-0.2 cents of pitch, the same order as the console's own
crystal tolerance and far below audibility).

Filter: Kaiser-windowed sinc, A = 90 dB stopband, taps per phase N.
  input >= 40 kHz : passband flat to 20 kHz, stopband = 20 kHz + transition.
                    All residual images/aliases land above 20 kHz (checked).
  input <  40 kHz : stopband at input Nyquist (images fully rejected),
                    passband = stopband - transition.
Each phase is normalized to exact unity DC gain. Coefficients are Q30 int32
(16-bit coefficients were tried: SNR fell from 92 to 80 dB).

Pure Python (no numpy). Writes engine/src_tables.c.
"""
import math
import os

F_OUT = 33513982 / 704
A_DB = 90.0
BETA = 0.1102 * (A_DB - 8.7)
AUDIBLE = 20000.0

# Size of the ARM9 ITCM coefficient buffer (resampler.c FAST_COEF_BYTES).
TABLE_BYTES = 12288

RATES = [8000, 11025, 12000, 16000, 22050, 24000, 32000,
         44100, 48000, 88200, 96000]


def bessel_i0(x):
    s, t, k = 1.0, 1.0, 1
    while True:
        t *= (x / (2 * k)) ** 2
        s += t
        if t < 1e-17 * s:
            return s
        k += 1


def best_ratio(r, taps):
    # Prefer a table that fits ITCM; if that costs more than 200 ppm (low
    # sample rates, which are cheap to decode anyway), use a larger table
    # that stays in main RAM instead.
    fit = search_ratio(r, 2 * (TABLE_BYTES // (taps * 4)) - 1)
    if abs(fit[2]) <= 200e-6:
        return fit
    return search_ratio(r, 320)


def search_ratio(r, max_l):
    best = None
    for L in range(1, max_l + 1):
        M = round(L * r / F_OUT)
        if M < 1:
            continue
        err = (L / M) / (F_OUT / r) - 1
        if best is None or abs(err) < abs(best[2]) - 1e-12:
            best = (L, M, err)
    return best


def design(r):
    # 48 taps covers the common 44.1/48 kHz case cheaply. Hi-res input needs
    # the same absolute transition at a higher rate, and low rates get a
    # narrower transition so less of their (already small) band is lost.
    # Hi-res (88.2/96 kHz) only needs its transition band's aliases to land
    # above 20 kHz at the output (they fold around 47.6 kHz): 76 taps is the
    # shortest (multiple of 4) filter that keeps fstop <= 27.6 kHz; the
    # assertion below checks it.
    taps = 48 if 40000 <= r <= 48000 else 76 if r >= 80000 else 96
    # Kaiser transition width for the given length and attenuation.
    trans = (A_DB - 7.95) * r / (14.36 * (taps - 1))
    if r >= 40000:
        fpass = AUDIBLE
        fstop = fpass + trans
    else:
        fstop = r / 2
        fpass = fstop - trans
    fc = (fpass + fstop) / 2
    # Anything between fpass and fstop can alias or image; make sure it only
    # lands above the audible band at the output rate.
    worst_alias = F_OUT - fstop if fstop > F_OUT / 2 else None
    if r >= 40000:
        assert fpass >= AUDIBLE - 1e-6
        if worst_alias is not None:
            assert worst_alias >= AUDIBLE, (r, worst_alias)
        # Images of passband content (r - f) above the output Nyquist fold
        # back to F_OUT - (r - f); require that to stay >= 20 kHz.
        if r < F_OUT:
            assert F_OUT - (r - fpass) >= AUDIBLE or r - fpass <= F_OUT / 2
    return taps, fpass, fstop, fc


def gen_table(r):
    taps, fpass, fstop, fc = design(r)
    L, M, err = best_ratio(r, taps)
    wc = 2 * fc / r          # cutoff relative to input sample rate
    half = taps / 2
    rows = []
    # Phases 0..L/2 only; phase L-p is phase p reversed (see the docstring).
    for p in range(L // 2 + 1):
        frac = p / L
        row = []
        for k in range(taps):
            d = k - half + 1 - frac   # distance from tap to output instant
            x = wc * d
            sinc = 1.0 if abs(x) < 1e-12 else math.sin(math.pi * x) / (math.pi * x)
            u = d / half
            w = bessel_i0(BETA * math.sqrt(max(0.0, 1 - u * u))) / bessel_i0(BETA)
            row.append(wc * sinc * w)
        s = sum(row)
        rows.append([v / s for v in row])
    q = []
    for row in rows:
        qi = [int(round(v * (1 << 30))) for v in row]
        # Put the rounding residue on the centre tap so DC gain is exact.
        qi[taps // 2 - 1] += (1 << 30) - sum(qi)
        # Bound every partial sum, including a full-scale worst-case input.
        # This leaves room for tap truncation, TPDF and final rounding in Q29.
        assert sum(map(abs, qi)) < 3 * (1 << 30)
        q.append(qi)
    assert 0 < M <= 3*L and taps % 4 == 0
    return dict(rate=r, L=L, M=M, err=err, taps=taps, fpass=fpass,
                fstop=fstop, coef=q)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "..", "engine", "src_tables.c")
    tables = [gen_table(r) for r in RATES]
    with open(out, "w", newline="\n") as f:
        f.write("// Generated by tools/gen_src_tables.py. Do not edit.\n")
        f.write("// Output rate 33513982/704 Hz, Kaiser beta %.3f (%.0f dB).\n"
                % (BETA, A_DB))
        f.write("// Q30 coefficients, phases 0..L/2 (phase L-p = phase p reversed).\n")
        f.write("// Tables for the common rates fit the %d-byte ITCM buffer.\n\n" % TABLE_BYTES)
        f.write('#include "src_tables.h"\n\n')
        for t in tables:
            f.write("// %d Hz: L/M = %d/%d (%+.1f ppm), %d taps, pass %.0f Hz, stop %.0f Hz\n"
                    % (t["rate"], t["L"], t["M"], t["err"] * 1e6, t["taps"],
                       t["fpass"], t["fstop"]))
            f.write("static const int32_t coef_%d[%d] = {\n" % (t["rate"], (t["L"] // 2 + 1) * t["taps"]))
            for row in t["coef"]:
                f.write("    " + ", ".join(str(v) for v in row) + ",\n")
            f.write("};\n\n")
        f.write("const src_table_t src_tables[] = {\n")
        for t in tables:
            f.write("    { %d, %d, %d, %d, %d, %d, coef_%d },\n"
                    % (t["rate"], t["L"], t["M"], t["taps"], round(t["fpass"]),
                       round(t["fstop"]), t["rate"]))
        f.write("};\n\nconst int src_table_count = %d;\n" % len(tables))
    for t in tables:
        print("%6d Hz  L/M=%3d/%3d  %+6.1f ppm  taps=%2d  pass=%5.0f  stop=%5.0f"
              % (t["rate"], t["L"], t["M"], t["err"] * 1e6, t["taps"],
                 t["fpass"], t["fstop"]))


if __name__ == "__main__":
    main()
