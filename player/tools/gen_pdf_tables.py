#!/usr/bin/env python3
"""Tables for rust/queue/src/pdf_names.rs.

usage: gen_pdf_tables.py GLYPHLIST SYMBOL ZDINGBAT FONTTOOLS_CFF OUT
  GLYPHLIST      glyphlist.txt of the Adobe Glyph List (BSD-3-Clause)
  SYMBOL         symbol.txt, ZDINGBAT zdingbat.txt (Unicode Consortium, Adobe)
  FONTTOOLS_CFF  any text with the CFF standard strings list of Adobe TN 5176,
                 appendix A (fontTools cffLib/__init__.py has it)
Only names of characters that the built-in fonts can show are kept.
"""
import ast, re, struct, sys, unicodedata
from pathlib import Path

glyphs, symbol, dingbat, cff, out = sys.argv[1:]
root = Path(__file__).resolve().parent.parent
data = (root / "arm9/data/font12.bin").read_bytes()
count, _, first = struct.unpack_from("<3I", data, 4)
shown = set(struct.unpack_from("<%dH" % count, data, first))

FOLD = {0x2010: "-", 0x2011: "-", 0x2012: "–", 0x2027: "·", 0x2044: "/", 0x2215: "/",
        0x2219: "·", 0x22c5: "·", 0x2217: "*", 0x2610: "□", 0x2611: "■", 0x2612: "■",
        0x2713: "√", 0x2714: "√", 0x2717: "×", 0x2718: "×", 0x27a2: "▶", 0x25b8: "▶",
        0x2794: "→", 0x27a4: "▶", 0x2756: "◆", 0x25e6: "◦", 0x29bf: "◎", 0x2b1b: "■",
        0x2b1c: "□", 0x25fb: "□", 0x25fc: "■", 0x25fd: "□", 0x25fe: "■", 0x274f: "□",
        0x2751: "□", 0x2752: "□", 0x25cf: "●", 0x2b24: "●", 0x26ab: "●", 0x26aa: "○",
        0x2032: "′", 0x2033: "″", 0x2061: "", 0x2062: "", 0x2063: "", 0x2064: "",
        0x2223: "|", 0x2225: "∥", 0x2212: "−", 0x2013: "–", 0x2014: "—", 0x2015: "―",
        0x2043: "-", 0x2045: "[", 0x2046: "]", 0x27e8: "<", 0x27e9: ">", 0x2329: "<",
        0x232a: ">", 0x2254: ":", 0x2264: "≤", 0x2265: "≥", 0x2a7d: "≤", 0x2a7e: "≥",
        0x2202: "∂", 0x2205: "ø", 0x2216: "\\", 0x223c: "~", 0x2245: "≒", 0x2248: "≒",
        0x2243: "≒", 0x27f6: "→", 0x27f5: "←", 0x27f9: "⇒", 0x27fa: "⇔", 0x27f7: "↔",
        0x21a6: "→", 0x21aa: "→", 0x21a9: "←", 0x2197: "↗", 0x2981: "·", 0x2713: "√",
        0x0131: "ı", 0x2126: "Ω", 0x2206: "Δ", 0x00b5: "μ", 0x03f5: "ε", 0x03d5: "φ",
        0x03d1: "θ", 0x03f1: "ρ", 0x03d6: "π", 0x03c2: "ς", 0x02c6: "^", 0x02dc: "~",
        0x0237: "j", 0x2018: "‘", 0x201b: "‘", 0x201f: "“", 0x2e3a: "—"}


def fold(c):
    """One character the fonts have, or 0."""
    if c in shown:
        return c
    if c in FOLD:
        return ord(FOLD[c]) if FOLD[c] and ord(FOLD[c]) in shown else 0
    base = unicodedata.normalize("NFKD", chr(c))
    keep = [ord(v) for v in base if not unicodedata.combining(v)]
    return keep[0] if len(keep) == 1 and keep[0] in shown else 0


names = {}
for line in open(glyphs, encoding="utf-8"):
    if line.startswith("#") or ";" not in line:
        continue
    name, value = line.strip().split(";")
    value = value.split()
    if len(value) != 1:
        continue
    c = int(value[0], 16)
    if 0xfb00 <= c <= 0xfb06 or fold(c) or c in (0xa0, 0xad):
        if 0x3040 <= c < 0x33ff or c >= 0xff00 or re.search("fullwidth|monospace|small|oldstyle|superior$|inferior$", name) and c > 0xe000:
            continue
        names[name.encode()] = c
for i, name in enumerate("ff ffi ffl fi fl".split()):
    names[name.encode()] = {"ff": 0xfb00, "fi": 0xfb01, "fl": 0xfb02, "ffi": 0xfb03, "ffl": 0xfb04}[name]
# Names of TeX and of common tools that the list does not have.
for name, c in {"dotlessj": "j", "visiblespace": " ", "nbspace": " ", "squaresolid": "■", "square": "□",
                "star": "★", "epsilon1": "ε", "phi1": "φ", "theta1": "θ", "rho1": "ρ", "sigma1": "ς",
                "arrowright": "→", "openbullet": "◦", "negationslash": "/", "mapsto": "→",
                "bardbl": "∥", "nonmarkingreturn": " ", "periodcentered": "·", "middot": "·",
                "angbracketleft": "<", "angbracketright": ">", "Delta": "Δ", "Omega": "Ω", "mu": "μ",
                "vextendsingle": "|", "slash": "/", "hyphen": "-", "minus": "−"}.items():
    names[name.encode()] = ord(c)
names.pop(b"controlSTX", None)
order = sorted(names)


def words(name, values, note):
    s = f"/// {note}\npub static {name}: [u16; {len(values)}] = [\n"
    for i in range(0, len(values), 12):
        s += "    " + " ".join("0x%04x," % v for v in values[i:i + 12]) + "\n"
    return s + "];\n"


def encoding(path):
    table = [0] * 256
    for line in open(path, encoding="utf-8"):
        if line.startswith("#") or not line.strip():
            continue
        c, code = line.split()[:2]
        c, code = int(c, 16), int(code, 16)
        if not table[code] and c < 0xf000:
            table[code] = fold(c) or c
    return table[32:]


def codepage(name):
    v = []
    for i in range(128, 256):
        try:
            v.append(ord(bytes([i]).decode(name)))
        except UnicodeDecodeError:
            v.append(0)
    return v


standard = ast.literal_eval(re.search(r"cffStandardStrings = (\[.*?\])", open(cff, encoding="utf-8").read(), re.S).group(1))
assert len(standard) == 391 and standard[1] == "space" and standard[390] == "Semibold"
sid = [names.get(n.encode(), 0) for n in standard]
# Adobe StandardEncoding: SIDs 1 to 95 are codes 32 to 126, the rest follows.
upper = {161: 96, 162: 97, 163: 98, 164: 99, 165: 100, 166: 101, 167: 102, 168: 103, 169: 104, 170: 105, 171: 106,
         172: 107, 173: 108, 174: 109, 175: 110, 177: 111, 178: 112, 179: 113, 180: 114, 182: 115, 183: 116, 184: 117,
         185: 118, 186: 119, 187: 120, 188: 121, 189: 122, 191: 123, 193: 124, 194: 125, 195: 126, 196: 127, 197: 128,
         198: 129, 199: 130, 200: 131, 202: 132, 203: 133, 205: 134, 206: 135, 207: 136, 208: 137, 225: 138, 227: 139,
         232: 140, 233: 141, 234: 142, 235: 143, 241: 144, 245: 145, 248: 146, 249: 147, 250: 148, 251: 149}
std = [names.get(standard[upper[i]].encode(), 0) if i in upper else 0 for i in range(128, 256)]
folds = []
for c in list(range(0x100, 0x180)) + list(range(0x1cd, 0x250)) + list(range(0x2b0, 0x400)) + list(range(0x1e00, 0x2c00)) + list(range(0xfe30, 0xfe70)):
    if c not in shown and fold(c):
        folds += [c, fold(c)]
radical = [ord(unicodedata.normalize("NFKC", chr(c))) for c in range(0x2f00, 0x2fd6)]
blob = b"".join(bytes([len(n)]) + n for n in order)
text = """// Generated by tools/gen_pdf_tables.py from the Adobe Glyph List and the
// Symbol and Zapf Dingbats mappings.
// Copyright 2002-2019 Adobe (http://www.adobe.com/). BSD-3-Clause, see
// THIRD_PARTY notices.
"""
text += "/// Glyph names in order, each behind its length.\npub static NAMES: [u8; %d] = *b\"" % len(blob)
line = 0
for c in blob:
    s = chr(c) if 32 < c < 127 and c not in b'"\\' else "\\x%02x" % c
    if line + len(s) > 92:
        text += "\\\n    "
        line = 4
    text += s
    line += len(s)
text += "\";\n"
text += words("VALUES", [names[n] for n in order], "Their characters.")
text += words("SID", sid, "CFF standard strings.")
text += words("STANDARD", std, "Adobe StandardEncoding from 128.")
text += words("WINDOWS", codepage("cp1252")[:32], "WinAnsiEncoding, 128 to 159.")
text += words("MAC", codepage("mac_roman"), "MacRomanEncoding from 128.")
text += words("SYMBOL", encoding(symbol), "Symbol from 32.")
text += words("DINGBATS", encoding(dingbat), "Zapf Dingbats from 32.")
text += words("FOLD", folds, "Pairs: a character the fonts do not have, and the nearest one.")
text += words("RADICAL", radical, "Kangxi radicals from U+2F00.")
Path(out).write_text(text, encoding="utf-8", newline="\n")
print(len(order), "names", len(blob), "bytes;", len(folds) // 2, "folds")
