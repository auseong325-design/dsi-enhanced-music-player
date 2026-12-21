"""Original local demo media for the photo, reading and movie controls.

Run with Pillow and FFmpeg. The optional --base input preserves the previous
seven read-only examples, including the Korean PDF and its DSPG counterpart.
"""
import argparse
import hashlib
from io import BytesIO
import math
from pathlib import Path
import random
import subprocess
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED, ZIP_STORED

from PIL import Image, ImageDraw

BASE_SHA = "9e3819a399095c91d2aed25ae8adf55f0186c391643a5887de25d2227bbe2a1d"
ROOT = "DSi Music Samples/"
SKIES = [
    ("#1d3385", "#70cdc9", "#fff8c9", "#205993", "#108d9e", "#08335a"),
    ("#451e70", "#fc888b", "#ffe4a1", "#5b418e", "#a55b89", "#231d5b"),
    ("#070f36", "#477cca", "#ffebbc", "#15286a", "#203a73", "#080f2c"),
]


def blend(a, b, t):
    return tuple(round(x*(1-t)+y*t) for x, y in zip(bytes.fromhex(a[1:]), bytes.fromhex(b[1:])))


def harbor(w, h, phase, tick=0):
    """Render at native size in a square-pixel, per-layer scene."""
    top, sky, light, far, sea, ink = SKIES[phase]
    horizon = round(h*.58)
    k = min(w/240, h/180)
    rng = random.Random(521)
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        c = (blend(top, sky, (y/horizon)**.91) if y <= horizon
             else blend(sea, ink, (y-horizon)/(h-horizon)))
        d.line((0, y, w-1, y), fill=c)
    sx, sy = int(w*.31), int(h*(.28 if phase != 1 else .43))
    radius = max(6, int(k*(14 if phase == 2 else 20)))
    if phase == 2:
        for n in range(72):
            x, y = rng.randrange(w), rng.randrange(sy+radius)
            color = blend(top, light, .6+.3*math.sin(tick*math.pi/12+n))
            d.point((x, y), fill=color)
            if n%9 == 0:
                d.line((x-1, y, x+1, y), fill=color)
                d.line((x, y-1, x, y+1), fill=color)
    d.ellipse((sx-radius, sy-radius, sx+radius, sy+radius), fill=light)
    for i in range(15):
        x = rng.randrange(w)
        y = int(h*(.16+rng.random()*.31))
        d.line((x, y, x+int(k*rng.randrange(6, 41)), y), fill=blend(sky, light, .28))
    for scale, color in [(1.0, far), (.6, ink)]:
        path = [(x, horizon-int(k*scale*(11+5*math.cos(x/k*.075)+rng.random()*6)))
                for x in range(0, w+16, max(2, int(5*k)))]
        d.polygon([(0, horizon), *path, (w, horizon)], fill=color)
    for _ in range(550):
        x = rng.randrange(w)
        y = rng.randrange(horizon+2, h)
        dx = math.sin(y*.31+tick*math.pi/12)*k*2
        t = max(.0, 1-abs(x-sx+dx)/(radius*1.6))
        d.line((int(x+dx), y, int(x+dx+rng.randrange(1, 12)*k), y),
               fill=blend(sea, light, (.1+(.6*t))*rng.random()))
    # A striped tower on a breakwater.
    x, y = int(.75*w), horizon
    def poly(points, color):
        d.polygon([(round(x+a*k), round(y+b*k)) for a, b in points], fill=color)
    poly([(-29, 10), (-15, -4), (-6, -2), (7, -7), (18, 0), (34, 10)], ink)
    poly([(-8, -3), (-4, -45), (4, -45), (8, -3)], "#fff2cd")
    poly([(1, -3), (1, -45), (4, -45), (8, -3)], "#b1bdca")
    for j in (7, 27):
        a = 8-j*.10
        poly([(-a, -j), (a, -j), (a-1, -j-9), (1-a, -j-9)], "#df433f")
    poly([(-8, -42), (8, -42), (8, -45), (-8, -45)], ink)
    poly([(-5, -45), (5, -45), (5, -54), (-5, -54)], ink)
    poly([(-7, -53), (0, -60), (7, -53)], "#f6534e")
    poly([(-3, -46), (3, -46), (3, -52), (-3, -52)], light if tick%24<20 else "#e5754f")
    # Small ferry, with position and wake changing independently.
    x = int(w*(.08+.49*(tick%48)/48))
    y = int(horizon+(h-horizon)*.54+math.sin(tick*math.pi/6)*k)
    poly([(-23, -4), (20, -4), (14, 2), (-16, 2)], ink)
    poly([(-15, -4), (-13, -11), (9, -11), (13, -4)], "#f5eece")
    poly([(-8, -11), (-8, -15), (-4, -15), (-4, -11)], "#ee4744")
    for z in range(-10, 10, 4):
        poly([(z, -6), (z+2, -6), (z+2, -9), (z, -9)], "#264478")
    d.line((x-int(k*(35+tick%6)), y+int(k*3), x+int(16*k), y+int(k*3)), fill=light)
    return im


def encode(im, kind, **options):
    out = BytesIO()
    im.save(out, kind, **options)
    return out.getvalue()


def packed(files, store_first=False):
    out = BytesIO()
    with ZipFile(out, "w") as archive:
        for i, (path, content) in enumerate(files.items()):
            info = ZipInfo(path, (2026, 12, 21, 0, 0, 0))
            info.compress_type = ZIP_STORED if i == 0 and store_first else ZIP_DEFLATED
            archive.writestr(info, content)
    return out.getvalue()


CHAPTERS = [
    ("제1장 표를 파는 창구", [
        "항구에는 지금도 종이로 된 배표를 파는 창구가 하나 있다. 비가 오는 날이면 유리창 아래로 잔물이 줄지어 흐른다. 그 틈으로 내민 지폐는 반쯤 젖은 채 건너가고, 표는 늘 마른 채로 돌아왔다.",
        "“막배까지는 한 시간 남았어요.”",
        "창구 안쪽의 아저씨가 말했다. 나는 작은 가방에서 이어폰을 꺼냈다. 어제 넣어 둔 노래 열두 곡을 차례로 들으면 딱 그만큼 걸릴 거라고 생각했다.",
        "방파제 옆 벤치에 앉아 첫 곡을 틀었다. 오른쪽에서 피아노가 한 음씩 내려왔다. 왼쪽에는 아직 아무 소리도 없었다. 선착장에서 밧줄을 감던 아저씨가 큰 소리로 누군가를 불렀다. 그제야 왼쪽에서 조그만 북이 울렸다.",
        "가방 안에 넣어 뒀던 편지를 꺼냈다. 봉투 모서리에는 지난여름 이곳에서 산 등대 우표가 붙어 있었다. 편지를 쓸 때만 해도 이렇게 직접 가져다줄 줄은 몰랐다.",
        "노래가 두 곡 지나갔다. 시곗바늘이 여섯 시를 가리켰다. 하늘 뒤쪽에 아주 가는 주황색 선이 생겼다.",
    ]),
    ("제2장 창가의 빈자리", [
        "표에 적힌 자리는 열두 번째 줄 창가였다. 나는 옆 의자에 가방을 놓고 창문에 이마를 기댔다. 배가 조금씩 부두에서 멀어졌다.",
        "늘 바다 쪽에서 찍은 사진만 봐서 몰랐다. 마을 지붕 위로 해가 질 때면 언덕 전체가 잠깐씩 금빛으로 변했다. 문방구의 초록색 차양과 자전거 가게의 빨간 간판까지도.",
        "카메라를 꺼내 한 장 찍었다. 화면에는 창문에 비친 내 얼굴만 커다랗게 나왔다. 두 손을 둥글게 말아 렌즈 옆을 가리고 다시 찍었다.",
        "이번에는 등대가 들어왔다. 나는 사진을 두 번 확대했다. 손톱만 한 불빛 오른쪽에 누가 손을 흔드는 것 같은 하얀 점이 보였다.",
        "가장 좋아하는 곡이 시작됐다. 빈 옆자리에 이어폰 한쪽을 올려놓았다.",
    ]),
    ("제3장 두 번째 불빛", [
        "섬에 다다랐을 때에는 하늘에 별이 많았다. 선착장 입구에 서 있던 동생이 양손을 번쩍 들었다. 손에 작은 손전등을 하나씩 들고 있었다.",
        "“한 번 켜면 나고, 두 번 켜면 형이잖아.”",
        "어릴 때 우리 둘이 정한 약속이었다. 나는 카메라를 꺼내 방금 찍은 사진을 보여 주었다. 동생은 사진 속의 작은 점이 아마 갈매기일 거라고 했다.",
        "우리는 집으로 가는 길에 편지를 열었다. 그 안에는 지난해 여름의 사진이 한 장, 뒤에는 노래 열두 곡의 제목이 순서대로 적혀 있었다.",
        "동생이 이어폰 한쪽을 귀에 꽂았다. 우리는 첫 곡부터 다시 들었다.",
    ]),
]


def story():
    items = ["<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>"]
    spine, toc = [], []
    doc = ('<?xml version="1.0" encoding="UTF-8"?>'
           '<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops" lang="ko">'
           '<head><title>{}</title></head><body>{}</body></html>')
    files = {"mimetype": "application/epub+zip",
             "META-INF/container.xml": '<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container" '
                 'version="1.0"><rootfiles><rootfile full-path="Book/content.opf" '
                 'media-type="application/oebps-package+xml"/></rootfiles></container>'}
    for i, (title, paragraphs) in enumerate(CHAPTERS, 1):
        name = f"c{i}.xhtml"
        items.append(f'<item id="s{i}" href="{name}" media-type="application/xhtml+xml"/>')
        spine.append(f'<itemref idref="s{i}"/>')
        toc.append(f'<li><a href="{name}">{title}</a></li>')
        body = f"<h1>{title}</h1>" + "".join(f"<p>{p}</p>" for p in paragraphs)
        files["Book/"+name] = doc.format(title, body)
    files["Book/nav.xhtml"] = doc.format("목차", '<nav epub:type="toc"><ol>'+"".join(toc)+'</ol></nav>')
    files["Book/content.opf"] = (
        '<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="key">'
        '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>막배</dc:title>'
        '<dc:identifier id="key">urn:uuid:fc257dae-f672-4995-af3f-bcb8437ce868</dc:identifier>'
        '<dc:language>ko</dc:language><meta property="dcterms:modified">2026-12-21T00:00:00Z</meta>'
        '</metadata><manifest>' + "".join(items) + '</manifest><spine>' + "".join(spine) + '</spine></package>')
    return packed(files, store_first=True)


def short_movies():
    clips = {
        "13 출항.webm": ("libvpx", "libopus", ["-auto-alt-ref", "0", "-b:v", "180k"]),
        "14 항로.ts": ("libx264", "aac", ["-profile:v", "baseline", "-bf", "0", "-x264-params", "aud=1"]),
        "15 강제 재생 연습.mp4": ("libx264", "ac3", ["-profile:v", "baseline", "-bf", "0"]),
    }
    with tempfile.TemporaryDirectory() as tmp:
        for phase, (name, (codec, audio, opts)) in enumerate(clips.items()):
            dst = Path(tmp) / ("clip" + Path(name).suffix)
            rgb = b"".join(harbor(192, 144, phase, i).tobytes() for i in range(48))
            # Deliberately quiet, with separate left and right reference notes.
            hz = 48000 if audio == "libopus" else 32000
            subprocess.run(["ffmpeg", "-nostdin", "-hide_banner", "-v", "error",
                            "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "192x144", "-r", "12", "-i", "-",
                            "-f", "lavfi", "-i", "aevalsrc=0.055*sin(2*PI*601*t)|0.045*sin(2*PI*1103*t)"
                            f":s={hz}:d=4", "-map_metadata", "-1", "-c:v", codec, "-threads:v", "1",
                            "-pix_fmt", "yuv420p", "-g", "12", *opts, "-c:a", audio, "-b:a", "96k",
                            "-af", "afade=in:d=0.15,afade=out:st=3.8:d=0.2", "-fflags", "+bitexact", str(dst)],
                           input=rgb, check=True)
            yield name, dst.read_bytes()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("output", type=Path)
    p.add_argument("--base", type=Path, help="Optional 0.51.0-dev sample archive")
    args = p.parse_args()
    files = {}
    if args.base:
        if hashlib.sha256(args.base.read_bytes()).hexdigest() != BASE_SHA:
            raise ValueError("Unexpected 0.51.0-dev samples")
        with ZipFile(args.base) as previous:
            for name in previous.namelist():
                body = previous.read(name)
                if name.endswith(".txt"):
                    body = body.replace(b"0.51", b"0.52")
                    body += ("\r\n08~10 사진과 움직이는 그림\r\n11 전자책 · START 독서 설정\r\n"
                             "12 그림책 · Y 회전\r\n13~14 동영상\r\n15는 목록에서 X를 누르고\r\n"
                             "강제 재생을 골라 보세요.\r\n소리가 나오지 않아도 정상입니다.\r\n").encode("cp949")
                files[name.removeprefix(ROOT)] = body
    files["08 저녁 항구.jpg"] = encode(harbor(1024, 768, 1, 15), "JPEG", quality=95)
    files["09 밤바다.webp"] = encode(harbor(480, 720, 2, 40), "WEBP", lossless=True)
    frames = [harbor(192, 144, 2, t) for t in range(0, 48, 2)]
    files["10 불빛.gif"] = encode(frames[0], "GIF", save_all=True, append_images=frames[1:],
                                 loop=0, duration=120)
    files["11 막배.epub"] = story()
    files["12 방파제.cbz"] = packed({
        f"{page}.png": encode(harbor(512, 768, i, i*16), "PNG")
        for i, page in [(2, 10), (0, 1), (1, 2)]})
    files.update(short_movies())
    data = packed({ROOT+name: content for name, content in files.items()})
    with ZipFile(BytesIO(data)) as z:
        if z.testzip() or len(z.infolist()) != len(files):
            raise ValueError("Invalid output")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    digest = hashlib.sha256(data).hexdigest()
    args.output.with_suffix(".zip.sha256").write_text(f"{digest}  {args.output.name}\n", encoding="ascii", newline="\n")
    print(args.output, len(files), digest)


if __name__ == "__main__":
    main()
