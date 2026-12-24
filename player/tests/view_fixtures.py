"""Generated media only. No private documents or licensed test movies."""
import hashlib
import io
import struct
import subprocess
import sys
import zlib
import make_memo
from pathlib import Path
from PIL import Image, ImageDraw


def native_pdf(jpeg):
    """Two real PDF pages. A Flate + ToUnicode text sheet, then a DCT scan."""
    def stream(data, attrs=b"/Filter/FlateDecode"):
        return b"<<%s/Length %d>>\nstream\n" % (attrs,len(data)) + data + b"\nendstream"

    body = b"BT /F 14 Tf 70 310 Td <0001000200030004> Tj T* [(\\000\\005) -230 <0006>] TJ ET"
    body += b" BT /F 14 Tf 70 265 Td 18 TL " + b"<0001000200030004> Tj T* "*8 + b"ET"
    cmap = (b"begincmap\n4 beginbfchar\n<0001><D55C>\n<0002><AE00>\n"
            b"<0003><BB38>\n<0004><C11C>\nendbfchar\n"
            b"1 beginbfrange\n<0005><0006><0041>\nendbfrange\nendcmap")
    draw = b"q 256 0 0 362 0 0 cm /Scan Do Q"
    objects = [
        b"<</Type/Catalog/Pages 2 0 R>>",
        b"<</Type/Pages/Count 2/Kids[3 0 R 7 0 R]>>",
        b"<</Type/Page/MediaBox[0 0 256 362]/Contents 4 0 R/Parent 2 0 R/Resources<</Font<</F 5 0 R>>>>>>",
        stream(zlib.compress(body)),
        b"<</Type/Font/Subtype/Type0/BaseFont/F/Encoding/Identity-H/ToUnicode 6 0 R>>",
        stream(zlib.compress(cmap)),
        b"<</Type/Page/MediaBox[0 0 256 362]/Contents[8 0 R]/Parent 2 0 R/Resources 9 0 R>>",
        stream(zlib.compress(draw)),
        b"<</XObject<</Scan 10 0 R>>>>",
        stream(jpeg,b"/Type/XObject/Subtype/Image/Width 1024/Height 1448/BitsPerComponent 8/ColorSpace/DeviceRGB/Filter/DCTDecode"),
    ]
    pdf = bytearray(b"%PDF-1.5\n")
    records = bytearray(b"0000000000 65535 f \n")
    for i, obj in enumerate(objects,1):
        records.extend(b"%010d 00000 n \n" % len(pdf))
        pdf.extend(b"%d 0 obj\n" % i + obj + b"\nendobj\n")
    xref = len(pdf)
    pdf.extend(b"xref\n0 11\n" + records + b"trailer\n<</Size 11/Root 1 0 R>>\nstartxref\n%d\n%%%%EOF\n" % xref)
    return pdf


def fixtures(folder):
    def ffmpeg(*args):
        subprocess.run(["ffmpeg", "-v", "error", "-y", *args], check=True)

    # Full and clipped chroma blocks, plus 4:2:2 and 4:4:4 fallback paths.
    for n, (size, layout) in enumerate((("256x192", "420"), ("197x115", "420"),
                                         ("192x108", "420"), ("167x101", "422"), ("187x111", "444"))):
        ffmpeg("-f", "lavfi", "-i", "testsrc=size=" + size, "-frames:v", "1",
               "-pix_fmt", "yuvj" + layout + "p", "-q:v", "4", "-threads:v", "1",
               folder / f"frame-{n}.jpg")

    ffmpeg("-f", "lavfi", "-i", "testsrc2=size=256x144:rate=15:duration=3",
           "-f", "lavfi", "-i", "sine=duration=3:frequency=330", "-c:v", "mjpeg",
           "-huffman", "default", "-pix_fmt", "yuvj420p", "-q:v", "5",
           "-c:a", "pcm_s16le", "-ar", "47605", "-ac", "2", folder / "clip.avi")
    ffmpeg("-i", folder / "clip.avi", "-c:v", "copy", "-c:a", "libmp3lame",
           "-ar", "44100", "-b:a", "192k", folder / "compact.avi")
    ffmpeg("-f", "lavfi", "-i", "color=red:size=64x48:rate=10:duration=1",
           "-c:v", "rawvideo", "-pix_fmt", "bgr24", folder / "silent.avi")
    ffmpeg("-i", folder / "compact.avi", "-c:v", "mpeg4", "-vtag", "XVID",
           "-q:v", "5", "-bf", "0", "-g", "12", "-threads:v", "1", "-c:a", "copy", folder / "classic.avi")
    ffmpeg("-f", "lavfi", "-i", "testsrc2=size=256x144:rate=15:duration=15",
           "-f", "lavfi", "-i", "aevalsrc=0.36*sin(2*PI*733*t)|0.28*sin(2*PI*1169*t):d=15:s=44100",
           "-c:v", "libx264", "-profile:v", "baseline", "-pix_fmt", "yuv420p", "-g", "15",
           "-bf", "0", "-threads:v", "1", "-crf", "24", "-c:a", "aac", "-b:a", "160k",
           folder / "native.mp4")
    ffmpeg("-i", folder / "native.mp4", "-t", "3", "-c:v", "libx264", "-profile:v", "baseline", "-refs", "2", "-g", "15",
           "-bf", "0", "-threads:v", "1", "-crf", "24", "-c:a", "copy", folder / "native.3gp")
    ffmpeg("-i", folder / "clip.avi", "-c:v", "copy", "-c:a", "pcm_s16be",
           "-ar", "44100", folder / "camera.mov")
    ffmpeg("-i", folder / "native.3gp", "-c:v", "copy", "-c:a", "libmp3lame",
           "-b:a", "160k", "-f", "mp4", folder / "native.m4v")
    for ext in ("mkv", "flv"):
        path = folder / f"native.{ext}"
        ffmpeg("-i", folder / "native.mp4", "-c", "copy", path)
        damaged = path.read_bytes()[:-17]
        (folder / f"bad.{ext}").write_bytes(damaged)
    ffmpeg("-i", folder / "clip.avi", "-c:v", "copy", "-c:a", "mp2", "-b:a", "160k",
           "-ar", "32000", folder / "mp2sound.avi")
    # Same stem. Opening the MP4 must still use its AVC/AAC tracks.
    (folder / "native.avi").write_bytes((folder / "compact.avi").read_bytes())
    # Program streams can split the picture start or an audio frame across PES.
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=192x144:r=25:d=15",
           "-f", "lavfi", "-i", "aevalsrc=0.36*sin(2*PI*733*t)|0.28*sin(2*PI*1169*t):d=15:s=32000",
           "-c:v", "mpeg1video", "-pix_fmt", "yuv420p", "-g", "12", "-bf", "0", "-q:v", "6",
           "-threads:v", "1", "-c:a", "mp2", "-b:a", "128k", "-f", "mpeg", folder / "native.mpg")
    ffmpeg("-i", folder / "native.mpg", "-c", "copy", "-f", "vob", folder / "pack.mpeg")
    ffmpeg("-i", folder / "native.mpg", "-an", "-c:v", "copy", "-f", "mpeg1video", folder / "simple.m1v")
    # Deliberately split each byte in the first picture start code and its
    # type across PES payloads. This is a test fixture, never a user file.
    raw = (folder / "simple.m1v").read_bytes()
    cut = raw.index(b"\0\0\x01\0")
    records = [(folder / "native.mpg").read_bytes()[:12]]
    splits = [0, cut, *range(cut+1, cut+7), *range(cut+7,len(raw),4093), len(raw)]
    for a,b in zip(splits,splits[1:]):
        records.append(b"\0\0\x01\xe0" + struct.pack(">H", b-a+1) + b"\x0f" + raw[a:b])
    (folder / "pieces.mpg").write_bytes(b"".join(records))
    (folder / "bad.mpg").write_bytes((folder / "native.mpg").read_bytes()[:-321])
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=320x240:r=10:d=4", "-threads:v", "1",
           "-c:v", "libx264", "-profile:v", "baseline", "-refs", "2", "-g", "10", "-crf", "26",
           folder / "qvga.mp4")
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=240x320:r=10:d=4", "-threads:v", "1",
           "-c:v", "libx264", "-profile:v", "baseline", "-refs", "2", "-bf", "0", "-g", "10", "-crf", "24", folder / "portrait.3gp")
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=352x288:r=10:d=4", "-threads:v", "1",
           "-c:v", "mpeg4", "-vtag", "XVID", "-bf", "0", "-g", "10", "-q:v", "5", folder / "cif.avi")
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=640x480:r=10:d=0.5", "-threads:v", "1",
           "-c:v", "mpeg4", "-g", "10", "-q:v", "5", folder / "large.mp4")
    # DPG's own 15 fps clock takes precedence over the MPEG sequence rate.
    def pipe(*args):
        return subprocess.check_output(["ffmpeg", "-v", "error", *args, "-"])

    video = pipe("-f", "lavfi", "-i", "testsrc2=s=256x192:r=25:d=9", "-c:v", "mpeg1video",
                 "-g", "15", "-bf", "0", "-q:v", "6", "-sc_threshold", "1000000000",
                 "-threads:v", "1", "-f", "mpeg1video")
    audio = pipe("-f", "lavfi", "-i", "aevalsrc=0.36*sin(2*PI*733*t)|0.28*sin(2*PI*1169*t):d=15:s=32000",
                 "-c:a", "mp2", "-b:a", "128k", "-f", "mp2")
    positions = []
    pos = 0
    while (pos := video.find(b"\0\0\1\xb3", pos)) >= 0:
        positions.append(struct.pack("<II", len(positions)*15, pos))
        pos += 4
    assert len(positions) == 15
    gop = b"".join(positions)
    start = 52+98304
    header = struct.pack("<4s11I4s", b"DPG4", 225, 15*256, 32000, 2, start, len(audio),
                         start+len(audio), len(video), start+len(audio)+len(video), len(gop), 3, b"THM0")
    (folder / "native.dpg").write_bytes(header+bytes(98304)+audio+video+gop)
    (folder / "bad.dpg").write_bytes(header+bytes(98304))
    damaged = bytearray((folder / "native.mp4").read_bytes())
    at = damaged.index(b"stco")+12
    damaged[at:at+4] = b"\xff"*4
    (folder / "bad.mp4").write_bytes(damaged)
    (folder / "short.avi").write_bytes(b"RIFF")
    data = bytearray((folder / "clip.avi").read_bytes())
    stream = data.index(b"movi") + 12
    data[stream:stream+8] = b"\0" * 8
    (folder / "bad.avi").write_bytes(data)
    (folder / "missing.mp4").write_bytes(b"MP4")
    (folder / "notes.md").write_text(
        "# 밤의 기록\r\n\r\n> 오늘은 창문을 조금 열어 두었다.\r\n\r\n"
        "헤드폰을 쓰고 앨범을 한 장 골랐다. 첫 곡의 드럼 소리가 들리자 빗소리가 멀어졌다.\n\n"
        "## 듣고 싶은 소리\n\n- 지붕 위로 떨어지는 빗방울\n- 막차가 지나가는 소리\n- 멀리서 들리는 기타\n\n"
        "조용히 음악을 들으며 한 장씩 넘겨 본다. 같은 멜로디도 밤에 들으면 조금 다르게 느껴진다.\n\n"
        "A quiet evening, a new record.\n\n" + "다음 페이지의 문장입니다. 0123456789\n" * 330,
        encoding="utf-8-sig")
    (folder / "long.txt").write_bytes("".join(f"{i:05} 번째 줄\n" for i in range(18000)).encode())
    (folder / "old.txt").write_bytes("안녕하세요".encode("cp949"))
    (folder / "unicode.txt").write_bytes("한글".encode("utf-16"))
    (folder / "invalid.txt").write_bytes(b"A\0B")
    (folder / "huge.txt").write_bytes(b" " * (2*1024*1024+1))
    from make_books import make_epub, make_cbz, make_mobi
    make_epub(folder / "novel.epub")
    make_cbz(folder / "comic.cbz")
    make_mobi(folder / "pocket.mobi")
    from make_pictures import pattern
    pic = pattern()
    pic.save(folder / "aa01.png")
    pic.save(folder / "aa02.gif", save_all=True, append_images=[pic.rotate(180)], duration=500, loop=0)
    pic.save(folder / "aa03.webp", lossless=True)
    (folder / "book.pdf").write_bytes(b"%PDF-test")
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
    from prepare_media import write_page, finish_pages
    buf = io.BytesIO()
    buf.write(bytes(16 + 2*24))
    entries = []
    for i in range(2):
        pic = Image.new("RGB", (1024, 1448), "#f8f6ed" if not i else "#e4f2ff")
        draw = ImageDraw.Draw(pic)
        draw.rectangle((60, 80, 964, 400), fill="#245478")
        for y in range(490, 1330, 55):
            draw.rectangle((70, y, 880-y%200, y+12), fill="#344a57")
        entries.extend(write_page(buf,pic))
    scan = io.BytesIO()
    pic.save(scan, "JPEG", quality=89)
    native = native_pdf(scan.getvalue())
    (folder / "native.pdf").write_bytes(native)
    (folder / "loop.pdf").write_bytes(native.replace(b"[3 0 R 7 0 R]", b"[2 0 R 7 0 R]"))
    finish_pages(buf,entries)
    data = bytearray(buf.getvalue())
    (folder / "book.dspg").write_bytes(data)
    struct.pack_into("<I", data, 16, 0xffffffff)
    (folder / "bad.dspg").write_bytes(data)
    memo = make_memo.memo(2, 24, 6, 6, music=9000)
    (folder / "memo.ppm").write_bytes(memo)
    (folder / "memo.ref").write_bytes(make_memo.reference(memo))
    (folder / "badmemo.ppm").write_bytes(memo[:0x6b0])


def manifest(root):
    for path in sorted(root.iterdir()):
        if path.is_file() and path.suffix != ".cfg":
            print(path.name, hashlib.sha256(path.read_bytes()).hexdigest())


if __name__ == "__main__":
    root = Path(sys.argv[1])
    if len(sys.argv) == 2:
        fixtures(root)
    manifest(root)
