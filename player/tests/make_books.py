#!/usr/bin/env python3
"""Synthetic e-book and comic fixtures for the DSi reader.

Usage:  python3 player/tests/make_books.py NEW_OUTPUT_DIR

Only the Python standard library is used.  Every text is generated here,
so no personal file or existing work is copied.  Output is deterministic
(fixed timestamps), the output folder must be new or empty, and after
writing, the script re-reads every file and checks its structure.  It exits
with status 1 if any check fails.

Expectations for a reader under test (flattened text of every standard
book): chapter titles 제1장/제2장/제3장 in order, the ASCII markers
CHAPTER-ONE, CHAPTER-TWO and CHAPTER-THREE in that order, more than 2,000
Hangul syllables per chapter, and never the string HIDDEN (it only appears
in script, style, comments and an ignorable RTF destination).

The ZIP compatibility set (stored and deflate size edges, relative and
percent-encoded EPUB paths, an image-only EPUB, a two-digit CBZ and header
defects that must be refused) is described above make_compat().  The HWPX,
HWPML (.hml), flat ODF (.fodt) and KEPUB set is described above make_hwpx().
"""

import io
import os
import re
import shutil
import struct
import sys
import zipfile
import tarfile
import zlib
from html.parser import HTMLParser
from xml.etree import ElementTree as ET

FIXED_TIME = (2026, 1, 1, 0, 0, 0)
TITLE = "합성 시험 문고: 세 개의 장"
AUTHOR = "DSi 시험 생성기"
MARKERS = ("CHAPTER-ONE", "CHAPTER-TWO", "CHAPTER-THREE")
MIN_HANGUL_PER_CHAPTER = 2000

# ---------------------------------------------------------------- text ----

_THEMES = (
    ("제1장 새벽의 정거장", "새벽", "정거장", "첫차", "안개"),
    ("제2장 낮은 언덕의 도서관", "오후", "도서관", "책장", "햇살"),
    ("제3장 저녁 강가의 등불", "저녁", "강가", "등불", "물결"),
)

_TEMPLATES = (
    "{t}의 {p}에는 아직 사람이 많지 않았고, 바람은 낮게 깔려 천천히 지나갔다.",
    "주인공은 작은 수첩을 펼쳐 지난밤에 적어 둔 문장을 한 줄씩 다시 읽어 보았다.",
    "{o}이 멀리서 보이기 시작하자 주변의 소리도 조금씩 또렷해지는 것 같았다.",
    "누군가 건넨 따뜻한 차 한 잔은 손끝에서부터 마음까지 차분하게 데워 주었다.",
    "{w} 사이로 비치는 빛은 바닥에 길고 얇은 무늬를 그리며 느리게 움직였다.",
    "그는 서두르지 않기로 마음먹고, 지금 보이는 풍경을 오래 기억해 두려고 했다.",
    "길 건너편 가게에서는 오래된 라디오가 잔잔한 음악을 작은 소리로 틀고 있었다.",
    "{p}을 지키는 사람은 매일 같은 시간에 같은 자리를 쓸고 닦는다고 말했다.",
    "질문은 많았지만 대답은 서두를 필요가 없다는 것을 그는 천천히 깨닫고 있었다.",
    "한 페이지를 넘길 때마다 종이에서는 마른 나무와 먼지가 섞인 냄새가 났다.",
    "{t}의 공기는 조금 차가웠지만, 걷기에는 오히려 알맞은 온도라고 느껴졌다.",
    "멀리 있는 친구에게 보낼 편지의 첫 문장을 그는 여러 번 고쳐 쓰고 있었다.",
    "{w}이 잦아들자 주변은 놀랄 만큼 조용해졌고 자신의 발소리만 남았다.",
    "오늘 해야 할 일은 많지 않았기에, 그는 마음에 드는 의자에 오래 앉아 있었다.",
)


def _paragraphs(ci):
    title, t, p, o, w = _THEMES[ci]
    out = []
    n = len(_TEMPLATES)
    for k in range(18):
        sents = [_TEMPLATES[(k * 5 + j + ci * 3) % n].format(t=t, p=p, o=o, w=w)
                 for j in range(4)]
        para = f"{k + 1}번째 단락입니다. " + " ".join(sents)
        if k == 0:
            para = f"이 장의 시험 표지는 {MARKERS[ci]} 입니다. " + para
        out.append(para)
    return title, out


CHAPTERS = [_paragraphs(i) for i in range(3)]


def flat_text():
    parts = [TITLE, ""]
    for title, paras in CHAPTERS:
        parts.append(title)
        parts.append("")
        for para in paras:
            parts.append(para)
            parts.append("")
    return "\n".join(parts)


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


# ---------------------------------------------------------------- zip -----

def zinfo(name, compress=zipfile.ZIP_DEFLATED):
    zi = zipfile.ZipInfo(name, FIXED_TIME)
    zi.compress_type = compress
    zi.external_attr = 0o644 << 16
    zi.create_system = 3  # same bytes on Windows and Linux
    return zi


def write_zip(path, entries):
    """entries: list of (name, bytes, compress)."""
    with zipfile.ZipFile(path, "w") as zf:
        for name, data, comp in entries:
            zf.writestr(zinfo(name, comp), data)


# ---------------------------------------------------------------- EPUB ----

CHAPTER_PATHS = (  # path inside OEBPS, as stored in the ZIP (real names)
    "Text/chapter one.xhtml",
    "Text/part 2/chapter two.xhtml",
    "Text/chapter-three.xhtml",
)


def href(path):
    return path.replace(" ", "%20")


def chapter_xhtml(ci, css_href, scripted):
    title, paras = CHAPTERS[ci]
    body = "\n".join(f"<p>{esc(p)}</p>" for p in paras)
    script = ""
    if scripted:
        script = ('<script type="text/javascript">\n//<![CDATA[\n'
                  'var hidden = "HIDDEN-SCRIPT text must not be shown";\n'
                  'if (1 < 2 && hidden) { document.title = hidden; }\n'
                  '//]]>\n</script>\n')
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE html>
<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops" xml:lang="ko" lang="ko">
<head>
<meta charset="UTF-8"/>
<title>{esc(title)}</title>
<link rel="stylesheet" type="text/css" href="{css_href}"/>
<style type="text/css">
/* HIDDEN-STYLE text must not be shown */
p.hidden-note::before {{ content: "HIDDEN-STYLE"; }}
</style>
{script}</head>
<body>
<!-- HIDDEN-COMMENT text must not be shown -->
<section epub:type="chapter">
<h1>{esc(title)}</h1>
{body}
</section>
</body>
</html>
""".encode("utf-8")


def make_epub(path):
    css = b"/* HIDDEN-CSS-FILE */\nbody { margin: 0 4%; }\nh1 { font-size: 1.3em; }\n"
    ch1 = chapter_xhtml(0, "../Styles/book%20style.css", True)
    ch2 = chapter_xhtml(1, "../../Styles/book%20style.css", False)
    ch3 = chapter_xhtml(2, "../Styles/book%20style.css", False)
    nav_items = "\n".join(
        f'<li><a href="{href(p)}">{esc(CHAPTERS[i][0])}</a></li>'
        for i, p in enumerate(CHAPTER_PATHS))
    nav = f"""<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE html>
<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops" xml:lang="ko" lang="ko">
<head><meta charset="UTF-8"/><title>목차</title></head>
<body>
<nav epub:type="toc" id="toc"><h1>목차</h1>
<ol>
{nav_items}
</ol>
</nav>
</body>
</html>
""".encode("utf-8")
    # manifest order deliberately differs from spine order
    opf = f"""<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="bookid" xml:lang="ko">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
<dc:identifier id="bookid">urn:uuid:5d3f0a6e-1c2b-4e7a-9d10-0000000d5101</dc:identifier>
<dc:title>{esc(TITLE)}</dc:title>
<dc:creator>{esc(AUTHOR)}</dc:creator>
<dc:language>ko</dc:language>
<meta property="dcterms:modified">2026-01-01T00:00:00Z</meta>
</metadata>
<manifest>
<item id="c3" href="{href(CHAPTER_PATHS[2])}" media-type="application/xhtml+xml"/>
<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>
<item id="c1" href="{href(CHAPTER_PATHS[0])}" media-type="application/xhtml+xml" properties="scripted"/>
<item id="css" href="Styles/book%20style.css" media-type="text/css"/>
<item id="c2" href="{href(CHAPTER_PATHS[1])}" media-type="application/xhtml+xml"/>
</manifest>
<spine>
<itemref idref="c1"/>
<itemref idref="c2"/>
<itemref idref="c3"/>
</spine>
</package>
""".encode("utf-8")
    container = b"""<?xml version="1.0" encoding="UTF-8"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
<rootfiles>
<rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/>
</rootfiles>
</container>
"""
    D = zipfile.ZIP_DEFLATED
    # physical ZIP order differs from spine order
    write_zip(path, [
        ("mimetype", b"application/epub+zip", zipfile.ZIP_STORED),
        ("OEBPS/" + CHAPTER_PATHS[2], ch3, D),
        ("OEBPS/Styles/book style.css", css, D),
        ("META-INF/container.xml", container, D),
        ("OEBPS/" + CHAPTER_PATHS[0], ch1, D),
        ("OEBPS/content.opf", opf, D),
        ("OEBPS/nav.xhtml", nav, D),
        ("OEBPS/" + CHAPTER_PATHS[1], ch2, D),
    ])


# ---------------------------------------------------------------- FB2 -----

def fb2_bytes():
    secs = []
    for title, paras in CHAPTERS:
        ps = "\n".join(f"<p>{esc(p)}</p>" for p in paras)
        secs.append(f"<section>\n<title><p>{esc(title)}</p></title>\n{ps}\n</section>")
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
<description>
<title-info>
<genre>prose_contemporary</genre>
<author><nickname>{esc(AUTHOR)}</nickname></author>
<book-title>{esc(TITLE)}</book-title>
<lang>ko</lang>
</title-info>
<document-info>
<author><nickname>{esc(AUTHOR)}</nickname></author>
<date value="2026-01-01">2026-01-01</date>
<id>dsi-synthetic-fb2-0001</id>
<version>1.0</version>
</document-info>
</description>
<body>
<title><p>{esc(TITLE)}</p></title>
{chr(10).join(secs)}
</body>
</FictionBook>
""".encode("utf-8")


# ----------------------------------------------------------- HTML/XHTML ---

def html_bytes(xhtml):
    body = []
    for title, paras in CHAPTERS:
        body.append(f"<h1>{esc(title)}</h1>")
        body.extend(f"<p>{esc(p)}</p>" for p in paras)
    body = "\n".join(body)
    style = ("<style>\n/* HIDDEN-STYLE */\nbody { margin: 0 4%; }\n"
             "p.x::after { content: \"HIDDEN-STYLE\"; }\n</style>")
    if xhtml:
        head = ('<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE html>\n'
                '<html xmlns="http://www.w3.org/1999/xhtml" xml:lang="ko" lang="ko">\n'
                '<head>\n<meta charset="UTF-8"/>\n')
        script = ('<script type="text/javascript">\n//<![CDATA[\n'
                  'var s = "<p>HIDDEN-SCRIPT</p>"; if (1 < 2 && s) {}\n//]]>\n</script>')
    else:
        head = ('<!DOCTYPE html>\n<html lang="ko">\n<head>\n<meta charset="utf-8">\n')
        script = ('<script>\nvar s = "<p>HIDDEN-SCRIPT</p>"; if (1 < 2 && s) {}\n'
                  '</script>')
    return (f"{head}<title>{esc(TITLE)}</title>\n{style}\n{script}\n</head>\n<body>\n"
            f"<!-- HIDDEN-COMMENT <p>not text</p> -->\n{body}\n</body>\n</html>\n"
            ).encode("utf-8")


# ---------------------------------------------------------------- DOCX ----

def make_docx(path):
    W = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
    paras = []
    for i, (title, ps) in enumerate(CHAPTERS):
        brk = '<w:r><w:br w:type="page"/></w:r>' if i else ""
        paras.append(f'<w:p><w:pPr><w:pStyle w:val="Heading1"/></w:pPr>{brk}'
                     f'<w:r><w:t xml:space="preserve">{esc(title)}</w:t></w:r></w:p>')
        for p in ps:
            paras.append(f'<w:p><w:r><w:t xml:space="preserve">{esc(p)}</w:t></w:r></w:p>')
    doc = (f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
           f'<w:document xmlns:w="{W}"><w:body>{"".join(paras)}'
           f'<w:sectPr><w:pgSz w:w="11906" w:h="16838"/></w:sectPr></w:body></w:document>')
    styles = (f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
              f'<w:styles xmlns:w="{W}">'
              '<w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style>'
              '<w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/>'
              '<w:basedOn w:val="Normal"/><w:pPr><w:outlineLvl w:val="0"/></w:pPr>'
              '<w:rPr><w:b/><w:sz w:val="32"/></w:rPr></w:style></w:styles>')
    ctypes = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
              '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
              '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
              '<Default Extension="xml" ContentType="application/xml"/>'
              '<Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>'
              '<Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/>'
              '</Types>')
    rels = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
            '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>'
            '</Relationships>')
    docrels = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
               '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
               '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>'
               '</Relationships>')
    D = zipfile.ZIP_DEFLATED
    write_zip(path, [
        ("[Content_Types].xml", ctypes.encode(), D),
        ("_rels/.rels", rels.encode(), D),
        ("word/document.xml", doc.encode("utf-8"), D),
        ("word/_rels/document.xml.rels", docrels.encode(), D),
        ("word/styles.xml", styles.encode(), D),
    ])


# ---------------------------------------------------------------- ODT -----

def make_odt(path):
    NS = ('xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" '
          'xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" '
          'xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" '
          'xmlns:fo="urn:oasis:names:xsl-formatting-objects:xmlns:xsl-fo-compatible:1.0"')
    body = []
    for title, ps in CHAPTERS:
        body.append(f'<text:h text:outline-level="1">{esc(title)}</text:h>')
        body.extend(f"<text:p>{esc(p)}</text:p>" for p in ps)
    content = (f'<?xml version="1.0" encoding="UTF-8"?>\n'
               f'<office:document-content {NS} office:version="1.2">'
               f'<office:body><office:text>{"".join(body)}</office:text></office:body>'
               f'</office:document-content>')
    styles = (f'<?xml version="1.0" encoding="UTF-8"?>\n'
              f'<office:document-styles {NS} office:version="1.2"><office:styles/>'
              f'</office:document-styles>')
    manifest = ('<?xml version="1.0" encoding="UTF-8"?>\n'
                '<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.2">'
                '<manifest:file-entry manifest:full-path="/" manifest:version="1.2" manifest:media-type="application/vnd.oasis.opendocument.text"/>'
                '<manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>'
                '<manifest:file-entry manifest:full-path="styles.xml" manifest:media-type="text/xml"/>'
                '</manifest:manifest>')
    D = zipfile.ZIP_DEFLATED
    write_zip(path, [
        ("mimetype", b"application/vnd.oasis.opendocument.text", zipfile.ZIP_STORED),
        ("content.xml", content.encode("utf-8"), D),
        ("styles.xml", styles.encode(), D),
        ("META-INF/manifest.xml", manifest.encode(), D),
    ])


# ---------------------------------------------------------- HWPX/HML/FODT --
#
# sample.hwpx  OWPML package: mimetype stored first, Contents/section0..2.xml
#              stored in ZIP order 2, 0, 1 (a reader must sort naturally).
#              Each section is one chapter: hp:p/hp:run/hp:t, one paragraph
#              split by hp:lineBreak, and the last paragraphs inside a table
#              cell (hp:tbl/hp:tr/hp:tc/hp:subList/hp:p) that reads as body.
# refuse-nosection.hwpx  same package without any section file.
# broken.hwpx  first half of sample.hwpx.
# sample.hml   HWPML: HEAD with DOCSUMMARY, BODY/SECTION/P/TEXT/CHAR.
# sample.fodt  flat ODF; office:body/office:text with text:h and text:p,
#              the HIDDEN trap only in office:meta.
# sample.kepub byte copy of sample.epub.

HP = "http://www.hancom.co.kr/hwpml/2011/paragraph"
HS = "http://www.hancom.co.kr/hwpml/2011/section"
HH = "http://www.hancom.co.kr/hwpml/2011/head"
HWPX_TABLE_PARAS = 2   # last paragraphs of every section live in a table cell
HWPX_ZIP_ORDER = (2, 0, 1)


def hwpx_p(inner):
    return (f'<hp:p paraPrIDRef="0" styleIDRef="0" pageBreak="0" columnBreak="0" merged="0">'
            f'<hp:run charPrIDRef="0">{inner}</hp:run></hp:p>')


def hwpx_section(ci):
    title, ps = CHAPTERS[ci]
    body = [hwpx_p(f"<hp:t>{esc(title)}</hp:t>")]
    for k, para in enumerate(ps[:-HWPX_TABLE_PARAS]):
        if k == 1:
            a, b = para.split(". ", 1)
            body.append(hwpx_p(f"<hp:t>{esc(a)}.<hp:lineBreak/>{esc(b)}</hp:t>"))
        else:
            body.append(hwpx_p(f"<hp:t>{esc(para)}</hp:t>"))
    cell = "".join(hwpx_p(f"<hp:t>{esc(x)}</hp:t>") for x in ps[-HWPX_TABLE_PARAS:])
    table = ('<hp:tbl rowCnt="1" colCnt="1"><hp:tr><hp:tc><hp:subList>'
             f'{cell}</hp:subList></hp:tc></hp:tr></hp:tbl>')
    body.append(hwpx_p(table))
    return (f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
            f'<hs:sec xmlns:hs="{HS}" xmlns:hp="{HP}">{"".join(body)}</hs:sec>'
            ).encode("utf-8")


def hwpx_entries(sections=True):
    items = "".join(f'<opf:item id="section{i}" href="Contents/section{i}.xml" '
                    f'media-type="application/xml"/>' for i in range(3))
    spine = "".join(f'<opf:itemref idref="section{i}"/>' for i in range(3))
    hpf = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
           '<opf:package xmlns:opf="http://www.idpf.org/2007/opf/" version="" unique-identifier="" id="">'
           f'<opf:metadata><opf:title>{esc(TITLE)}</opf:title><opf:language>ko</opf:language></opf:metadata>'
           '<opf:manifest><opf:item id="header" href="Contents/header.xml" media-type="application/xml"/>'
           f'{items}</opf:manifest><opf:spine><opf:itemref idref="header" linear="yes"/>{spine}'
           '</opf:spine></opf:package>').encode("utf-8")
    header = (f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
              f'<hh:head xmlns:hh="{HH}" version="1.4" secCnt="3"><hh:beginNum page="1"/>'
              f'</hh:head>').encode()
    container = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
                 '<ocf:container xmlns:ocf="urn:oasis:names:tc:opendocument:xmlns:container">'
                 '<ocf:rootfiles><ocf:rootfile full-path="Contents/content.hpf" '
                 'media-type="application/hwpml-package+xml"/></ocf:rootfiles></ocf:container>').encode()
    version = (b'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
               b'<hv:HCFVersion xmlns:hv="http://www.hancom.co.kr/hwpml/2011/version" '
               b'tagetApplication="WORDPROCESSOR" major="5" minor="1" micro="0" buildNumber="1"/>')
    D = zipfile.ZIP_DEFLATED
    out = [("mimetype", b"application/hwp+zip", zipfile.ZIP_STORED),
           ("version.xml", version, D),
           ("META-INF/container.xml", container, D),
           ("Contents/content.hpf", hpf, D),
           ("Contents/header.xml", header, D)]
    if sections:
        out += [(f"Contents/section{i}.xml", hwpx_section(i), D) for i in HWPX_ZIP_ORDER]
    return out


def make_hwpx(path):
    write_zip(path, hwpx_entries())


def make_hml(path):
    secs = []
    for title, ps in CHAPTERS:
        for t in [title] + ps:
            secs.append(f'<P ParaShape="0" Style="0"><TEXT CharShape="0"><CHAR>{esc(t)}</CHAR>'
                        f'</TEXT></P>')
    doc = ('<?xml version="1.0" encoding="UTF-8" standalone="no"?>\n'
           '<HWPML Version="2.8" SubVersion="8.0.0.0" Style2="embed">'
           f'<HEAD SecCnt="1"><DOCSUMMARY><TITLE>{esc(TITLE)}</TITLE><AUTHOR>{esc(AUTHOR)}</AUTHOR>'
           '</DOCSUMMARY><DOCSETTING><BEGINNUMBER Page="1"/></DOCSETTING>'
           '<MAPPINGTABLE><CHARSHAPELIST Count="1"><CHARSHAPE Id="0" Height="1000"/></CHARSHAPELIST>'
           '</MAPPINGTABLE></HEAD>'
           f'<BODY><SECTION Id="0">{"".join(secs)}</SECTION></BODY><TAIL/></HWPML>')
    open(path, "wb").write(doc.encode("utf-8"))


def make_fodt(path):
    body = []
    for title, ps in CHAPTERS:
        body.append(f'<text:h text:outline-level="1">{esc(title)}</text:h>')
        body.extend(f"<text:p>{esc(p)}</text:p>" for p in ps)
    doc = ('<?xml version="1.0" encoding="UTF-8"?>\n'
           '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" '
           'xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" '
           'xmlns:dc="http://purl.org/dc/elements/1.1/" office:version="1.2" '
           'office:mimetype="application/vnd.oasis.opendocument.text">'
           f'<office:meta><dc:title>{esc(TITLE)}</dc:title>'
           '<dc:description>HIDDEN-META</dc:description></office:meta>'
           '<office:styles/>'
           f'<office:body><office:text>{"".join(body)}</office:text></office:body>'
           '</office:document>')
    open(path, "wb").write(doc.encode("utf-8"))


def hwpx_text(raw):
    """Paragraph text of one section; hp:lineBreak becomes a newline."""
    out = []
    for p in ET.fromstring(raw).iter(f"{{{HP}}}p"):
        parts = []
        for run in p.findall(f"{{{HP}}}run"):
            for t in run.findall(f"{{{HP}}}t"):
                parts.append(t.text or "")
                for br in t:
                    if br.tag == f"{{{HP}}}lineBreak":
                        parts.append("\n" + (br.tail or ""))
        if parts:
            out.append("".join(parts))
    return "\n".join(out)


def verify_hwp_family(out, errors):
    P = lambda n: os.path.join(out, n)
    if open(P("sample.kepub"), "rb").read() != open(P("sample.epub"), "rb").read():
        errors.append("kepub: differs from sample.epub")

    with zipfile.ZipFile(P("sample.hwpx")) as z:
        i0 = z.infolist()[0]
        if i0.filename != "mimetype" or i0.compress_type != zipfile.ZIP_STORED \
                or z.read("mimetype") != b"application/hwp+zip":
            errors.append("hwpx: mimetype not first/stored")
        for n in z.namelist()[1:]:
            ET.fromstring(z.read(n))
        secs = [n for n in z.namelist() if re.fullmatch(r"Contents/section\d+\.xml", n)]
        if secs != [f"Contents/section{i}.xml" for i in HWPX_ZIP_ORDER]:
            errors.append(f"hwpx: physical section order is not 2, 0, 1: {secs}")
        natural = sorted(secs, key=lambda s: int(re.search(r"\d+", s).group()))
        texts = [hwpx_text(z.read(n)) for n in natural]
        for k, t in enumerate(texts):
            if not t.startswith(CHAPTERS[k][0]) or MARKERS[k] not in t \
                    or hangul(t) < MIN_HANGUL_PER_CHAPTER:
                errors.append(f"hwpx: section{k} title/marker/length wrong")
            raw = z.read(natural[k])
            if raw.count(b"<hp:lineBreak/>") != 1 or b"<hp:tbl" not in raw:
                errors.append(f"hwpx: section{k} lacks lineBreak or table")
            if CHAPTERS[k][1][-1] not in t:
                errors.append(f"hwpx: section{k} table text missing")
        check_text("hwpx", "\n".join(texts), errors)

    with zipfile.ZipFile(P("refuse-nosection.hwpx")) as z:
        if any("section" in n for n in z.namelist()):
            errors.append("refuse-nosection.hwpx: has a section")
    try:
        with zipfile.ZipFile(P("broken.hwpx")) as z:
            z.testzip()
        errors.append("broken.hwpx: unexpectedly readable")
    except (zipfile.BadZipFile, EOFError, OSError):
        pass

    root = ET.fromstring(open(P("sample.hml"), "rb").read())
    if root.tag != "HWPML" or root.find("HEAD") is None or root.find("BODY") is None:
        errors.append("hml: HWPML/HEAD/BODY missing")
    else:
        chars = [c.text or "" for c in root.find("BODY").iter("CHAR")]
        if any(p.find("TEXT/CHAR") is None for p in root.find("BODY").iter("P")):
            errors.append("hml: P without TEXT/CHAR")
        check_text("hml", "\n".join(chars), errors)

    root = ET.fromstring(open(P("sample.fodt"), "rb").read())
    O = "{urn:oasis:names:tc:opendocument:xmlns:office:1.0}"
    T = "{urn:oasis:names:tc:opendocument:xmlns:text:1.0}"
    body = root.find(f"{O}body/{O}text")
    if body is None:
        errors.append("fodt: office:body/office:text missing")
    else:
        if len(body.findall(f"{T}h")) != 3:
            errors.append("fodt: not three text:h")
        check_text("fodt", "\n".join("".join(e.itertext()) for e in body
                                     if e.tag in (f"{T}p", f"{T}h")), errors)
        if b"HIDDEN-META" not in open(P("sample.fodt"), "rb").read():
            errors.append("fodt: HIDDEN-META trap missing")


# ---------------------------------------------------------------- RTF -----

def rtf_escape(s):
    out = []
    for ch in s:
        c = ord(ch)
        if ch in "\\{}":
            out.append("\\" + ch)
        elif c < 0x80:
            out.append(ch)
        else:
            for unit in struct.unpack("<%dh" % (len(ch.encode("utf-16-le")) // 2),
                                      ch.encode("utf-16-le")):
                out.append(f"\\u{unit}?")
    return "".join(out)


def rtf_bytes():
    out = [r"{\rtf1\ansi\ansicpg949\deff0\uc1",
           r"{\fonttbl{\f0\fnil\fcharset129 Malgun Gothic;}}",
           r"{\*\generator dsi make_books.py;}",
           r"{\*\dsitestignored HIDDEN-RTF destination must be skipped}",
           r"{\info{\title " + rtf_escape(TITLE) + "}}",
           r"\f0\fs24"]
    for i, (title, ps) in enumerate(CHAPTERS):
        if i:
            out.append(r"\page")
        out.append(r"\pard\sb240\sa120{\b\fs32 " + rtf_escape(title) + r"}\par")
        for p in ps:
            out.append(r"\pard\sa120 " + rtf_escape(p) + r"\par")
    out.append("}")
    return ("\r\n".join(out) + "\r\n").encode("ascii")


# ----------------------------------------------------- PalmDOC / MOBI -----

def palmdoc_compress(data):
    out = bytearray()
    i, n = 0, len(data)
    while i < n:
        # back-reference: length 3..10, distance 1..2047
        best_len, best_dist = 0, 0
        if i >= 1 and n - i >= 3:
            lo = max(0, i - 2047)
            maxl = min(10, n - i)
            j = data.rfind(data[i:i + 3], lo, i + 2)
            while j >= lo and j != -1:
                if j < i:
                    l = 3
                    while l < maxl and data[j + l] == data[i + l]:
                        l += 1
                    if l > best_len:
                        best_len, best_dist = l, i - j
                        if l == maxl:
                            break
                j = data.rfind(data[i:i + 3], lo, j + 2) if j > lo else -1
        if best_len >= 3:
            v = 0x8000 | (best_dist << 3) | (best_len - 3)
            out += struct.pack(">H", v)
            i += best_len
            continue
        c = data[i]
        if c == 0x20 and i + 1 < n and 0x40 <= data[i + 1] <= 0x7F:
            out.append(data[i + 1] ^ 0x80)
            i += 2
            continue
        if c == 0 or 0x09 <= c <= 0x7F:
            out.append(c)
            i += 1
            continue
        # raw run of up to 8 bytes that need escaping
        j = i
        while j < n and j - i < 8 and not (data[j] == 0 or 0x09 <= data[j] <= 0x7F):
            j += 1
        out.append(j - i)
        out += data[i:j]
        i = j
    return bytes(out)


def palmdoc_decompress(data):
    out = bytearray()
    i = 0
    while i < len(data):
        c = data[i]
        i += 1
        if 1 <= c <= 8:
            out += data[i:i + c]
            i += c
        elif c <= 0x7F:
            out.append(c)
        elif c >= 0xC0:
            out += bytes((0x20, c ^ 0x80))
        else:
            v = (c << 8) | data[i]
            i += 1
            dist, length = (v >> 3) & 0x7FF, (v & 7) + 3
            if dist == 0 or dist > len(out):
                raise ValueError("bad PalmDOC back-reference")
            for _ in range(length):
                out.append(out[-dist])
    return bytes(out)


def split_utf8(data, size=4096):
    """Split into records of at most size bytes on UTF-8 character boundaries."""
    recs, i = [], 0
    while i < len(data):
        j = min(i + size, len(data))
        while j < len(data) and (data[j] & 0xC0) == 0x80:
            j -= 1
        recs.append(data[i:j])
        i = j
    return recs


def pdb_file(name, typ, creator, records):
    nrec = len(records)
    hdr = bytearray(name.encode("ascii")[:31].ljust(32, b"\0"))
    t = 0x7C000000  # fixed timestamp for repeatable output
    hdr += struct.pack(">HHIIIIII4s4sIIH", 0, 0, t, t, 0, 0, 0, 0,
                       typ, creator, 0x5D5101, 0, nrec)
    off = 78 + 8 * nrec + 2
    for k, rec in enumerate(records):
        hdr += struct.pack(">IB", off, 0) + (2 * k).to_bytes(3, "big")
        off += len(rec)
    hdr += b"\0\0"
    return bytes(hdr) + b"".join(records)


def parse_pdb(raw):
    name = raw[:32].split(b"\0")[0].decode("ascii")
    typ, creator = raw[60:64], raw[64:68]
    nrec = struct.unpack(">H", raw[76:78])[0]
    offs = [struct.unpack(">I", raw[78 + 8 * k:82 + 8 * k])[0] for k in range(nrec)]
    offs.append(len(raw))
    return name, typ, creator, [raw[offs[k]:offs[k + 1]] for k in range(nrec)]


def make_pdb(path):
    text = flat_text().encode("utf-8")
    recs = split_utf8(text)
    rec0 = struct.pack(">HHIHHI", 1, 0, len(text), len(recs), 4096, 0)
    with open(path, "wb") as f:
        f.write(pdb_file("DSi Synthetic PalmDOC", b"TEXt", b"REAd", [rec0] + recs))


def mobi_html():
    parts = ["<html><head><guide></guide></head><body>"]
    for i, (title, ps) in enumerate(CHAPTERS):
        if i:
            parts.append("<mbp:pagebreak/>")
        parts.append(f"<h2>{esc(title)}</h2>")
        parts.extend(f"<p>{esc(p)}</p>" for p in ps)
    parts.append("</body></html>")
    return "\n".join(parts).encode("utf-8")


def make_kf8(path, *, bad_flow=False):
    """Two KF8 flows followed by a large resource outside the text budget."""
    text = mobi_html()
    body = text + b".HIDDEN { color: blue }"
    recs = [palmdoc_compress(c) for c in split_utf8(body)]
    header = bytearray(264)
    struct.pack_into(">HHIHHHH", header, 0, 2, 0, len(body), len(recs), 4096, 0, 0)
    struct.pack_into(">4sIIIII", header, 16, b"MOBI", 248, 2, 65001, 123, 8)
    struct.pack_into(">II", header, 192, 1 + len(recs), 2)
    fdst = struct.pack(">4sIIIIII", b"FDST", 12, 2, 0,
                       len(body)+7 if bad_flow else len(text), len(text), len(body))
    resources = [] if bad_flow else [bytes(2 * 1024 * 1024)]
    with open(path, "wb") as stream:
        stream.write(pdb_file("Korean KF8", b"BOOK", b"MOBI", [header, *recs, fdst, *resources]))


def make_mobi(path):
    text = mobi_html()
    chunks = split_utf8(text)
    recs = [palmdoc_compress(c) for c in chunks]
    nrec_text = len(recs)
    full_name = TITLE.encode("utf-8")
    flis_idx, fcis_idx = nrec_text + 1, nrec_text + 2
    mobi = bytearray(232)
    mobi[0:4] = b"MOBI"
    struct.pack_into(">IIII I", mobi, 4, 232, 2, 65001, 0x5D5101, 6)
    for off in range(24, 64, 4):          # orth/infl/names/keys/extra0-5 indices
        struct.pack_into(">I", mobi, off, 0xFFFFFFFF)
    struct.pack_into(">IIIIIIII", mobi, 64,
                     nrec_text + 1,               # first non-book index
                     16 + 232,                    # full name offset
                     len(full_name), 0x0412,      # locale ko
                     0, 0, 6,                     # in/out lang, min version
                     0xFFFFFFFF)                  # first image index (none)
    struct.pack_into(">IIIII", mobi, 96, 0, 0, 0, 0, 0)  # huff fields, EXTH flags=0
    struct.pack_into(">IIIII", mobi, 148, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0, 0)  # DRM none
    struct.pack_into(">HHI", mobi, 176, 1, nrec_text, 1)  # first/last content
    struct.pack_into(">IIII", mobi, 184, fcis_idx, 1, flis_idx, 1)
    struct.pack_into(">III", mobi, 208, 0xFFFFFFFF, 0, 0xFFFFFFFF)
    struct.pack_into(">I", mobi, 220, 0xFFFFFFFF)
    struct.pack_into(">II", mobi, 224, 0, 0xFFFFFFFF)  # extra flags=0, INDX none
    rec0 = (struct.pack(">HHIHHHH", 2, 0, len(text), nrec_text, 4096, 0, 0)
            + bytes(mobi) + full_name)
    rec0 += b"\0" * (4 - len(rec0) % 4) + b"\0" * 2048
    flis = b"FLIS" + struct.pack(">IHHIIHHIII", 8, 65, 0, 0, 0xFFFFFFFF, 1, 3, 3, 1, 0xFFFFFFFF)
    fcis = b"FCIS" + struct.pack(">IIIIIHHIHHI", 20, 16, 1, 0, len(text), 0, 32, 8, 1, 1, 0)
    eof = b"\xe9\x8e\x0d\x0a"
    with open(path, "wb") as f:
        f.write(pdb_file("DSi_Synthetic_MOBI", b"BOOK", b"MOBI",
                         [rec0] + recs + [flis, fcis, eof]))


def make_tcr(path):
    # Trivial but valid TCR: dictionary entry k is the single byte k.
    text = flat_text().encode("utf-8")
    dic = b"".join(bytes((1, k)) for k in range(256))
    with open(path, "wb") as f:
        f.write(b"!!8-Bit!!" + dic + text)


# ---------------------------------------------------------------- CBZ -----

def png_rgb(w, h, rgb):
    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data
                + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))
    row = b"\0" + bytes(rgb) * w
    raw = row * h
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9))
            + chunk(b"IEND", b""))


CBZ_PAGES = (("1.png", (255, 0, 0)), ("2.png", (0, 255, 0)), ("10.png", (0, 0, 255)))


def make_cbz(path):
    imgs = {name: png_rgb(96, 128, rgb) for name, rgb in CBZ_PAGES}
    D = zipfile.ZIP_DEFLATED
    write_zip(path, [(n, imgs[n], D) for n in ("10.png", "2.png", "1.png")])


# -------------------------------------------------- compatibility set -----
#
# Extra ZIP/EPUB/CBZ fixtures.  The file name tells test_books.c what to
# expect:
#   reject-open-*    ebook_open() must return NULL.
#   reject-pageN-*   ebook_open() succeeds, ebook_chapter() returns false for
#                    page N (1-based) only; the other pages must still load.
#   images-*.epub    three picture pages coloured red, green, blue.
#   pagesNN-*.cbz    NN pages, page k is RGB(8k, 0, 248).
#   any other name   a normal book with the three standard chapters.
# Defects only touch ZIP headers (sizes, CRC, flags, method) or truncate the
# file.  Nothing is encrypted; the flag alone must be refused.

STORED, DEFLATED = zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED
ENCRYPTED_BIT, STRONG_BIT = 0x0001, 0x0040
RGB_PAGES = ((255, 0, 0), (0, 255, 0), (0, 0, 255))
PAGE_COUNT = 12
DEFLATE_RUN = 100000


def write_zip_levels(path, entries):
    """entries: list of (name, bytes, compress, level or None)."""
    with zipfile.ZipFile(path, "w") as zf:
        for name, data, comp, level in entries:
            zf.writestr(zinfo(name, comp), data, compresslevel=level)


def pad_xhtml(data, size):
    """Grow a chapter to exactly size bytes with an ignorable comment."""
    pad = size - len(data) - len(b"<!---->")
    if pad < 0:
        raise ValueError(f"chapter already {len(data)} bytes, want {size}")
    return data.replace(b"</body>", b"<!--" + b"x" * pad + b"--></body>", 1)


def run_xhtml(data, run):
    return data.replace(b"</body>", b"<!--" + b"x" * run + b"--></body>", 1)


CONTAINER_FMT = """<?xml version="1.0" encoding="UTF-8"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">
<rootfiles>
<rootfile full-path="{}" media-type="application/oebps-package+xml"/>
</rootfiles>
</container>
"""


def opf_bytes(items, spine, uid):
    """items: list of (id, href, media_type)."""
    man = "\n".join(f'<item id="{i}" href="{h}" media-type="{m}"/>' for i, h, m in items)
    sp = "\n".join(f'<itemref idref="{i}"/>' for i in spine)
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="bookid" xml:lang="ko">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
<dc:identifier id="bookid">urn:uuid:5d3f0a6e-1c2b-4e7a-9d10-{uid:012x}</dc:identifier>
<dc:title>{esc(TITLE)}</dc:title>
<dc:language>ko</dc:language>
<meta property="dcterms:modified">2026-01-01T00:00:00Z</meta>
</metadata>
<manifest>
{man}
</manifest>
<spine>
{sp}
</spine>
</package>
""".encode("utf-8")


def epub_entries(opf_path, opf, files, comp=DEFLATED, level=None):
    """files: list of (zip name, bytes, compress, level)."""
    return ([("mimetype", b"application/epub+zip", STORED, None),
             ("META-INF/container.xml", CONTAINER_FMT.format(opf_path).encode(), comp, level),
             (opf_path, opf, comp, level)] + files)


STORED_SIZES = (16383, 16384, 32769)  # around the 16 KiB read piece


def make_stored_epub(path):
    css = "../Styles/s.css"
    files = [(f"OEBPS/Text/c{i + 1}.xhtml",
              pad_xhtml(chapter_xhtml(i, css, False), STORED_SIZES[i]), STORED, None)
             for i in range(3)]
    items = [(f"c{i + 1}", f"Text/c{i + 1}.xhtml", "application/xhtml+xml") for i in range(3)]
    write_zip_levels(path, epub_entries("OEBPS/content.opf",
                                        opf_bytes(items, ["c1", "c2", "c3"], 0x5d5102),
                                        files, STORED))


def make_deflate_epub(path):
    css = "../Styles/s.css"
    ch = [chapter_xhtml(i, css, False) for i in range(3)]
    files = [
        # level 0 = stored blocks inside deflate, many 4 KiB input reads
        ("OEBPS/Text/c1.xhtml", pad_xhtml(ch[0], 65536), DEFLATED, 0),
        # a long run expands far beyond one 16 KiB output step
        ("OEBPS/Text/c2.xhtml", run_xhtml(ch[1], DEFLATE_RUN), DEFLATED, 9),
        ("OEBPS/Text/c3.xhtml", pad_xhtml(ch[2], 16385), DEFLATED, 1),
    ]
    items = [(f"c{i + 1}", f"Text/c{i + 1}.xhtml", "application/xhtml+xml") for i in range(3)]
    write_zip_levels(path, epub_entries("OEBPS/content.opf",
                                        opf_bytes(items, ["c1", "c2", "c3"], 0x5d5103),
                                        files))


# (real name inside the ZIP, href written in OPS/package/content.opf)
RELATIVE_CHAPTERS = (
    ("OPS/Text/제1장 새벽.xhtml",
     "../Text/%EC%A0%9C1%EC%9E%A5%20%EC%83%88%EB%B2%BD.xhtml"),
    ("OPS/Text/part 2/c2.xhtml", "./../Text/./part%202/../part%202/c2.xhtml"),
    ("OPS/Text/c&3%25.xhtml", "../Text/c&amp;3%2525.xhtml"),
)


def make_relative_epub(path, escape=False):
    files = []
    for i, (name, _) in enumerate(RELATIVE_CHAPTERS):
        depth = name.count("/") - 1
        css = "../" * depth + "Styles/s%20s.css"
        files.append((name, chapter_xhtml(i, css, False), DEFLATED, None))
    files.append(("OPS/Styles/s s.css", b"body { margin: 0; }\n", DEFLATED, None))
    items = [(f"c{i + 1}", h, "application/xhtml+xml")
             for i, (_, h) in enumerate(RELATIVE_CHAPTERS)]
    if escape:  # one step above the archive root
        items[2] = ("c3", "../../../c3.xhtml", "application/xhtml+xml")
        files.append(("c3.xhtml", chapter_xhtml(2, "s.css", False), DEFLATED, None))
    items.append(("css", "../Styles/s%20s.css", "text/css"))
    write_zip_levels(path, epub_entries("OPS/package/content.opf",
                                        opf_bytes(items, ["c1", "c2", "c3"], 0x5d5104),
                                        files))


# (image name in ZIP, its href in the OPF, chapter name in ZIP, chapter body)
IMAGE_CHAPTERS = (
    ("OEBPS/Images/page 1.png", "Images/page%201.png", "OEBPS/Text/p1.xhtml",
     '<div><img src="../Images/page%201.png" alt=""/></div>'),
    ("OEBPS/Images/페이지-2.png", "Images/%ED%8E%98%EC%9D%B4%EC%A7%80-2.png",
     "OEBPS/Text/p2.xhtml",
     '<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
     'version="1.1" width="100%" height="100%" viewBox="0 0 96 128">'
     '<image width="96" height="128" '
     'xlink:href="../Images/%ED%8E%98%EC%9D%B4%EC%A7%80-2.png"/></svg>'),
    ("OEBPS/Images/rate%50.png", "Images/rate%2550.png", "OEBPS/Text/sub/p3.xhtml",
     '<div><img src="../../Images/rate%2550.png" alt=""/></div>'),
)


def image_xhtml(body):
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE html>\n'
            '<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">\n'
            '<head><meta charset="UTF-8"/><title></title></head>\n'
            f'<body>{body}</body>\n</html>\n').encode("utf-8")


def make_image_epub(path):
    files, items = [], []
    for i, (img, img_href, chap, body) in enumerate(IMAGE_CHAPTERS):
        files.append((chap, image_xhtml(body), DEFLATED, None))
        files.append((img, png_rgb(96, 128, RGB_PAGES[i]), STORED, None))
        items.append((f"p{i + 1}", chap[len("OEBPS/"):], "application/xhtml+xml"))
        items.append((f"img{i + 1}", img_href, "image/png"))
    write_zip_levels(path, epub_entries("OEBPS/content.opf",
                                        opf_bytes(items, ["p1", "p2", "p3"], 0x5d5105),
                                        files))


def page_name(k):
    return f"ch/page {k:02d}.png" if k <= 6 or k >= 10 else f"ch/page {k}.png"


def make_two_digit_cbz(path):
    pages = {page_name(k): png_rgb(8, 8, (8 * k, 0, 248)) for k in range(1, PAGE_COUNT + 1)}
    junk = [("__MACOSX/ch/._page 01.png", png_rgb(8, 8, (255, 255, 255))),
            ("ch/.thumb.png", png_rgb(8, 8, (255, 255, 0))),
            ("ch/info.txt", b"synthetic comic, no pictures here\n")]
    order = [12, 3, 10, 1, 7, 11, 2, 9, 5, 4, 8, 6]  # neither sorted nor reversed
    entries = [(page_name(k), pages[page_name(k)], DEFLATED if k % 2 else STORED, None)
               for k in order]
    entries.insert(4, junk[0] + (DEFLATED, None))
    entries.insert(8, junk[1] + (DEFLATED, None))
    entries.append(junk[2] + (DEFLATED, None))
    write_zip_levels(path, entries)


def make_rgb_cbz(path):
    write_zip_levels(path, [(f"{i + 1}.png", png_rgb(96, 128, RGB_PAGES[i]), DEFLATED, None)
                            for i in range(3)])


def zip_index(raw):
    """name -> (central header offset, local header offset); plus EOCD offset."""
    eocd = raw.rfind(b"PK\x05\x06")
    count, _, cd = struct.unpack_from("<HII", raw, eocd + 10)
    out, pos = {}, cd
    for _ in range(count):
        n, x, c = struct.unpack_from("<HHH", raw, pos + 28)
        name = raw[pos + 46:pos + 46 + n].decode("utf-8")
        out[name] = (pos, struct.unpack_from("<I", raw, pos + 42)[0])
        pos += 46 + n + x + c
    return out, eocd


def poke(raw, off, fmt, fn):
    struct.pack_into(fmt, raw, off, fn(struct.unpack_from(fmt, raw, off)[0]))


def damage(src, name, central=(), local=()):
    """Return src with header fields changed.  central/local: (offset, fmt, fn)."""
    raw = bytearray(src)
    idx, _ = zip_index(raw)
    c, l = idx[name]
    for off, fmt, fn in central:
        poke(raw, c + off, fmt, fn)
    for off, fmt, fn in local:
        poke(raw, l + off, fmt, fn)
    return bytes(raw)


# central / local header field offsets
C_FLAGS, C_METHOD, C_CRC, C_PACKED = 8, 10, 16, 20
L_FLAGS, L_METHOD, L_CRC, L_PACKED = 6, 8, 14, 18


def make_rejects(out):
    P = lambda n: os.path.join(out, n)
    tmp = P(".base.cbz")
    make_rgb_cbz(tmp)
    cbz = open(tmp, "rb").read()
    os.remove(tmp)
    flip = lambda v: v ^ 0x5A5A5A5A
    sets = {
        "reject-page2-crc.cbz": damage(cbz, "2.png", [(C_CRC, "<I", flip)],
                                       [(L_CRC, "<I", flip)]),
        "reject-page2-packed.cbz": damage(cbz, "2.png", [(C_PACKED, "<I", lambda v: v - 16)],
                                          [(L_PACKED, "<I", lambda v: v - 16)]),
        "reject-page2-encrypted.cbz": damage(
            cbz, "2.png", [(C_FLAGS, "<H", lambda v: v | ENCRYPTED_BIT)],
            [(L_FLAGS, "<H", lambda v: v | ENCRYPTED_BIT)]),
        "reject-page2-local-encrypted.cbz": damage(
            cbz, "2.png", local=[(L_FLAGS, "<H", lambda v: v | STRONG_BIT)]),
        "reject-page2-method.cbz": damage(cbz, "2.png", local=[(L_METHOD, "<H", lambda v: 0)]),
        "reject-open-packed-limit.cbz": damage(cbz, "3.png",
                                               [(C_PACKED, "<I", lambda v: v + 0x10000)]),
        "reject-open-truncated.cbz": cbz[:-1],
    }
    tmp = P(".base.epub")
    make_stored_epub(tmp)
    epub = open(tmp, "rb").read()
    os.remove(tmp)
    sets["reject-page2-crc-stored.epub"] = damage(
        epub, "OEBPS/Text/c2.xhtml", [(C_CRC, "<I", flip)], [(L_CRC, "<I", flip)])
    sets["reject-open-encrypted.epub"] = damage(
        epub, "META-INF/container.xml", [(C_FLAGS, "<H", lambda v: v | ENCRYPTED_BIT)],
        [(L_FLAGS, "<H", lambda v: v | ENCRYPTED_BIT)])
    for n, data in sets.items():
        open(P(n), "wb").write(data)
    make_relative_epub(P("reject-open-escape.epub"), escape=True)


def make_compat(out):
    P = lambda n: os.path.join(out, n)
    make_stored_epub(P("stored-edges.epub"))
    make_deflate_epub(P("deflate-edges.epub"))
    make_relative_epub(P("relative-paths.epub"))
    make_image_epub(P("images-only.epub"))
    make_two_digit_cbz(P(f"pages{PAGE_COUNT}-two-digit.cbz"))
    make_rejects(out)


def epub_spine_texts(z):
    """Follow container -> OPF -> spine like a reader; return chapter bytes."""
    from urllib.parse import unquote
    import posixpath
    cont = ET.fromstring(z.read("META-INF/container.xml"))
    opf_path = cont.find(".//{urn:oasis:names:tc:opendocument:xmlns:container}rootfile"
                         ).get("full-path")
    opf = ET.fromstring(z.read(opf_path))
    O = "{http://www.idpf.org/2007/opf}"
    man = {i.get("id"): i.get("href") for i in opf.iter(O + "item")}
    base = posixpath.dirname(opf_path)
    out = []
    for ref in opf.iter(O + "itemref"):
        p = posixpath.normpath(posixpath.join(base, unquote(man[ref.get("idref")])))
        if p.startswith("../"):
            raise KeyError(p)
        out.append((p, z.read(p)))
    return out


def verify_compat(out, errors):
    P = lambda n: os.path.join(out, n)
    for n in ("stored-edges.epub", "deflate-edges.epub", "relative-paths.epub"):
        with zipfile.ZipFile(P(n)) as z:
            if z.testzip() is not None:
                errors.append(f"{n}: CRC self-check failed")
            texts = epub_spine_texts(z)
            for k, (p, raw) in enumerate(texts):
                ET.fromstring(raw)
                if MARKERS[k] not in html_text(raw):
                    errors.append(f"{n}: chapter {k + 1} marker missing")
            check_text(n, "\n".join(html_text(r) for _, r in texts), errors)
            sizes = [z.getinfo(p).file_size for p, _ in texts]
            kinds = [z.getinfo(p).compress_type for p, _ in texts]
            if n == "stored-edges.epub" and (sizes != list(STORED_SIZES) or set(kinds) != {STORED}):
                errors.append(f"{n}: stored sizes {sizes} kinds {kinds}")
            if n == "deflate-edges.epub" and (sizes[0] != 65536 or sizes[2] != 16385
                                              or sizes[1] < DEFLATE_RUN or set(kinds) != {DEFLATED}):
                errors.append(f"{n}: deflate sizes {sizes}")
            if n == "relative-paths.epub" and not any("%" in p for p, _ in texts):
                errors.append(f"{n}: percent name not exercised")
    with zipfile.ZipFile(P("images-only.epub")) as z:
        for k, ((p, raw), (img, _, _, _)) in enumerate(zip(epub_spine_texts(z), IMAGE_CHAPTERS)):
            if html_text(raw).strip():
                errors.append(f"images-only.epub: page {k + 1} has text")
            png = z.read(img)
            if zlib.decompress(png[41:41 + struct.unpack(">I", png[33:37])[0]])[1:4] != bytes(RGB_PAGES[k]):
                errors.append(f"images-only.epub: {img} wrong colour")
    with zipfile.ZipFile(P(f"pages{PAGE_COUNT}-two-digit.cbz")) as z:
        names = z.namelist()
        pages = sorted((n for n in names if n.startswith("ch/page")),
                       key=lambda s: int(s[len("ch/page "):-4]))
        if pages == names[:PAGE_COUNT] or len(pages) != PAGE_COUNT or z.testzip() is not None:
            errors.append("pages cbz: order or count wrong")
        if sorted(pages) == pages:
            errors.append("pages cbz: plain sort already natural; padding not mixed")
    # Every reject fixture must carry its defect.  Python's zipfile ignores
    # local header flags and method and over-long sizes, so those are checked
    # field by field; the rest must make Python's own reader fail as well.
    def fields(n, name):
        raw = open(P(n), "rb").read()
        idx, eocd = zip_index(raw)
        c, l = idx[name]
        cd = struct.unpack_from("<I", raw, eocd + 16)[0]
        return raw, c, l, cd
    raw, c, l, _ = fields("reject-page2-local-encrypted.cbz", "2.png")
    if not (raw[l + L_FLAGS] & STRONG_BIT) or raw[c + C_FLAGS] & STRONG_BIT:
        errors.append("reject-page2-local-encrypted.cbz: local flag not set alone")
    raw, c, l, _ = fields("reject-page2-method.cbz", "2.png")
    if struct.unpack_from("<H", raw, l + L_METHOD) == struct.unpack_from("<H", raw, c + C_METHOD):
        errors.append("reject-page2-method.cbz: local method equals central")
    raw, c, l, cd = fields("reject-open-packed-limit.cbz", "3.png")
    if l + struct.unpack_from("<I", raw, c + C_PACKED)[0] <= cd:
        errors.append("reject-open-packed-limit.cbz: packed size inside archive")
    header_only = {"reject-page2-local-encrypted.cbz", "reject-page2-method.cbz",
                   "reject-open-packed-limit.cbz"}
    for n in sorted(os.listdir(out)):
        if not n.startswith("reject-") or n in header_only:
            continue
        try:
            with zipfile.ZipFile(P(n)) as z:
                if n.endswith(".epub"):
                    epub_spine_texts(z)
                for info in z.infolist():
                    z.read(info.filename)
            errors.append(f"{n}: Python reads it without error")
        except (zipfile.BadZipFile, RuntimeError, NotImplementedError, EOFError,
                OSError, KeyError, zlib.error):
            pass


# ------------------------------------------------------------ verify ------

class TextGrab(HTMLParser):
    SKIP = {"script", "style", "head"}

    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.depth = 0
        self.out = []

    def handle_starttag(self, tag, attrs):
        if tag in self.SKIP:
            self.depth += 1
        elif tag in ("p", "h1", "h2", "br", "section", "div"):
            self.out.append("\n")

    def handle_endtag(self, tag):
        if tag in self.SKIP and self.depth:
            self.depth -= 1

    def handle_data(self, data):
        if not self.depth:
            self.out.append(data)


def html_text(raw):
    g = TextGrab()
    g.feed(raw.decode("utf-8"))
    return "".join(g.out)


def xml_text(raw):
    return "\n".join(ET.fromstring(raw).itertext())


def hangul(s):
    return sum(1 for ch in s if "\uac00" <= ch <= "\ud7a3")


def check_text(label, text, errors, per_chapter=True):
    if "HIDDEN" in text:
        errors.append(f"{label}: HIDDEN leaked into text")
    pos = [text.find(m) for m in MARKERS]
    if -1 in pos or pos != sorted(pos):
        errors.append(f"{label}: chapter markers missing or out of order {pos}")
    tpos = [text.find(c[0]) for c in CHAPTERS]
    if -1 in tpos or tpos != sorted(tpos):
        errors.append(f"{label}: chapter titles missing or out of order")
    if per_chapter and -1 not in tpos:
        bounds = tpos + [len(text)]
        for k in range(3):
            h = hangul(text[bounds[k]:bounds[k + 1]])
            if h < MIN_HANGUL_PER_CHAPTER:
                errors.append(f"{label}: chapter {k + 1} has only {h} Hangul syllables")


def verify(out):
    errors = []
    P = lambda n: os.path.join(out, n)

    # EPUB
    with zipfile.ZipFile(P("sample.epub")) as z:
        infos = z.infolist()
        first = infos[0]
        if not (first.filename == "mimetype" and first.compress_type == zipfile.ZIP_STORED
                and not first.extra and z.read("mimetype") == b"application/epub+zip"):
            errors.append("epub: mimetype is not the first stored entry")
        with open(P("sample.epub"), "rb") as f:
            if f.read(38)[30:38] != b"mimetype":
                errors.append("epub: mimetype not at offset 30")
        if any(i.compress_type != zipfile.ZIP_DEFLATED for i in infos[1:]):
            errors.append("epub: non-deflated entry after mimetype")
        cont = ET.fromstring(z.read("META-INF/container.xml"))
        rf = cont.find(".//{urn:oasis:names:tc:opendocument:xmlns:container}rootfile")
        opf_path = rf.get("full-path")
        opf = ET.fromstring(z.read(opf_path))
        O = "{http://www.idpf.org/2007/opf}"
        man = {i.get("id"): i.get("href") for i in opf.iter(O + "item")}
        spine = [i.get("idref") for i in opf.iter(O + "itemref")]
        base = opf_path.rsplit("/", 1)[0] + "/"
        from urllib.parse import unquote
        paths = [base + unquote(man[s]) for s in spine]
        if len(spine) != 3:
            errors.append("epub: spine is not 3 items")
        names = [i.filename for i in infos]
        if [names.index(p) for p in paths] == sorted(names.index(p) for p in paths):
            errors.append("epub: ZIP order matches spine order")
        if not all(" " in p for p in paths[:2]) or "%20" not in man["c1"]:
            errors.append("epub: space URIs not exercised")
        texts = []
        for p in paths:
            raw = z.read(p)
            ET.fromstring(raw)  # well-formed XHTML
            texts.append(html_text(raw))
        for k, t in enumerate(texts):
            if MARKERS[k] not in t or hangul(t) < MIN_HANGUL_PER_CHAPTER:
                errors.append(f"epub: chapter {k + 1} body marker/length wrong")
        check_text("epub", "\n".join(texts), errors)
        raw_all = b"".join(z.read(p) for p in paths)
        for h in (b"HIDDEN-SCRIPT", b"HIDDEN-STYLE", b"HIDDEN-COMMENT"):
            if h not in raw_all:
                errors.append(f"epub: {h.decode()} trap missing from source")
        ET.fromstring(z.read("OEBPS/nav.xhtml"))

    # FB2 and FB2.ZIP
    fb2 = open(P("sample.fb2"), "rb").read()
    check_text("fb2", xml_text(fb2).replace(TITLE, "", 1), errors)
    with zipfile.ZipFile(P("sample.fb2.zip")) as z:
        if z.namelist() != ["sample.fb2"] or z.read("sample.fb2") != fb2:
            errors.append("fb2.zip: content differs from sample.fb2")

    # HTML / XHTML
    check_text("html", html_text(open(P("sample.html"), "rb").read()), errors)
    xh = open(P("sample.xhtml"), "rb").read()
    ET.fromstring(xh)
    check_text("xhtml", html_text(xh), errors)

    # DOCX / ODT
    with zipfile.ZipFile(P("sample.docx")) as z:
        for n in z.namelist():
            ET.fromstring(z.read(n))
        check_text("docx", "\n".join(
            t.text or "" for t in ET.fromstring(z.read("word/document.xml")).iter(
                "{http://schemas.openxmlformats.org/wordprocessingml/2006/main}t")), errors)
    with zipfile.ZipFile(P("sample.odt")) as z:
        i0 = z.infolist()[0]
        if i0.filename != "mimetype" or i0.compress_type != zipfile.ZIP_STORED:
            errors.append("odt: mimetype not first/stored")
        for n in z.namelist()[1:]:
            ET.fromstring(z.read(n))
        check_text("odt", xml_text(z.read("content.xml")), errors)

    # RTF: minimal decoder for what we wrote
    rtf = open(P("sample.rtf"), "rb").read().decode("ascii")
    if rtf.count("{") != rtf.count("}") or not rtf.startswith("{\\rtf1"):
        errors.append("rtf: unbalanced or bad header")
    import re
    body = re.sub(r"\{\\\*[^{}]*\}", "", rtf)
    body = re.sub(r"\{\\fonttbl\{[^{}]*\}\}", "", body)
    body = re.sub(r"\{\\info\{[^{}]*\}\}", "", body)
    units = []
    def dec(m):
        return chr(int(m.group(1)) & 0xFFFF)
    body = re.sub(r"\\u(-?\d+)\?", dec, body)
    body = body.encode("utf-16", "surrogatepass").decode("utf-16")
    body = re.sub(r"\\par\b ?", "\n", body)
    body = re.sub(r"\\[a-z]+-?\d* ?", "", body).replace("{", "").replace("}", "")
    check_text("rtf", body, errors)

    # PDB
    name, typ, cr, recs = parse_pdb(open(P("sample.pdb"), "rb").read())
    comp, _, tlen, nrec, rsz, _ = struct.unpack(">HHIHHI", recs[0][:16])
    data = b"".join(recs[1:1 + nrec])
    if (typ, cr, comp, rsz) != (b"TEXt", b"REAd", 1, 4096) or len(data) != tlen:
        errors.append("pdb: bad header")
    check_text("pdb", data.decode("utf-8"), errors)

    # MOBI
    name, typ, cr, recs = parse_pdb(open(P("sample.mobi"), "rb").read())
    r0 = recs[0]
    comp, _, tlen, nrec, rsz, enc, _ = struct.unpack(">HHIHHHH", r0[:16])
    hlen, mtype, cp = struct.unpack(">III", r0[20:32])
    ver = struct.unpack(">I", r0[36:40])[0]
    xflags = struct.unpack(">H", r0[0xF2:0xF4])[0]
    fn_off, fn_len = struct.unpack(">II", r0[84:92])
    if ((typ, cr, comp, rsz, enc) != (b"BOOK", b"MOBI", 2, 4096, 0) or r0[16:20] != b"MOBI"
            or (hlen, mtype, cp, ver, xflags) != (232, 2, 65001, 6, 0)
            or r0[fn_off:fn_off + fn_len].decode("utf-8") != TITLE):
        errors.append("mobi: bad header")
    data = b"".join(palmdoc_decompress(r) for r in recs[1:1 + nrec])
    if len(data) != tlen or any(len(palmdoc_decompress(r)) > 4096 for r in recs[1:1 + nrec]):
        errors.append("mobi: text length mismatch")
    if recs[-1] != b"\xe9\x8e\x0d\x0a" or recs[nrec + 1][:4] != b"FLIS":
        errors.append("mobi: trailing records wrong")
    check_text("mobi", html_text(data), errors)

    # TCR
    tcr = open(P("sample.tcr"), "rb").read()
    pos, dic = 9, []
    for _ in range(256):
        l = tcr[pos]; dic.append(tcr[pos + 1:pos + 1 + l]); pos += 1 + l
    check_text("tcr", b"".join(dic[b] for b in tcr[pos:]).decode("utf-8"), errors)

    # CBZ
    with zipfile.ZipFile(P("sample.cbz")) as z:
        if z.namelist() != ["10.png", "2.png", "1.png"]:
            errors.append("cbz: physical order is not 10, 2, 1")
        for name, rgb in CBZ_PAGES:
            png = z.read(name)
            if png[:8] != b"\x89PNG\r\n\x1a\n" or png[12:16] != b"IHDR" or png[25] != 2:
                errors.append(f"cbz: {name} not an RGB PNG")
            idat = png[33 + 8:33 + 8 + struct.unpack(">I", png[33:37])[0]]
            if zlib.decompress(idat)[1:4] != bytes(rgb):
                errors.append(f"cbz: {name} has wrong colour")
        natural = sorted(z.namelist(), key=lambda s: int(s.split(".")[0]))
        if natural != ["1.png", "2.png", "10.png"]:
            errors.append("cbz: natural sort self-check failed")

    # Broken archives must not open
    for n in ("broken.epub", "broken.cbz"):
        try:
            with zipfile.ZipFile(P(n)) as z:
                z.testzip()
            errors.append(f"{n}: unexpectedly readable")
        except (zipfile.BadZipFile, EOFError, OSError):
            pass
    verify_compat(out, errors)
    verify_hwp_family(out, errors)
    return errors


# -------------------------------------------------------------- main ------

def main(argv):
    if len(argv) != 2:
        print("usage: make_books.py NEW_OUTPUT_DIR", file=sys.stderr)
        return 2
    out = argv[1]
    if os.path.exists(out) and (not os.path.isdir(out) or os.listdir(out)):
        print(f"refusing to write into existing non-empty path: {out}", file=sys.stderr)
        return 2
    os.makedirs(out, exist_ok=True)
    P = lambda n: os.path.join(out, n)

    make_epub(P("sample.epub"))
    fb2 = fb2_bytes()
    open(P("sample.fb2"), "wb").write(fb2)
    write_zip(P("sample.fb2.zip"), [("sample.fb2", fb2, zipfile.ZIP_DEFLATED)])
    open(P("sample.html"), "wb").write(html_bytes(False))
    open(P("sample.xhtml"), "wb").write(html_bytes(True))
    make_docx(P("sample.docx"))
    make_odt(P("sample.odt"))
    open(P("sample.rtf"), "wb").write(rtf_bytes())
    make_pdb(P("sample.pdb"))
    make_mobi(P("sample.mobi"))
    make_kf8(P("sample.azw3"))
    make_kf8(P("reject-page1-flow.kf8"), bad_flow=True)
    make_tcr(P("sample.tcr"))
    make_cbz(P("sample.cbz"))
    with zipfile.ZipFile(P("sample.cbz")) as z:
        for archive, fmt, prefix in (("sample.cbt", tarfile.USTAR_FORMAT, "./pages/"),
                                    ("unicode.tar", tarfile.PAX_FORMAT, "만화/" + "book/"*30),
                                    ("long.cbt", tarfile.GNU_FORMAT, "pictures/"*20)):
            with tarfile.open(P(archive), "w", format=fmt) as t:
                for item in z.infolist():
                    data = z.read(item)
                    head = tarfile.TarInfo(prefix + item.filename)
                    head.size = len(data)
                    t.addfile(head, io.BytesIO(data))
        with open(P("sample.cbt"), "rb") as f:
            raw = bytearray(f.read())
        with open(P("broken.cbt"), "wb") as f:
            f.write(raw[:1024])
        raw[1] ^= 0x40
        with open(P("reject-open-sum.tar"), "wb") as f:
            f.write(raw)
    shutil.copyfile(P("sample.epub"), P("sample.kepub"))
    make_hwpx(P("sample.hwpx"))
    write_zip(P("refuse-nosection.hwpx"), hwpx_entries(sections=False))
    make_hml(P("sample.hml"))
    make_fodt(P("sample.fodt"))
    for src, dst in (("sample.epub", "broken.epub"), ("sample.cbz", "broken.cbz"),
                     ("sample.hwpx", "broken.hwpx")):
        raw = open(P(src), "rb").read()
        open(P(dst), "wb").write(raw[:len(raw) // 2])
    make_compat(out)

    errors = verify(out)
    for n in sorted(os.listdir(out)):
        print(f"{os.path.getsize(P(n)):8d}  {n}")
    if errors:
        for e in errors:
            print("FAIL", e, file=sys.stderr)
        return 1
    print("OK: all fixtures generated and structurally verified")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
