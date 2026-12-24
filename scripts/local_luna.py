"""Copy a local XP extraction next to a private player. Never part of the standard ZIP."""
from pathlib import Path
import hashlib
import sys

NAMES = ("FRAMECAPTION FRAMEBOTTOM FRAMELEFT FRAMERIGHT BUTTON TABITEM CAPTIONBUTTON CLOSEBUTTON "
         "CLOSEGLYPH9 MINIMIZEGLYPH9 MAXIMIZEGLYPH9 RESTOREGLYPH9").split()

def install(root, folder):
    files = [root / "files/bliss.jpg",
             *(root / "res/luna" / f"BITMAP_BLUE_{key}_BMP.bmp" for key in NAMES)]
    blobs = {p.name: p.read_bytes() for p in files}
    for size in (16,32):
        for icon in (225,237,4,227,19,239,16,18,38,240,22,15):
            path=root / f"icons/shell32_{size}/ICO_{icon}.png"
            blobs[f"shell{size}_{icon}.png"]=path.read_bytes()
    folder.mkdir(parents=True, exist_ok=True)
    for name, data in blobs.items():
        (folder / name).write_bytes(data)
    sums = "".join(f"{hashlib.sha256(b).hexdigest()}  {n}\n" for n, b in blobs.items())
    (folder / "SOURCE.txt").write_text(
        "Microsoft Windows XP Professional K SP3, local extraction.\n"
        "Bliss.jpg, Shell32 icons and Luna.msstyles, Blue / NormalSize. For local use.\n"+sums,
        encoding="utf8")
    for name, data in blobs.items():
        if (folder/name).read_bytes()!=data:
            raise SystemExit(name)
    print(f"Verified {len(blobs)} XP resources in {folder}")


def handheld(root, output):
    from PIL import Image
    sys.path.insert(0,str(Path(__file__).resolve().parents[1] / "player/tools"))
    from make_theme import build_pocket, pocket
    from pocket import west
    with Image.open(root/"files/bliss.jpg") as image:
        west.local_wallpaper=image.convert("RGBA")
    try:
        build_pocket(pocket.STYLES["luna"],output)
    finally:
        west.local_wallpaper=None


if __name__ == "__main__":
    install(Path(sys.argv[1]), Path(sys.argv[2]) / "LunaXP")
    if len(sys.argv)>3:
        handheld(Path(sys.argv[1]),Path(sys.argv[3]))
