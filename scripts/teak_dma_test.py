"""Accept the BlocksDS DMA start command in a *temporary test* core only."""
from pathlib import Path
import sys

# Both build scripts extract pinned archives, never edit a source checkout.
root = Path.cwd().resolve()
if not root.name.startswith(("dsimusic.melon.", "dsimusic.lab.")):
    raise SystemExit("Expected an isolated test directory")
header = (root / sys.argv[1] / "src/dma.h").resolve()
if not header.is_relative_to(root):
    raise SystemExit("Expected a local Teakra archive")
source = header.read_text(encoding="utf8")
needle = "if (value == 0x40C0)"
if source.count(needle) != 1:
    raise SystemExit("Teakra DMA start check changed")
header.write_text(source.replace(needle, "if (value == 0x40C0 || value == 0x4000)"), encoding="utf8")
