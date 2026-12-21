"""Put only the optional ARM9 networking libraries into BlocksDS TWL sections.

The SDK linker collects *.twl* input *members*. Keep the original object
contents and order, including both pairs of equal member names in libdswifi9.
Use an isolated build directory, never touch the installed SDK.
"""
from collections import Counter
from pathlib import Path
import os
import subprocess
import tempfile

ar = Path(os.environ["WONDERFUL_TOOLCHAIN"]) / "toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-ar"
build = Path("player/build/tls/library").resolve()
wifi = Path(os.environ["BLOCKSDS"]) / "libs/dswifi/lib/libdswifi9.a"
for src in [wifi, *(build / f"libmbed{lib}.a" for lib in ("tls","x509","crypto"))]:
    names = subprocess.check_output([ar, "t", src], text=True).splitlines()
    totals = Counter(names)
    seen = Counter()
    dest = build / (src.stem + "-twl.a")
    if not names or any(Path(n).name != n or not n.endswith(".o") for n in names):
        raise ValueError(f"unexpected archive members in {src.name}")
    with tempfile.TemporaryDirectory(dir=build) as stage:
        subprocess.run([ar, "x", src], cwd=stage, check=True)
        renamed = []
        for i, name in enumerate(names):
            seen[name] += 1
            if totals[name] > 1:
                subprocess.run([ar, "xN", str(seen[name]), src, name], cwd=stage, check=True)
            item = f"{i:03d}-{name}.twl.o"
            (Path(stage) / name).rename(Path(stage) / item)
            renamed.append(item)
        subprocess.run([ar, "rcsD", dest, *renamed], cwd=stage, check=True)
        assert subprocess.check_output([ar, "t", dest], text=True).splitlines() == renamed
