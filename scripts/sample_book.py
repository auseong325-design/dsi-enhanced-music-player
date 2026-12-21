"""Build the three-page Korean reading sample and its fixed-layout companion.

Requires ReportLab, the converter requirements and the pinned Galmuri archive.
The optional --base preserves the other media in a verified project sample ZIP.
"""
from hashlib import sha256
from io import BytesIO
from math import cos, pi, sin
from pathlib import Path
import argparse
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.pdfgen.canvas import Canvas
from reportlab.lib.colors import HexColor

from make_samples import ROOT, packed
from prepare_media import pdf_pages

BOOK = (
    ("어느 여름의 기록", "JUL  /  12", "#187E87", "#F6A45F",
     ("창문을 열고 이어폰을 꼈다.", "오른쪽에서 파도 소리가 났다.", "한쪽을 빼도 여전히 들렸다.",
      "골목 끝을 지나가는 버스가", "젖은 길을 쓸고 있었다.")),
    ("소리를 수집하다", "JUL  /  19", "#3F528E", "#F19D8C",
     ("오늘은 방파제에 앉아", "막배가 떠나는 소리를 담았다.", "집에서 다시 들어 보니",
      "뱃고동이 울리기 바로 전에", "네가 웃는 소리도 들어 있다.")),
    ("오래된 카세트", "AUG  /  02", "#77406B", "#F4AC6C",
     ("서랍에서 꺼낸 테이프에는", "제목 대신 날짜가 적혀 있다.", "연필로 감아 처음부터 틀었다.",
      "그해 여름의 첫 소리는", "녹음 버튼을 누르는 소리다.")),
)


def draw_book(dest, archive):
    if sha256(archive.read_bytes()).hexdigest() != "c8b3d9861a62ae73c8b1178091401cd79994812437ef386413f6dd54856e60e7":
        raise ValueError("Use the Galmuri 2.40.4 archive from the font generator")
    with ZipFile(archive) as z:
        pdfmetrics.registerFont(TTFont("Body", BytesIO(z.read("Galmuri11.ttf"))))
        pdfmetrics.registerFont(TTFont("Title", BytesIO(z.read("Galmuri11-Bold.ttf"))))
    c = Canvas(str(dest), pagesize=(512, 724), invariant=True, pageCompression=1, initialFontName="Body")
    c.setAuthor("DSi Music")
    c.setTitle("어느 여름의 기록")
    c.setSubject("Reading sample - Summer 2008")
    navy, paper = "#172D43", "#FAF4E5"

    def rect(x, y, w, h, col):
        c.setFillColor(HexColor(col))
        c.rect(x, y, w, h, fill=1, stroke=0)

    def disk(x, y, r, col):
        c.setFillColor(HexColor(col))
        c.circle(x, y, r, fill=1, stroke=0)

    def line(x, y, label, size, ink=navy, face="Body", right=False):
        w = pdfmetrics.stringWidth(label, face, size)
        if w > 440:
            raise ValueError(f"Line too long ({w}) {label}")
        c.setFillColor(HexColor(ink))
        c.setFont(face, size)
        c.drawString(x - w if right else x, y, label)

    for no, (title, date, sea, glow, body) in enumerate(BOOK, 1):
        rect(0, 0, 512, 724, paper)
        rect(0, 494, 512, 230, sea)
        line(34, 674, "DSi MUSIC    /    2008", 22, paper)
        line(477, 674, date, 22, paper, right=True)
        rect(35, 656, 442, 2, paper)
        line(32, 574, title, 56, paper, "Title")
        # Screen-printed stripes under the chapter heading.
        for i in range(3):
            rect(0, 496 + i * 11, 512, 5, (navy, glow, paper)[i])
        if no == 1:
            disk(390, 493, 52, glow)
            for j, x in enumerate(range(218, 540, 32)):
                rect(x, 476, 24, 28 + (j * 23 % 47), navy)
                for n in range(2 + (j % 3)):
                    rect(x + 6, 489 + n * 9, 6, 4, glow)
            rect(0, 470, 512, 18, navy)
            rect(0, 469, 512, 6, glow)
        elif no == 2:
            rect(0, 465, 512, 29, sea)
            for j in range(74):
                h = int((sin(j * .69) ** 2 * 32 + 10) * (.35 + cos(j * .10) ** 2))
                rect(36 + j * 6, 509 - h * .6, 4, h * 1.2, glow if j % 8 in (2, 3) else paper)
        else:
            rect(0, 465, 512, 31, sea)
            rect(300, 471, 177, 83, navy)
            rect(310, 479, 157, 67, glow)
            rect(344, 498, 86, 24, navy)
            for x in (344, 431):
                disk(x, 510, 25, paper)
                disk(x, 510, 15, navy)
                for n in range(6):
                    disk(x + 13 * cos(n * pi / 3), 510 + 13 * sin(n * pi / 3), 3, paper)
        for i, row in enumerate(body):
            line(35, 397 - 51 * i - (24 if i >= 3 else 0), row, 32)
        rect(35, 101, 442, 2, navy)
        for i in range(3):
            rect(35 + 29 * i, 49, 22, 18, sea if i < no else "#D9D0BC")
        line(135, 49, "SUMMER TAPE", 21, sea, "Title")
        line(477, 49, f"0{no}  /  03", 22, navy, right=True)
        c.showPage()
    c.save()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("out", type=Path)
    ap.add_argument("--font", type=Path, default=Path("tools/downloads/fonts/Galmuri-v2.40.4.zip"))
    ap.add_argument("--base", type=Path, help="DSi Music 0.52 sample ZIP")
    args = ap.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    with TemporaryDirectory() as tmp:
        pdf = Path(tmp) / "03 여름의 기록.pdf"
        pages = Path(tmp) / "04 여름의 지면.dspg"
        draw_book(pdf, args.font)
        pdf_pages(pdf, pages)
        if not args.base:
            for src in (pdf, pages):
                (args.out / src.name).write_bytes(src.read_bytes())
            return
        # A checkout can use the published sample pack as input. No older
        # project archives, personal documents or system fonts are required.
        if sha256(args.base.read_bytes()).hexdigest() not in {
            "1f7e6fa8c1e48148b79869c9530dc241ef99944a9dd67884c51576bb79023a0e",
            "c8a7d6c8353b3f905cd78aa85ef7db6bf146bc3db8b68ed1429b18a5e09be95f",
        }:
            raise ValueError("Unexpected input archive")
        with ZipFile(args.base) as base:
            entries = {name: base.read(name) for name in base.namelist()}
        entries[ROOT + pdf.name] = pdf.read_bytes()
        entries[ROOT + pages.name] = pages.read_bytes()
        intro = ROOT + "01 읽기 안내.txt"
        entries[intro] = entries[intro].replace(b"0.52", b"0.53")
        data = packed(entries)
        with ZipFile(BytesIO(data)) as z:
            if len(z.infolist()) != 15 or z.testzip():
                raise ValueError("Expected 15 sample files")
        dest = args.out / "DSi-Music-0.53.0-dev-Samples.zip"
        dest.write_bytes(data)
        digest = sha256(data).hexdigest()
        dest.with_suffix(".zip.sha256").write_bytes(f"{digest}  {dest.name}\n".encode("ascii"))
        print(dest.name, digest)


if __name__ == "__main__":
    main()
