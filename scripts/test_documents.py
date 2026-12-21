"""Self-contained PC import tests. Never open the user's own files."""
import argparse
import hashlib
from pathlib import Path
import struct
import re
import subprocess
import sys
import tempfile
import zipfile

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).parent))
from prepare_documents import paragraphs

FB2 = """<?xml version="1.0" encoding="{enc}"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
<description><title-info><book-title>HIDDEN 정보</book-title></title-info></description>
<body><title><p>소설</p></title><epigraph><p>머리글</p></epigraph>
<section><title><p>첫 장</p></title><p>본문 <emphasis>가</emphasis></p><empty-line/>
<subtitle>소제목</subtitle><p>본문 나</p></section></body>
<binary id="c.jpg" content-type="image/jpeg">SElEREVO</binary>
</FictionBook>"""
FB2_TEXT = "# 소설\n\n> 머리글\n\n## 첫 장\n\n본문 가\n\n### 소제목\n\n본문 나"
RTF = (r"{\rtf1\ansi\ansicpg949\uc1{\fonttbl{\f0 Malgun Gothic;}}{\*\hidden HIDDEN}"
       r"{\info{\title HIDDEN}}\pard \u54620?\u44544? \'c7\'d1 rtf\par\pard tab\tab end\{x\}\par}")


def fixtures(folder):
    for name, entries in {
        "글.docx": {"word/document.xml": """
            <w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
            <w:body><w:p><w:pPr><w:pStyle w:val="Heading1"/></w:pPr><w:r><w:t>가나다</w:t>
            </w:r></w:p><w:p><w:r><w:t>한글</w:t></w:r><w:r><w:t> 문서</w:t></w:r></w:p>
            </w:body></w:document>"""},
        "paper.odt": {"content.xml": '<doc><h>제목</h><p>Read <span>only</span></p></doc>'},
        "book.epub": {
            "META-INF/container.xml": '<container><rootfile full-path="OPS/test.opf"/></container>',
            "OPS/test.opf": '<package><manifest><item id="a" href="a.xhtml"/><item id="b" href="b.xhtml"/>'
                            '</manifest><spine><itemref idref="b"/><itemref idref="a"/></spine></package>',
            "OPS/a.xhtml": '<h2>둘</h2><p>끝</p>',
            "OPS/b.xhtml": '<h1>하나</h1><p>시작</p>',
        },
    }.items():
        with zipfile.ZipFile(folder / name, "x", zipfile.ZIP_DEFLATED) as z:
            for member, data in entries.items():
                z.writestr(member, data.encode("utf-8"))
    fb2 = FB2.format(enc="UTF-8").encode("utf-8")
    (folder / "소설.fb2").write_bytes(fb2)
    (folder / "옛책.fb2").write_bytes(FB2.format(enc="EUC-KR").encode("euc-kr"))
    with zipfile.ZipFile(folder / "묶음.fbz", "x", zipfile.ZIP_DEFLATED) as z:
        z.writestr("묶음.fb2", fb2)
    (folder / "메모.rtf").write_bytes(RTF.encode("ascii"))
    (folder / "short.tcr").write_bytes(b"!!8-Bit!!" + b"".join(bytes((1, k)) for k in range(256))
                                     + "제목\n\n한 줄\n".encode("utf-8"))
    (folder / "plain.xht").write_text("<html><head><style>HIDDEN</style></head><body><h2>머리</h2>"
                                      "<!-- HIDDEN --><p>꼬리</p></body></html>", encoding="utf-8")
    (folder / "page.html").write_text("<head><title>Secret</title></head><h1>Title</h1>"
        "<p>body</p><script>never()</script><style>.hidden{}</style>", encoding="utf-8")
    page = Image.new("RGB", (500, 720), "#fbf7ee")
    draw = ImageDraw.Draw(page)
    draw.rectangle((20, 48, 480, 245), fill="#234569")
    draw.text((64, 120), "DSi Music", fill="white", font_size=45)
    page.save(folder / "test.pdf", save_all=True, append_images=[page.transpose(Image.Transpose.ROTATE_90)])


def check_pages(path):
    data = path.read_bytes()
    assert struct.unpack_from("<4sIII", data) == (b"DSPG", 2, 2, len(data))
    for i in range(6):
        table, w, h = struct.unpack_from("<IHH", data, 16 + 8*i)
        assert 0 < w <= 256 << (i%3) and 0 < h <= 384 << (i%3)
        for tile in range(((w+255)//256) * ((h+191)//192)):
            offset, length = struct.unpack_from("<II", data, table+8*tile)
            assert data[offset:offset+2] == b"\xff\xd8"
            assert data[offset+length-2:offset+length] == b"\xff\xd9"


def broken(folder):
    (folder / "bad").mkdir()
    folder = folder / "bad"
    (folder / "cut.fb2").write_bytes(FB2.format(enc="UTF-8").encode()[:200])
    (folder / "html.fb2").write_bytes(b"<html><p>not a book</p></html>")
    (folder / "cut.fbz").write_bytes(b"PK\x03\x04 broken")
    (folder / "empty.fbz").write_bytes(b"PK\x05\x06" + bytes(18))
    (folder / "text.rtf").write_bytes("그냥 글".encode("utf-8"))
    (folder / "cut.tcr").write_bytes(b"!!8-Bit!!\x05ab")
    (folder / "binary.html").write_bytes(b"<p>\xff\xfe\xfa\x80</p>")
    big = b"!!8-Bit!!" + bytes((255,)) + b"x"*255 + b"".join(bytes((1, k)) for k in range(1, 256))
    (folder / "bomb.tcr").write_bytes(big + bytes(250_000))  # expands ~64 MB, above the budget
    return sorted(folder.iterdir())


def check_books(folder):
    # Optional: output of player/tests/make_books.py, read in-process.
    for name in ("sample.fb2", "sample.fb2.zip", "sample.rtf", "sample.tcr", "sample.xhtml"):
        text = "\n".join(paragraphs(folder / name))
        found = [text.find(m) for m in ("CHAPTER-ONE", "CHAPTER-TWO", "CHAPTER-THREE")]
        assert -1 < found[0] < found[1] < found[2], name
        assert "HIDDEN" not in text and len(re.findall("[가-힣]", text)) > 6000, name
    done = ["FB2", "FB2.ZIP", "RTF", "TCR", "XHTML"]
    # Newer make_books output only; older --books folders simply lack these.
    for name in ("sample.hwpx", "sample.hml", "sample.fodt", "sample.kepub"):
        if not (folder / name).exists():
            continue
        lines = list(paragraphs(folder / name))
        text = "\n".join(lines)
        found = [text.find(m) for m in ("CHAPTER-ONE", "CHAPTER-TWO", "CHAPTER-THREE")]
        assert -1 < found[0] < found[1] < found[2], name
        assert "HIDDEN" not in text and len(re.findall("[가-힣]", text)) > 6000, name
        for k, title in enumerate(("제1장", "제2장", "제3장")):
            assert sum(title in line for line in lines) >= 1, (name, title)
        if name == "sample.kepub":
            assert lines == list(paragraphs(folder / "sample.epub")), name
        done.append(name.split(".")[1].upper())
    for name in ("refuse-nosection.hwpx", "broken.hwpx"):
        if (folder / name).exists():
            try:
                list(paragraphs(folder / name))
            except ValueError:
                done.append("refused " + name)
            else:
                raise AssertionError(name + " was accepted")
    print("Books PASS: make_books " + ", ".join(done))


def check(command):
    with tempfile.TemporaryDirectory() as root:
        folder = Path(root)
        fixtures(folder)
        files = sorted(folder.iterdir())
        bad = broken(folder)
        digest = lambda: [hashlib.sha256(f.read_bytes()).digest() for f in files + bad]
        before = digest()
        subprocess.run([*command, "--no-pause", *map(str,files)], check=True)
        run = subprocess.run([*command, "--no-pause", *map(str, bad)], capture_output=True)
        assert run.returncode == 1, run
        assert f"실패 {len(bad)}개".encode() in run.stdout, run.stdout
        assert before == digest()
        assert not any((folder / "bad" / "DSi Media").iterdir()), "broken input left output"
        out = folder / "DSi Media"
        for name, text in {"글": "# 가나다\n\n한글 문서", "paper": "# 제목\n\nRead only",
                           "book": "# 하나\n\n시작\n\n## 둘\n\n끝", "page": "# Title\n\nbody",
                           "소설": FB2_TEXT, "옛책": FB2_TEXT, "묶음": FB2_TEXT,
                           "메모": "한글 한 rtf\n\ntab end{x}", "short": "제목\n\n한 줄",
                           "plain": "## 머리\n\n꼬리"}.items():
            md = (out / (name+".md")).read_text("utf8")
            assert md.strip() == text and "HIDDEN" not in md, (name, md)
        assert sorted(p.name for p in out.iterdir()) == sorted(
            [f.stem + (".dspg" if f.suffix == ".pdf" else ".md") for f in files])
        (folder / "x.fb2.zip").write_bytes((folder / "묶음.fbz").read_bytes())
        assert "\n\n".join(paragraphs(folder / "x.fb2.zip")) == FB2_TEXT
        subprocess.run([*command, "--no-pause", str(folder / "x.fb2.zip")], check=True)
        assert (out / "x.md").read_text("utf8").strip() == FB2_TEXT
        check_pages(out / "test.dspg")
        print("Documents PASS: DOCX, ODT, EPUB spine, HTML, XHT, FB2 (UTF-8, EUC-KR), FBZ, FB2.ZIP,",
              "RTF, TCR, 2 PDF pages x 3 scales, 8 broken inputs rejected, source hashes intact")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", type=Path)
    parser.add_argument("--books", type=Path, help="Folder made by player/tests/make_books.py")
    args = parser.parse_args()
    if args.books:
        check_books(args.books)
    check([str(args.exe)] if args.exe else [sys.executable, str(Path(__file__).with_name("prepare_media.py"))])
