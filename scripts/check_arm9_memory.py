#!/usr/bin/env python3
"""ARM9 ELF and GCC stack usage budgets. These are individual frames,
not a claim about the runtime high-water mark or the full call graph."""
from pathlib import Path
import os
import re
import subprocess
import sys

tool = Path(os.environ["WONDERFUL_TOOLCHAIN"]) / "toolchain/gcc-arm-none-eabi/bin"
base = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("player/build")
elf = base / "arm9.elf"


def run(exe, *args):
    return subprocess.check_output([tool / ("arm-none-eabi-" + exe), *args, elf], text=True)


symbols = {}
for line in run("nm", "--defined-only").splitlines():
    address, kind, *name = line.split(None, 2)
    if name:
        symbols[name[0]] = int(address, 16)

stack = symbols["__sp_usr"] - symbols["__sbss_end"]
itcm = symbols["__itcm_size"]
print(f"ARM9 DTCM user stack region {stack} bytes, ITCM {itcm}/32768")
if stack < 6144 or itcm > 32768:
    sys.exit("ARM9 link budget exceeded")

# GCC suffixes .isra.N/.constprop.N can differ between the .su and the ELF.
def canon(name):
    return re.split(r"\.(?:isra|constprop|part|cold|llvm)\b", name, maxsplit=1)[0]


live = {canon(name) for name in symbols}
records = []
for path in sorted((base / "arm9").rglob("*.su")):
    for line in path.read_text(encoding="utf8").splitlines():
        decl, size, style = line.split("\t")
        name = decl.split(":", 3)[-1]
        if canon(name) in live:
            records.append((int(size), name, style, decl.split(":", 1)[0]))
if len(records) < 80 or not any(r[1].startswith("drflac_open") for r in records):
    sys.exit("Incomplete stack usage data, check -fstack-usage and rebuild from source")
print(f"Linked C functions with GCC frame data: {len(records)}")
print("C frames, largest first (bytes, function, type, source)")
for record in sorted(records, key=lambda r: (-r[0], r[1])):
    print(*record)
if any(size > 2048 or style == "dynamic" for size, _, style, _ in records):
    sys.exit("Linked C function has a >2 KiB or unbounded stack frame")

# Count only immediate stack allocations in the straight-line ARM entry
# sequence. This deliberately excludes indirect calls, veneers and callees.
print("Rust entry prologues, observed bytes only (excludes callees and later allocations)")
entry = None
totals = {}
for line in run("objdump", "-d", "-C", "--no-show-raw-insn").splitlines():
    header = re.match(r"^[0-9a-f]+ <(.+)>:$", line)
    if header:
        name = header[1]
        entry = name if name.startswith(("music_", "mq_", "miniz_oxide::")) and name not in ("music_queue_path", "music_queue_replace") else None
        if entry:
            totals[entry] = 0
        continue
    if not entry:
        continue
    m = re.match(r"^\s*[0-9a-f]+:\s+([a-z.]+)\s*(.*)", line)
    if not m:
        continue
    op, operands = m.groups()
    if op == "push":
        totals[entry] += 4 * (1 + operands.split("}")[0].count(","))
    elif op == "sub" and (bytes_ := re.match(r"sp, sp, #(\d+)", operands)):
        totals[entry] += int(bytes_[1])
    elif op.startswith(("b", "pop", "svc")):
        entry = None
for name, size in sorted(totals.items()):
    print(size, name)
if len(totals) < 15 or "music_png" not in totals or any(n > 1024 for n in totals.values()):
    sys.exit("Review Rust prologue report")
print("ARM9 static memory budget PASS")
