"""Make the DSpico stereo mirror's fractional-delay bank (48 kHz USB).

Only the middle 12 taps need a slope within each interval. Fit their
derivative to the desired complex response. Keep the nearly stationary
outer taps narrow so the ARM7 can accumulate them with 32-bit MLA.
"""
import os
from pathlib import Path

os.environ["OPENBLAS_NUM_THREADS"] = "1"
import numpy as np

taps = 28
core = 12
intervals = 256
scale = 1 << 30
shift = 12  # Q18 wings, Q30 centre
span = 65536 // intervals
lo = (taps - core) // 2
hi = lo + core
t = np.arange(1 - taps//2, taps//2 + 1)
phases = (np.arange(intervals//2) + .5) / intervals
omega = np.linspace(0, 2*np.pi*20030*704/33513982, 1025)
samples = np.exp(1j*omega[:, None]*t)
delay = np.exp(1j*omega[:, None]*phases)
priority = 3 - 2*np.clip((omega/omega[-1] - .4)/.6, 0, 1)


def fit(basis, target, dc):
    """Iteratively reweighted least squares, with a DC constraint."""
    n = basis.shape[1]
    weight = priority**2
    for _ in range(12):
        a = basis.conj().T * weight
        m = np.block([[(a @ basis).real, np.ones((n, 1))],
                      [np.ones((1, n)), np.zeros((1, 1))]])
        rhs = np.vstack([(a @ target).real, np.full((1, len(phases)), dc)])
        c = np.linalg.solve(m, rhs)[:-1]
        err = abs(basis @ c - target).max(axis=1) * priority
        weight *= np.maximum(1e-5, err / err.max())**.8
        weight /= weight.max()
    return c


def rounded(values, target):
    q = np.rint(values).astype(np.int64)
    while q.sum() != target:
        sign = 1 if q.sum() < target else -1
        q[np.argmax(sign * (values - q))] += sign
    return q


mid = fit(samples, delay, 1)
derivative = fit(samples[:, lo:hi], (1j*omega)[:, None]*delay, 0)
bank = []
maximum = 0.
freq = np.linspace(0, 2*np.pi*20002.5*704/33513982, 2049)
basis = np.exp(1j * freq[:, None] * t)
offsets = np.arange(-span//2, span//2 + 1, 8)
for i, phase in enumerate(phases):
    wings = np.rint(mid[np.r_[0:lo, hi:taps], i] * (scale >> shift)).astype(np.int64)
    base = rounded(mid[lo:hi, i]*scale, scale - (wings.sum() << shift))
    slope = rounded(derivative[:, i] * (scale/65536), 0)
    # Bound every partial sum for any int16 input, including the rounding
    # offset. The affine centre's absolute sum is largest at an endpoint.
    assert sum(abs(wings))*32768 + (scale >> (shift+1)) < 2**31
    for part in (-span//2, span//2):
        centre = base + slope*part
        assert centre.sum() + (wings.sum() << shift) == scale
        assert max(abs(centre)) < 2**31 and max(abs(slope*part)) < 2**31
        assert sum(abs(centre)) + (sum(abs(wings)) << shift) < 3*scale
    bank.append(np.r_[wings, np.stack([base, slope], axis=1).reshape(-1)])
    c = np.tile(np.r_[wings[:lo] << shift, base, wings[lo:] << shift], (len(offsets), 1))
    c[:, lo:hi] += slope * offsets[:, None]
    ideal = np.exp(1j * freq[:, None] * (phase + offsets / 65536))
    maximum = max(maximum, np.max(abs(basis @ (c.T / scale) - ideal)))
assert maximum < 0.00056, maximum
output = Path(__file__).resolve().parents[2] / "build/usb_taps.h"
output.parent.mkdir(exist_ok=True, parents=True)
output.write_text(f"#define TAPS {taps}\n#define INTERVALS {intervals}\n"
                  f"#define CORE_TAPS {core}\n#define WING_SHIFT {shift}\n"
                  "static const int32_t bank[INTERVALS/2][TAPS+CORE_TAPS] = {\n" +
                  "".join("    {" + ",".join(map(str, row)) + "},\n" for row in bank) +
                  "};\n", encoding="ascii")
print(f"USB FIR: {taps} taps, Q16 positions, {np.size(bank)*4} bytes, "
      f"worst complex error on grid {maximum:.7f}")
