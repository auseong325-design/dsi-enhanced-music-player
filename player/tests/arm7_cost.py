"""ARM7TDMI core instruction cost for the test packet. Not wall time.

ARM DDI 0210C, Instruction speed summary (S=N=I=1 here). Read condition
flags and the actual Rs multiplier operand before each ARM instruction.
No bus wait states, interrupt, DMA or endpoint servicing cost is included.
"""
from collections import Counter
from pathlib import Path
import re
import sys


def condition(cond, psr):
    n, z, c, v = [(psr >> i) & 1 for i in (31, 30, 29, 28)]
    return (z, not z, c, not c, n, not n, v, not v, c and not z, not c or z,
            n == v, n != v, not z and n == v, z or n != v, True, False)[cond]


def cost(word, op, regs, psr):
    cond = word >> 28
    if not condition(cond, psr):
        return 1
    if cond != 14:
        op = op[:-2]
    if op in ("b", "bl", "bx"):
        return 3
    if op.startswith("ldm") or op == "pop":
        return (word & 65535).bit_count() + 2 + (2 if word & 0x8000 else 0)
    if op.startswith("stm") or op == "push":
        return (word & 65535).bit_count() + 1
    if op.startswith("ldr"):
        return 3 + (2 if (word >> 12) & 15 == 15 else 0)
    if op.startswith("str"):
        return 2
    if op in ("mla", "smlal", "mul", "smull"):
        x = regs[(word >> 8) & 15]
        m = next(k for k in (1, 2, 3, 4) if x >> (8*k) in (0, 0xffffffff >> (8*k)))
        return m + {"mla": 2, "smlal": 3, "mul": 1, "smull": 2}[op]
    if op not in ("add", "adc", "adds", "and", "ands", "asr", "asrs", "bic", "cmn", "cmp", "eor",
                  "lsl", "lsls", "lsr", "lsrs", "mov", "movs", "mvn", "orr", "rsb", "rsbs", "sbc", "sub",
                  "subs", "teq", "tst", "ror"):
        raise ValueError(op)
    return 1 + int(not (word & (1<<25)) and word & 16 != 0)


def stats(image, trace):
    symbols = {}
    for line in Path(image).read_text().splitlines():
        m = re.match(r"\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+([a-z]+)", line)
        if m:
            symbols[int(m[1], 16)] = (int(m[2], 16), m[3])
    groups = []
    inside = False
    with open(trace) as f:
        for line in f:
            if not line.startswith("Trace "):
                continue
            active = line.rstrip().endswith((" mirror_render", " mirror_fir", " mirror_copy"))
            if active and not inside:
                groups.append(Counter())
            inside = active
            if not active:
                continue
            regs = [int(v[4:], 16) for _ in range(4) for v in next(f).split()]
            assert len(regs) == 16
            psr = int(next(f)[4:12], 16)
            word, op = symbols[regs[15]]
            g = groups[-1]
            g["count"] += 1
            g["cost"] += cost(word, op, regs, psr)
            g[op] += 1
    return groups


if __name__ == "__main__":
    groups = stats(*sys.argv[1:])
    assert len(groups) == 48, len(groups)
    for i, mode in enumerate(("steady", "startup", "overload")):
        batch = groups[i*16:i*16+16]
        counts = [g["count"] for g in batch]
        cycles = [g["cost"] for g in batch]
        assert min(counts) > 6000 and max(counts) < 10000, counts
        assert min(cycles) > 20000 and max(cycles) < 26000, cycles
        print(f"ARM7 {mode}: {min(counts)}..{max(counts)} guest instructions, "
              f"core estimate {min(cycles)}..{max(cycles)} cycles/packet")
    print("Model assumes unit S/N/I. Excludes IRQ, memory stalls, DMA and USB service.")
