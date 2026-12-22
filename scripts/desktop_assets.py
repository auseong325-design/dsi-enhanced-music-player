"""Bundle the very same DPAKs and four ADPCM cues per skin for the desktop."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import struct
import sys
import wave
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "player/tools"))
import chimes


def transport(name, add):
    # Run the original painters without their wallpaper. Subtracting a colour
    # from a flattened key loses the rim on striped and dithered backgrounds.
    import make_theme as art
    import pocket
    from PIL import Image, ImageFilter
    import numpy as np

    def save_hd(key, image):
        data = BytesIO()
        image.save(data, format="PNG", compress_level=3)
        add(f"{name}.hd.{key}", data.getvalue())

    def rgba(canvas):
        # Access the actual 4x paint surface before DS filtering and BGR555.
        return Image.fromarray(np.round(np.clip(canvas.px, 0, 1)*255).astype(np.uint8))

    style = pocket.STYLES.get(name)
    # The moving caps must not reveal a second, stationary cap underneath.
    if style:
        ground = style.sheet(256, 192, style.bg)
        pocket.wallpaper(ground, style, True)
        plate = pocket.pixels(ground.finish())
    else:
        t = getattr(art, name.upper())
        ground = art.background(t)
        if name == "tape":
            for i, color in enumerate(("#d64a27", "#e89727", "#597671")):
                for x in (0, 154):
                    ground.over(art.hexrgb(color), art.rrect(ground, x, 98+i*5, 102, 4, .1))
        plate = ground.down()
    add(name+".plate", art.to_bgr555(plate)[0][74:138].astype("<u2").tobytes())
    for kind in ("note", "folder"):
        image = pocket.sleeve(style, kind, 384) if style else rgba(art.cover_canvas(t, 96, kind))
        save_hd("art_" + kind, image.convert("RGB"))
    for key in ("icon_play", "icon_pause"):
        image = pocket.glyph(style, key == "icon_pause").im if style else rgba(art.glyph_canvas(t, key))
        save_hd(key, image)
    for w, h, base in art.BUTTONS:
        for on in (False, True):
            image = pocket.key(style, w, h, on).im if style else rgba(art.button_canvas(t, w, h, on, 6 if h >= 20 else 5))
            save_hd(base + ("_on" if on else "_off"), image)
    if style:
        active = style.sheet(63, 22)
        pocket.tab(active, style, 0, True)
        active = active.im
    else:
        active = rgba(art.tab_canvas(t))
    save_hd("tab_on", active)
    for part in ("top_now", "bot_play", "bot_flow"):
        if style:
            image = pocket.chrome_canvas(style, part, controls=False).im
        else:
            image = rgba(art.bot_play(t, controls=False) if part == "bot_play" else getattr(art, part)(t))
        if part == "bot_play":
            save_hd("tab_off", image.crop((0, 0, *active.size)))
            # Studio and Pop have DS decorations under the desktop volume labels.
            if name in ("studio", "pop"):
                strip = image.crop((90*4, 140*4, 166*4, 151*4))
                for x in (-62, 14, 166, 242):
                    image.paste(strip, (x*4, 140*4))
        # Two device pixels per DS pixel for the large backdrops. Keep intentional pixel grids.
        if image.width > 512:
            image = image.resize((512, 384), Image.Resampling.BOX)
        save_hd(part, image.convert("RGB"))
    for down in (False, True):
        if style:
            page = style.sheet(256, 192)
            pocket.play(page, style, down)
            for x, direction in ((44, -1), (212, 1)):
                pocket.skip(page, style, x, direction, down)
            sheet = page.finish()
        for i, (x, y, w, h) in enumerate(((12, 78, 64, 56), (97, 75, 62, 62), (180, 78, 64, 56))):
            if style:
                face = sheet.crop((x, y, x+w, y+h))
                detail = page.im.crop(tuple(v * page.s for v in (x, y, x+w, y+h)))
            else:
                c = art.patch_canvas(w, h)
                if i == 1:
                    art.lens(c, t, 31, 31, 29, pressed=down)
                else:
                    if down:
                        art.glossy_body(c, t, .5, 1.5, 63, 54, 12, t['btn'][::-1], t['btn_edge'], gloss=t['gloss']*.3)
                    else:
                        art.glossy_body(c, t, 0, 0, w, h, 12, t['btn'], t['btn_edge'])
                    art.skip_icon(c, t, 32, 28+down, i-1, t['icon'], emboss=not down)
                face = Image.fromarray(np.round(np.clip(c.down(), 0, 1)*255).astype(np.uint8))
                detail = rgba(c)
            save_hd(f"key{i}.{int(down)}", detail)
            if not down:
                mask = Image.new("L", (w+8, h+8))
                mask.paste(face.getchannel("A"), (4, 5))
                shadow = Image.new("RGBA", mask.size)
                shadow.putalpha(mask.filter(ImageFilter.GaussianBlur(1.6)).point(lambda a: a//4))
                stream = BytesIO()
                shadow.save(stream, format="PNG")
                add(f"{name}.shadow{i}", stream.getvalue())
            stream = BytesIO()
            face.save(stream, format="PNG")
            add(f"{name}.key{i}.{int(down)}", stream.getvalue())


def sleeve(pack):
    """Copy the original art_note sprite into a tiny one-entry DPAK for the rack."""
    for i in range(struct.unpack_from("<I", pack, 4)[0]):
        entry = pack[8 + i * 40:48 + i * 40]
        name, _, _, w, h, alpha, pos = struct.unpack("<24sHHHHB3xI", entry)
        if name.rstrip(b"\0") == b"art_note" and w == h == 96 and not alpha:
            return b"DPAK" + struct.pack("<I", 1) + entry[:36] + struct.pack("<I", 48) + pack[pos:pos+2*w*h]
    raise ValueError("missing opaque art_note sprite")


def icon(pack):
    # Use the actual 96 px Crystal record sleeve as a Windows icon.
    for entry in range(struct.unpack_from("<I", pack, 4)[0]):
        name, _, _, w, h, alpha, pos = struct.unpack_from("<24sHHHHB3xI", pack, 8+40*entry)
        if name.rstrip(b"\0") != b"art_note":
            continue
        assert w == h == 96 and not alpha
        bits = bytearray()
        for y in reversed(range(h)):
            for color in struct.unpack_from("<96H", pack, pos+2*w*y):
                bits.extend(((color >> 10 & 31)*255//31, (color >> 5 & 31)*255//31, (color & 31)*255//31, 255))
        dib = struct.pack("<IIIHHIIIIII", 40, w, h*2, 1, 32, 0, len(bits), 0, 0, 0, 0)
        dib += bits + bytes(w*h//8)
        return struct.pack("<HHHBBBBHHII", 0, 1, 1, w, h, 0, 0, 1, 32, len(dib), 22) + dib
    raise ValueError("missing Crystal cover")


def generate(out, music):
    names = (ROOT / "player/tools/themes.txt").read_text("ascii").splitlines()
    profiles = chimes.bank()
    hashes = {k:v for v,k in (s.split("  ", 1) for s in (music/"player-files.sha256").read_text().splitlines())}
    assert len(names) == len(set(names)) > 0 and set(names) == set(profiles)
    out.mkdir(exist_ok=True, parents=True)
    with ZipFile(out/"packs.zip", "w") as archive:
        def add(name, data):
            entry = ZipInfo(name)
            entry.create_system = 3
            archive.writestr(entry, data, compress_type=ZIP_DEFLATED)
        add("index", "\n".join(names).encode("ascii"))
        for name in names:
            for suffix in ("ini", "pak"):
                key = f"themes/{name}/theme.{suffix}"
                data = (music/key).read_bytes()
                if sha256(data).hexdigest() != hashes[key]:
                    raise ValueError(f"theme source mismatch: {key}")
                add(name+"."+suffix, data)
                if suffix == "pak":
                    transport(name, add)
                    cover = sleeve(data)
                    add(name+".sleeve", cover)
                    if name == "crystal":
                        (out/"cover.ico").write_bytes(icon(cover))
            for event, raw in profiles[name].items():
                pcm = chimes.decode(raw)
                buffer = BytesIO()
                with wave.open(buffer, "wb") as wav:
                    wav.setparams((1, 2, round(chimes.RATE), 0, "NONE", ""))
                    wav.writeframes(struct.pack(f"<{len(pcm)}h", *(int(x*.34) for x in pcm)))
                add(f"{name}.{event}.wav", buffer.getvalue())
    print(f"{len(names)} original packs and {sum(map(len, profiles.values()))} UI sounds", sha256((out/"packs.zip").read_bytes()).hexdigest())


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("out", type=Path)
    ap.add_argument("--music", type=Path, default=ROOT/"artifacts/music")
    args = ap.parse_args()
    generate(args.out, args.music)
