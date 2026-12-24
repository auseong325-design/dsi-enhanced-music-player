#!/usr/bin/env python3
"""Every message of the decoders has Korean words in engine/reason.twl.c."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
table = re.findall(r'\{"([^"]+)", "([^"]+)"\}', (ROOT / "engine/reason.twl.c").read_text(encoding="utf-8"))
call = re.compile(r'(?:fail|message|refuse)\(\s*(?:s->)?\w+(?:->\w+)?,\s*(?:[^";]*?\?\s*)?"([^"]+)"(?:\s*:\s*"([^"]+)")?|'
                  r'->error\),\s*"([^"%]+)|return "([A-Z][^"]+)"')
said, missing = set(), []
for folder in ("formats.twl", "engine", "ntr/arm9/codecs.c"):
    path = ROOT / folder
    for f in [path] if path.is_file() else [p for p in path.rglob("*") if p.suffix in (".c", ".cpp") and "libxmp" not in p.parts]:
        for groups in call.findall(f.read_text(encoding="utf-8")):
            said |= {(g, f.name) for g in groups if " " in g}
for text, name in sorted(said):
    if not text.startswith("Missing ") and not any(key in text for key, _ in table):
        missing.append(f"{name}: {text}")
if len(said) < 60 or missing:
    sys.exit("Reason FAIL: " + "; ".join(missing or [f"only {len(said)} messages found"]))
print(f"Reason PASS: {len(said)} messages in Korean")
