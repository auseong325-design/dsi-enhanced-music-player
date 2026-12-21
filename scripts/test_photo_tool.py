"""Exercise photo and CBZ import of the packaged converter or the source CLI on synthetic inputs."""
import argparse
import hashlib
import io
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib
from base64 import b85decode

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).parent))
from prepare_media import COMIC, PHOTO, VIDEO, ffmpeg_still, fit_photo, heif_picture  # noqa: E402

COLORS = ["#d02020", "#20a040", "#2040d0", "#d0a020", "#a020a0"]

# A phone-style HEIC made once with pillow-heif 1.9.0 (libheif 1.23.7, x265): two
# 512x512 HEVC grid tiles stored 1024x512, irot 90 and EXIF orientation 6, a Display
# P3 ICC profile (gamma 2.2) and no nclx box. Shown upright 512x1024: red top with a
# white corner at the top right, blue bottom. sRGB red is stored as P3 (233, 53, 40),
# so a decoder that drops the ICC profile turns the red visibly duller.
PHONE_HEIC = (
    "c-pO1Yfuwc6h6BfNf5+GP>PRM#9C3}NO5F@f<X`;g_dG$6-"
    "9+SVB0*FB|H?w@DS9|8I^HNMMtFIfYoBP*Z~xxB4fo@6{FG^Q42Uq)Y7Vy0k(HHgon*c|MbkgbHDrDv*(_B?m2q_V6sBHkxG"
    "!0Qb3|26+SFhk+BK@!lIIEW5FsO2{I+!kAWhkT6jmskg`~o#CU+S^9`g@BgGI16$1}2!20!Uqrj>Lz#D7h@S8wbk;9__y=L?"
    "^C;XZLZaV65B&k+d4WK?AP2_mL{dk&`!4MK-w@OHn`V1!tdn7WpIE~~CyHKQ7W%C(7LsB$_#_c2})gaE5Orqp4-"
    "~hLG8nPFH5l9Vob1TuWpr^O13t%*{0a<xZj5%Wr!zvK02En%IYFr$P7H2QQuy<C9csS@*t4sDCXlwB(GUx!Db?icJ9Mb29V("
    "00Tabo1&WvNC<Q?v%Tjh$6%)N*_bx=gi}j#{#4>Z;YzQ-"
    "@wutTc&=SP>>+F{{h=;aB;_XpQu3(ZARJQygXTBsQ5|p}tN^(I_XdNQ6hGYAF`4Wn)Jprx0cX<r;6rxh#&eVm+rLi3&mZIC~"
    "TELvY*>+`ktqM5HhL@1m8bafvQMeK3xL@fqZD%m9IP48zn6a?5K0ew>evUNy+g3;-"
    "DG1aP@ZnoOtIY67?VJ|w4bTTYFk$TX5Wpg<sC<4e*SEn6lZl9b9;odha7Y%7rmI4_&vjR3+r0L&t3xx!YVGEx=K6$8%InTu4"
    "0qSs%Wgi*!SFMf3<R^eFhII-*{CN7hBd2F3mYF=1>w)1-RgsS^qYZGo&Fnza6M>FS-chnVQ2QSt!hq@;EnuBiuhJiyQ>r15J"
    "J6`9r8sf_kaSx_TnC-"
    "87)ZA1q*yNW;@Q>f}_HN4dO1&UIeD_3g#)FV7V?+Aln7L0|w*@qOzqunQz?5Qo9==&kJMmi1eL#6OX06b=zvx|-"
    "x5N2Zva6rvDKWkv{mQPm9aV1r#$Clt<ujIVE)vXfS?GSk_sR6NCP%}KhEIi(tNUWwJ1YE_bnkDiYpV>(Dq$FXp}{c1fQ3OLa"
    "uWMF851o{WtcYXZ>GD%oZofF`(l^m=!4L_+9Tfa0@_r4%q8l=?F{MC4Li3cW}I5TG5StrRn7Iq7ccKBJ6(A#N$BPO$?{sKoL"
    "R!)BYhzOD}FDbp63{QEa9)8$9&ds_om{D?X<qT<7j%L@U@_0zNLQO$orNX+3PDs`jEXrwWIReAX;sTDo*i;Uh-"
    "Szq&1mqOyS>b`r4^cKQgmp-VA>#==~aX+vGVv_^rNHTAjWBr#+eGz-Or~Z$EeV$`V|q@tJh9>1~nFGx2P0{XvUk<ZgY$<2ju"
    "l^ZsxTq<F1!|BQ+?DKp0PmMbqz-t+pEGBC|2qgR@Dg_r1bZ&Yr<F?09IGM#xE*{-?sk=U<Ln(Z5!n0_tzz}|(0va-"
    "X%QGGrowZDdWdwDvz>GE9gDdG43V)%zn5|`QyzbsRWdP>8l@mEGEw~4aO6@I&pkw8UrexKihCtCiL-"
    "R>t_PYd6aJGdzy0zPHWrV-nC`u=|!Y!MfLx7br>n{!Q6ls{~4ZH@_cNGR3WVTs4~zF&p1+{oqg#4{6OR!Vdp3zF9}eWxD2+)"
    "}ToV=4@X_;Wj7%rmBCp1XSK0l)+?c!@F2RZ&avTVFR+5a=ao2PeaTRm`mbfC1;J!*}EDw08m^@OAcRo~u1JNo?<A&2~tad+Z"
    "}=eW)TLU>5hDV%RvYu2C6U3;rJ{$nop"
)


def art(size=(160, 120), color="#2a6fb0"):
    pic = Image.new("RGB", size, color)
    draw = ImageDraw.Draw(pic)
    draw.rectangle((size[0]//4, size[1]//4, size[0]*3//4, size[1]*3//4), fill="white")
    draw.line((0, 0, size[0]-1, size[1]-1), fill="black", width=3)
    return pic


def fixtures(root):
    pic = art()
    saves = {
        "Plain.jpg": ("JPEG", "RGB"), "Jfif.jfif": ("JPEG", "RGB"), "Lossless.png": ("PNG", "RGB"),
        "Web.webp": ("WEBP", "RGB"), "Phone.avif": ("AVIF", "RGB"), "Scan.tif": ("TIFF", "RGB"),
        "Paint.bmp": ("BMP", "RGB"), "Old.tga": ("TGA", "RGB"), "Dos.pcx": ("PCX", "RGB"),
        "Quite.qoi": ("QOI", "RGB"), "Pixmap.ppm": ("PPM", "RGB"), "Grey.pgm": ("PPM", "L"),
        "Mono.pbm": ("PPM", "1"), "Any.pnm": ("PPM", "RGB"), "Icon.ico": ("ICO", "RGBA"),
        "Mac.icns": ("ICNS", "RGBA"), "Jpeg2000.jp2": ("JPEG2000", "RGB"),
        "Code.j2k": ("JPEG2000", "RGB"), "Frame.jpf": ("JPEG2000", "RGB"),
        "Texture.dds": ("DDS", "RGBA"), "Bits.xbm": ("XBM", "1"), "Silicon.sgi": ("SGI", "RGB"),
        "Sun.ras": None, "Psd.psd": None, "Xpm.xpm": None,
        "Deep.png": ("PNG", "I"), "Cmyk.jpg": ("JPEG", "CMYK"), "Palette.gif.png": ("PNG", "P"),
    }
    for name, how in saves.items():
        if how is None:
            continue
        fmt, mode = how
        im = pic.convert(mode) if mode != "I" else pic.convert("I").point(lambda v: v * 257).convert("I;16")
        im.save(root / name, fmt)
    # PSD and XPM have no Pillow writers: keep the smallest valid files.
    (root / "Xpm.xpm").write_bytes(b'/* XPM */\nstatic char *x[] = {\n"4 2 2 1",\n". c #FF0000",\n"# c #0000FF",\n'
                                   b'"..##",\n"##..",\n};\n')
    psd = struct.pack(">4sH6xHIIHH", b"8BPS", 1, 3, 4, 8, 8, 3) + struct.pack(">III", 0, 0, 0)
    (root / "Psd.psd").write_bytes(psd + struct.pack(">H", 0) + bytes([200]*32 + [40]*32 + [40]*32))
    # Sun raster, 24-bit standard type, rows padded to 16 bits.
    raw = b"".join(bytes(pic.getpixel((x, y))[::-1]) for y in range(pic.height) for x in range(pic.width))
    (root / "Sun.ras").write_bytes(struct.pack(">8I", 0x59A66A95, 160, 120, 24, len(raw), 1, 0, 0) + raw)
    # EXIF 6: the stored 200x100 picture is shown 100x200, red on top.
    side = Image.new("RGB", (200, 100), "blue")
    side.paste("red", (0, 0, 100, 100))
    exif = Image.Exif()
    exif[0x0112] = 6
    side.save(root / "Rotated.jpg", exif=exif.tobytes(), quality=95)
    # Transparent corners must become white.
    clear = Image.new("RGBA", (64, 48), (0, 0, 0, 0))
    ImageDraw.Draw(clear).ellipse((16, 8, 48, 40), fill=(0, 0, 0, 255))
    clear.save(root / "Alpha.png")
    # Three TIFF pages and a two-picture MPO.
    pages = [Image.new("RGB", (120, 90), c) for c in COLORS[:3]]
    pages[0].save(root / "Multi.tiff", save_all=True, append_images=pages[1:])
    pages[0].save(root / "Stereo.mpo", "MPO", save_all=True, append_images=pages[1:2])
    # A tiny pixel-art picture is enlarged with whole pixels first.
    Image.new("RGB", (8, 6), "black").save(root / "Tiny.png")
    # Comic book: natural order 1, 2, 10; hidden, text and folders ignored.
    with zipfile.ZipFile(root / "Comic.cbz", "x", zipfile.ZIP_DEFLATED) as z:
        for member, color, fmt in (("p10.png", COLORS[2], "PNG"), ("ch/p2.webp", COLORS[1], "WEBP"),
                                   ("p1.jpg", COLORS[0], "JPEG"), ("../escape.png", COLORS[3], "PNG")):
            data = io.BytesIO()
            Image.new("RGB", (300, 400), color).save(data, fmt)
            z.writestr(member, data.getvalue())
        z.writestr("__MACOSX/._p1.jpg", b"junk")
        z.writestr(".hidden.png", b"junk")
        z.writestr("readme.txt", b"text")
        z.writestr("folder/", b"")
    # GIF and APNG stay video inputs.
    frames = [Image.new("RGB", (64, 48), c) for c in COLORS[:3]]
    frames[0].save(root / "Anim.gif", save_all=True, append_images=frames[1:], duration=100, loop=0)
    frames[0].save(root / "Moving.apng", save_all=True, append_images=frames[1:], duration=100)
    (root / "Camera.heic").write_bytes(zlib.decompress(b85decode("".join(PHONE_HEIC))))
    # Unreadable HEIC must fail with a clear message.
    (root / "Broken.heic").write_bytes(b"\0\0\0\x18ftypheic" + bytes(64))


def read_pages(path):
    data = path.read_bytes()
    magic, version, count, end = struct.unpack_from("<4sIII", data)
    assert (magic, version, end) == (b"DSPG", 2, len(data)), path
    pages = []
    for page in range(count):
        layers = []
        for level in range(3):
            table, w, h = struct.unpack_from("<IHH", data, 16 + 24*page + 8*level)
            assert w % 4 == 0 and h % 4 == 0 or level < 2
            assert 0 < w <= 256 << level and 0 < h <= 384 << level, (path, w, h)
            tiles = []
            for tile in range(((w+255)//256) * ((h+191)//192)):
                offset, length = struct.unpack_from("<II", data, table + 8*tile)
                assert data[offset:offset+2] == b"\xff\xd8" and data[offset+length-2:offset+length] == b"\xff\xd9"
                tiles.append(data[offset:offset+length])
            layers.append((w, h, tiles))
        pages.append(layers)
    return pages


def overview(layers):
    """Rebuild the 1/4 layer (the whole-screen view) as a picture."""
    w, h, tiles = layers[0]
    pic = Image.new("RGB", (w, h))
    for i, tile in enumerate(tiles):
        x, y = i % ((w+255)//256), i // ((w+255)//256)
        pic.paste(Image.open(io.BytesIO(tile)).convert("RGB"), (x*256, y*192))
    return pic


def near(rgb, hexcolor, tol=40):
    want = Image.new("RGB", (1, 1), hexcolor).getpixel((0, 0))
    return all(abs(a-b) <= tol for a, b in zip(rgb, want))


def check_phone(view, icc=True):
    """Camera.heic upright at 1:2: tiles joined, turned once, P3 converted to sRGB."""
    w, h = view.size
    assert abs(w * 2 - h) <= 2, view.size
    top, corner, bottom = (view.getpixel((w*3//16, h*3//16)), view.getpixel((w*15//16, h//32)),
                           view.getpixel((w*3//16, h*13//16)))
    assert near(corner, "white", 24) and near(bottom, "blue", 24), (corner, bottom)
    # Without the ICC profile the stored P3 numbers show as they are.
    assert near(top, "red" if icc else "#e93528", 16), f"top {top}: ICC profile ignored?" if icc else top


def test(cmd, root):
    sources = sorted(p for p in root.iterdir() if p.is_file())
    before = {p: hashlib.sha256(p.read_bytes()).digest() for p in sources}
    convert = [p for p in sources if p.name != "Broken.heic"]
    subprocess.run([*cmd, "--no-pause", *map(str, convert)], check=True)
    out = root / "DSi Media"
    for src in convert:
        if src.suffix in (".gif", ".apng"):
            assert (out / (src.stem + ".avi")).read_bytes()[:4] == b"RIFF"
            assert not (out / (src.stem + ".dspg")).exists()
            continue
        pages = read_pages(out / (src.stem + ".dspg"))
        w, h, _ = pages[0][2]
        assert w == 1024 or h >= 1532, (src.name, w, h)
    # Aspect ratio: 4:3 pictures fill the 256x192 overview exactly.
    assert [layer[:2] for layer in read_pages(out / "Plain.dspg")[0]] == [(256, 192), (512, 384), (1024, 768)]
    assert read_pages(out / "Tiny.dspg")[0][2][:2] == (1024, 768)
    rot = read_pages(out / "Rotated.dspg")[0]
    assert rot[2][:2] == (768, 1536), rot[2][:2]
    view = overview(rot)
    assert near(view.getpixel((96, 60)), "red") and near(view.getpixel((96, 320)), "blue")
    phone = read_pages(out / "Camera.dspg")[0]
    assert phone[2][:2] == (768, 1536), phone[2][:2]
    check_phone(overview(phone))
    alpha = overview(read_pages(out / "Alpha.dspg")[0])
    assert near(alpha.getpixel((4, 4)), "white", 12) and near(alpha.getpixel((128, 96)), "black", 30)
    for name, count in (("Multi", 3), ("Stereo", 2)):
        pages = read_pages(out / (name + ".dspg"))
        assert len(pages) == count, (name, len(pages))
        assert all(near(overview(p).getpixel((128, 96)), c) for p, c in zip(pages, COLORS))
    comic = read_pages(out / "Comic.dspg")
    # Order: ch/p2.webp, p1.jpg, p10.png. Hidden, junk and ../ members are skipped.
    assert len(comic) == 3 and all(p[2][1] == 1368 for p in comic), [p[2][:2] for p in comic]
    got = [overview(p).getpixel((overview(p).width//2, 96)) for p in comic]
    assert [near(c, x) for c, x in zip(got, [COLORS[1], COLORS[0], COLORS[2]])] == [True]*3, got
    assert not (root.parent / "escape.png").exists() and not (out / "escape.png").exists()
    assert not any(p.name.startswith(".prepare-") for p in out.iterdir())
    # Unsupported HEIC fails clearly; existing outputs are never replaced.
    run = subprocess.run([*cmd, "--no-pause", str(root / "Broken.heic")], capture_output=True,
                         text=True, encoding="utf-8", errors="replace")
    assert run.returncode != 0 and "HEIC" in run.stderr, run.stderr
    assert not (out / "Broken.dspg").exists()
    old = (out / "Plain.dspg").read_bytes()
    assert subprocess.run([*cmd, "--no-pause", str(root / "Plain.jpg")], capture_output=True).returncode != 0
    assert (out / "Plain.dspg").read_bytes() == old
    assert before == {p: hashlib.sha256(p.read_bytes()).digest() for p in sources}
    print(f"Photo PASS: {len(convert)} inputs, {len(set(p.suffix for p in convert))} suffixes, "
          "EXIF turn, phone HEIC grid/irot/ICC, alpha on white, multi-page TIFF/MPO, CBZ natural order, "
          "GIF/APNG still video, HEIC refusal, originals and existing output intact")


def test_inline(root):
    """Checks that need no CLI: decoding limits and the FFmpeg still route."""
    big = Image.new("1", (12000, 9000))
    try:
        fit_photo(big)
        raise AssertionError("100 MP limit not enforced")
    except ValueError:
        pass
    still = root / "still-route"
    still.mkdir()
    art((320, 240)).save(still / "Route.avif")
    png = ffmpeg_still(still / "Route.avif", still)
    if png:
        with Image.open(png) as im:
            assert fit_photo(im).size == (1024, 768)
        print("FFmpeg still route PASS (AVIF stand-in for HEIF)")
    else:
        print("FFmpeg still route SKIPPED: local FFmpeg cannot decode AVIF")
    phone = root / "phone-route"
    phone.mkdir()
    (phone / "Phone.heic").write_bytes(zlib.decompress(b85decode("".join(PHONE_HEIC))))
    pic = heif_picture(phone / "Phone.heic")
    if pic:
        with pic:
            check_phone(fit_photo(pic))
        print("pillow-heif HEIC PASS (grid tiles, irot 90 once, P3 ICC to sRGB)")
    else:
        print("pillow-heif HEIC SKIPPED: not installed; FFmpeg fallback drops the ICC of grid HEIC")
    png = ffmpeg_still(phone / "Phone.heic", phone)
    assert png, "FFmpeg could not decode a grid HEIC"
    with Image.open(png) as im:
        check_phone(fit_photo(im), icc=False)
    print("FFmpeg HEIC fallback PASS (grid tiles, irot 90 once; colour without ICC)")
    assert not set(PHOTO) & set(VIDEO) and not set(COMIC) & set(VIDEO)
    assert "gif" in VIDEO and "apng" in VIDEO


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", type=Path)
    parser.add_argument("--fixtures", type=Path, help="Empty folder to keep inputs and outputs")
    opts = parser.parse_args()
    command = ([str(opts.exe.resolve())] if opts.exe
               else [sys.executable, str(Path(__file__).with_name("prepare_media.py"))])
    with tempfile.TemporaryDirectory() as scratch:
        base = opts.fixtures or Path(scratch)
        base.mkdir(parents=True, exist_ok=True)
        root = base / "inputs"
        root.mkdir()
        fixtures(root)
        test_inline(base)
        test(command, root)
