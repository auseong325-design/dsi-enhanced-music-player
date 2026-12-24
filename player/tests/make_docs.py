#!/usr/bin/env python3
"""Document fixtures for test_docs.c. Every file is made here, from nothing.
usage: make_docs.py FOLDER"""
import io
import struct
import sys
import zipfile
import zlib
from pathlib import Path


# PDF ---------------------------------------------------------------------

def predict(rows, width):
    """PNG "up" predictor, as writers use it for cross-reference streams."""
    out, last = b"", bytes(width)
    for i in range(0, len(rows), width):
        row = rows[i:i + width]
        out += b"\2" + bytes((a - b) & 255 for a, b in zip(row, last))
        last = row
    return out


class Pdf:
    def __init__(self, version="1.7"):
        self.data = f"%PDF-{version}\n%\xe2\xe3\xcf\xd3\n".encode("latin-1")
        self.where = {}
        self.packed = {}

    def put(self, number, body):
        self.where[number] = len(self.data)
        body = body if isinstance(body, bytes) else body.encode()
        self.data += b"%d 0 obj\n" % number + body + b"\nendobj\n"

    def stream(self, number, body, entries="", pack=True):
        body = body if isinstance(body, bytes) else body.encode()
        if pack:
            body = zlib.compress(body)
            entries += " /Filter /FlateDecode"
        self.put(number, b"<< /Length %d %s >>\nstream\n" % (len(body), entries.encode()) + body + b"\nendstream")

    def objects(self, number, items):
        """An object stream."""
        head, body = "", ""
        for i, (n, text) in enumerate(items):
            head += f"{n} {len(body)} "
            body += text + "\n"
            self.packed[n] = (number, i)
        self.stream(number, head + body, f"/Type /ObjStm /N {len(items)} /First {len(head)}")

    def table(self, trailer, only=None):
        numbers = sorted(only if only is not None else self.where)
        at = len(self.data)
        text = "xref\n0 1\n0000000000 65535 f \n"
        for n in numbers:
            text += f"{n} 1\n{self.where[n]:010} 00000 n \n"
        self.data += (text + f"trailer\n<< /Size {max(numbers) + 1} {trailer} >>\n").encode()
        return at

    def table_stream(self, number, trailer, only=None):
        at = len(self.data)
        self.where[number] = at
        numbers = sorted(only if only is not None else set(self.where) | set(self.packed))
        rows = b""
        index = ""
        for n in numbers:
            index += f"{n} 1 "
            if n in self.packed:
                rows += struct.pack(">BIB", 2, *self.packed[n])
            else:
                rows += struct.pack(">BIB", 1, self.where[n], 0)
        body = zlib.compress(predict(rows, 6))
        self.data += (b"%d 0 obj\n<< /Type /XRef /Size %d /W [1 4 1] /Index [%s] /Filter /FlateDecode "
                      b"/DecodeParms << /Predictor 12 /Columns 6 >> /Length %d %s >>\nstream\n" % (
                          number, max(numbers) + 1, index.strip().encode(), len(body), trailer.encode())
                      + body + b"\nendstream\nendobj\n")
        return at

    def end(self, at):
        self.data += b"startxref\n%d\n%%%%EOF\n" % at
        return self.data


FONT = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>"


def lines(*texts, font="F1", size=12, top=760):
    out = f"BT /{font} {size} Tf 14 TL 72 {top} Td\n"
    for t in texts:
        out += (t if t.startswith("<") else "(" + t + ")") + " Tj T*\n"
    return out + "ET\n"


def body(pdf, texts, first=3):
    """Catalog, page tree and pages as plain objects."""
    pages = []
    n = first
    for t in texts:
        pdf.stream(n + 1, t)
        pdf.put(n, f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents {n + 1} 0 R "
                   f"/Resources << /Font << /F1 90 0 R /F2 91 0 R >> >> >>")
        pages.append(n)
        n += 2
    pdf.put(90, FONT)
    pdf.put(91, "<< /Type /Font /Subtype /Type0 /BaseFont /AAAAAA+Some /Encoding /Identity-H "
                "/DescendantFonts [92 0 R] /ToUnicode 93 0 R >>")
    pdf.put(92, "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /AAAAAA+Some /DW 1000 "
                "/CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> >>")
    pdf.stream(93, "begincmap 1 begincodespacerange <0000> <ffff> endcodespacerange\n"
                   "2 beginbfchar <0001> <D55C> <0002> <AE00> endbfchar\n"
                   "1 beginbfrange <0010> <0014> <AC00> endbfrange endcmap")
    pdf.put(2, f"<< /Type /Pages /Count {len(pages)} /Kids [{' '.join(f'{p} 0 R' for p in pages)}] >>")
    pdf.put(1, "<< /Type /Catalog /Pages 2 0 R >>")
    return pages


TWO = [lines("First page of the file.") + lines("<00010002>", font="F2", top=700),
       lines("Second page.")]
TWO_WANT = "First page of the file.\n한글\nSecond page.\n"
ROOT = "/Root 1 0 R"


def pdfs():
    p = Pdf("1.4")
    body(p, TWO)
    yield "table.pdf", p.end(p.table(ROOT)), TWO_WANT

    p = Pdf()
    body(p, TWO)
    yield "stream.pdf", p.end(p.table_stream(95, ROOT)), TWO_WANT

    # Everything but the content in object streams, as office programs do
    p = Pdf()
    q = Pdf()
    pages = body(q, TWO)
    p.stream(4, TWO[0])
    p.stream(6, TWO[1])
    p.stream(93, "beginbfchar <0001> <D55C> <0002> <AE00> endbfchar")
    items = [(1, "<< /Type /Catalog /Pages 2 0 R >>"),
             (2, "<< /Type /Pages /Count 2 /Kids [3 0 R 5 0 R] /Resources 80 0 R /MediaBox [0 0 595 842] >>"),
             (80, "<< /Font 81 0 R >>"), (81, "<< /F1 90 0 R /F2 91 0 R >>"), (90, FONT)]
    items += [(n, f"<</Type/Page/Parent 2 0 R/Contents {n + 1} 0 R>>") for n in pages]
    more = [(91, "<</Type/Font/Subtype/Type0/BaseFont/Some/Encoding/Identity-H/DescendantFonts[92 0 R]/ToUnicode 93 0 R>>"),
            (92, "<</Type/Font/Subtype/CIDFontType2/BaseFont/Some/CIDToGIDMap/Identity/W[1[1000 1000]]>>")]
    p.objects(70, items)
    p.objects(71, more)
    good = p.end(p.table_stream(95, ROOT))
    yield "packed.pdf", good, TWO_WANT
    # The same with a useless end: found again by looking for objects
    yield "torn.pdf", good[:good.rindex(b"startxref")] + b"startxref\n7\n%%EOF\n", TWO_WANT
    yield "cut.pdf", good[:good.index(b"95 0 obj") + 40], TWO_WANT

    # Old readers see a table, new ones also the stream of it
    p = Pdf()
    q = Pdf()
    body(p, TWO)
    del p.where[90]
    p.objects(70, [(90, FONT)])
    hidden = p.table_stream(95, "", only=[90])
    yield "hybrid.pdf", p.end(p.table(ROOT + f" /XRefStm {hidden}", only=set(p.where) - {95, 70} | {70})), TWO_WANT

    # Two saves: the second one changes page 2 and adds page 3
    p = Pdf()
    body(p, TWO)
    old = p.table(ROOT)
    p.end(old)
    p.stream(6, lines("Changed page."))
    p.stream(31, lines("Third page."))
    p.put(30, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents 31 0 R "
              "/Resources << /Font << /F1 90 0 R >> >> >>")
    p.put(2, "<< /Type /Pages /Count 3 /Kids [3 0 R 5 0 R 30 0 R] >>")
    yield "saved.pdf", p.end(p.table(ROOT + f" /Prev {old}", only=[2, 6, 30, 31])), \
        "First page of the file.\nChanged page.\nThird page.\n"

    # The older table names itself as the one before
    p = Pdf()
    body(p, TWO)
    at = len(p.data)
    yield "circle.pdf", p.end(p.table(ROOT + f" /Prev {at}")), TWO_WANT

    # Linearized: the table of the first page stands at the front, the other at the end
    p = Pdf()
    p.put(60, "<< /Linearized 1 /L 0 /O 3 /E 0 /N 2 /T 0 >>")
    q = Pdf()
    q.data = p.data
    front = len(p.data)
    hole = b" " * 900
    p.data += hole
    body(p, TWO)
    rest = p.table("", only=[5, 6, 93])
    main = p.data + b"startxref\n0\n%%EOF\n"
    q.where = dict(p.where)
    q.data = b""
    q.table(ROOT + f" /Prev {rest}", only=set(p.where) - {5, 6, 93, 95})
    head = q.data + b"startxref\n0\n%%EOF\n"
    assert len(head) <= len(hole)
    data = main[:front] + head + b" " * (len(hole) - len(head)) + main[front + len(hole):]
    yield "linear.pdf", data.replace(b"startxref\n0\n%%EOF\n", b"", 1) + b"startxref\n%d\n%%%%EOF\n" % front, TWO_WANT

    p = Pdf()
    body(p, TWO)
    p.put(40, "<< /Filter /Standard /V 2 /R 3 /Length 128 /P -44 /O (%s) /U (%s) >>" % ("o" * 32, "u" * 32))
    yield "locked.pdf", p.end(p.table(ROOT + " /Encrypt 40 0 R /ID [<00> <00>]")), "! 암호"

    # Nothing to read on the first page: an empty one, then only a drawing
    p = Pdf()
    body(p, ["", "0 0 100 100 re f\n" * 30, lines("Text at last.")])
    yield "blank.pdf", p.end(p.table(ROOT)), "빈 쪽이에요.\n글자를 꺼낼 수 없는 쪽이에요. PC에서\nText at last.\n"

    # A heading, a paragraph over several lines with a divided word, a list
    text = lines("Large Title", size=24) + lines(
        "This paragraph is long enough to need several lines of the page and it",
        "must become one paragraph again, also where a word was di-",
        "vided at the end of a line. It ends here.", top=700) + lines(
        "\\225 first entry", "\\225 second entry", top=620)
    p = Pdf()
    body(p, [text])
    yield "layout.pdf", p.end(p.table_stream(95, ROOT)), \
        "# Large Title\nparagraph again, also where a word was divided\n" \
        "at the end of a line. It ends here.\n• first entry\n• second entry\n"
    yield "empty.pdf", b"%PDF-1.7\nnothing at all\n", "! PC"


# Markdown and tables -----------------------------------------------------

MARKDOWN = """# 여행 *준비* 목록

할 일과 **가져갈 것**을 [한곳에](https://example.org/a) 적는다.

- [x] 표 예매
- [ ] 짐 싸기
  - 옷은 사흘 치만 가져가고 두꺼운 외투는 입고 간다. 우산도 하나 챙긴다.
    1. 양말

> 비가 오면 실내로 간다. 표는 전날까지 바꿀 수 있고 그다음에는 바꿀 수 없다.

| 날짜 | 할 일 | 비용 |
|------|:-----|----:|
| 1일 | 바다까지 걷기 | 0 |
| 2일 | 시장 구경, 점심, 박물관 | 25,000 |
| 3일 | 돌아오기 | 48,500 |

```python
def total(a, b):
    return a + b  # *raw*
```

---

## 끝

A line that an editor wrapped at some column of the page, so that
the next line has to follow it directly.
"""

MARKDOWN_WANT = """# 여행 준비 목록
할 일과 가져갈 것을 한곳에 적는다.
▣ 표 예매
□ 짐 싸기
  ◦ 옷은 사흘 치만 가져가고 두꺼운 외투는
   입고 간다. 우산도 하나 챙긴다.
    1. 양말
> 비가 오면 실내로 간다. 표는 전날까지
> 바꿀 수 있고 그다음에는 바꿀 수 없다.
= 날짜 | 할 일 | 비용
1일 | 바다까지 걷기 | 0
2일 | 시장 구경, 점심, 박물관 | 25,000
` def total(a, b):
`     return a + b  # *raw*
----
# 끝
"""


def tables():
    yield "trip.md", MARKDOWN.encode(), MARKDOWN_WANT
    yield "empty.md", b"\n", ""
    rows = "번호,이름,값\n" + "".join(f"{i},항목 {i},{i * 1.5:.1f}\n" for i in range(1, 400))
    yield "long.csv", rows.encode("cp949"), "= 번호 | 이름 | 값\n1 | 항목 1 | 1.5\n= 번호 | 이름 | 값\n399 | 항목 399 | 598.5\n"
    wide = "No;Name;Street;City;Phone;Mail;Remark\r\n"
    for i in range(1, 40):
        wide += f'{i};"Person ""{i}""";Long Street Name {i};Some City;010-0000-{i:04};p{i}@example.org;'
        wide += '"Text in quotes; with a mark\r\nand a line that is long enough to be wrapped twice"\r\n'
    yield "wide.csv", wide.encode(), '= No: 1\nName: Person "1"\nMail: p1@example.org\n' \
        'Remark: Text in quotes; with a mark and a line\n that is long enough to be wrapped twice\n= No: 39\n'
    yield "tabs.tsv", b"a\tb\tc\n1\t2\t3\n\t\t\nx\ty\tz\n", "= a | b | c\n1 | 2 | 3\nx | y | z\n"
    cells = "\n".join("|".join(f"r{r}c{c} " + "word " * (c * 2) for c in range(4)) for r in range(60))
    yield "tall.md", ("a|b|c|d\n-|-|-|-\n" + cells + "\n\nend\n").encode(), "= a | b | c | d\nr59c0 | r59c1  | r59c2 word  | r59c3 word word\n | word  | word word  | word word word\n | word | word | word\nend\n"
    yield "words.csv", "하나\n둘\n셋\n".encode(), "하나\n둘\n셋\n"


# Encodings ---------------------------------------------------------------

JAPANESE = """夜の音楽
窓を少し開けて、雨の音を聞いた。
アルバムを一枚えらぶ。
「もう一度、最初から」と彼は言った。
東京駅まで歩いて二十分ほどです。
コーヒーを飲みながら本を読む
それでも時間はゆっくり進む。
ＡＢＣと１２３、そして記号★
ギターとピアノの録音です
春になったら、また会いましょう。
"""

KOREAN = """밤의 음악
창문을 조금 열고 빗소리를 들었다.
앨범을 한 장 골랐다.
"처음부터 다시" 라고 그는 말했다.
역까지 걸어서 이십 분쯤 걸린다.
커피를 마시며 책을 읽는다
똠방각하 펲시콜라 쌰랑 뷁
漢字와 한글을 섞어 쓴 文章
ㅋㅋㅋㅋ ㅠㅠ ㅎㅎ 진짜?
봄이 오면 또 만나자.
"""


def encodings():
    import random
    dice = random.Random(5)
    japanese, korean = JAPANESE.splitlines(), KOREAN.splitlines()
    for name in ("shift_jis", "euc_jp"):
        yield f"ja-{name}.txt", JAPANESE.encode(name), JAPANESE
        yield f"ja-{name}-mix.txt", ("Track 01\n" + JAPANESE + "OK\n").replace("\n", "\r\n").encode(name), "Track 01\n" + JAPANESE
        yield f"ja-{name}.csv", "曲名,演奏者,分\nよるのうた,すずき,3\nあさのひかり,やまだ,4\n".encode(name), \
            "= 曲名 | 演奏者 | 分\nよるのうた | すずき | 3\n"
    yield "ja-narrow.txt", "ｶﾀｶﾅ と ひらがな\nﾃｽﾄ の おと\n".encode("shift_jis"), "ｶﾀｶﾅ と ひらがな\nﾃｽﾄ の おと\n"
    # Valid CP949 stays Korean, however odd it is.
    odd = {
        "chat": "ㅋㅋㅋㅋㅋㅋㅋㅋ\nㅠㅠㅠㅠㅜㅜ\nㅇㅇ ㄴㄴ ㄱㄱ ㅎㅎ\nㅇㅋ ㄷㄷ ㅊㅋ ㅈㅅ ㅅㄱ\n",
        "letters": "".join(chr(c) + ("\n" if c % 13 == 0 else "") for c in range(0x3131, 0x3164)) + "\n",
        "old": "옛글자 ㅥㅦㅧㅨㅩ\nㅪㅫㅬㅭㅮㅯㅰㅱ\nㅲㅳㅴㅵㅶㅷㅸㅹㅺ\nㆁㆂㆃㆄㆅㆆㆇㆈ\n",
        "rare": "갂갃갅갆갋\n꺍꺎꺏꺐꺑꺒\n갘갞갟갡갢갣갥\n뷁쀍쀎쀏\n",
        "hanja": "漢字文章\n天地玄黃宇宙洪荒\n日月山川草木東西\n",
        "kana": "가나다 ひらがな 표\nあいうえお 와 カタカナ\nのはをにで 는 조사\n",
        "one": "한\n",
        "signs": "『제목』 ㈜○○ ㎏ ㎡\n①②③ →←↑↓ ★☆\n",
    }
    for name, text in odd.items():
        yield f"ko-{name}.txt", text.encode("cp949"), text
    yield "ko-text.txt", KOREAN.encode("cp949"), KOREAN
    table = "".join(bytes([a, b]).decode("cp949", "ignore") + ("\n" if b == 0xc0 or b == 0xfe else "")
                    for a in range(0xb0, 0xc9) for b in range(0xa1, 0xff))
    yield "ko-table.txt", table.encode("cp949"), ""
    yield "ko-uhc.txt", "".join(chr(c) + ("\n" if c % 16 == 0 else "") for c in range(0xac00, 0xd7a4)).encode("cp949"), \
        "각갂갃간갅갆갇갈갉갊갋갌갍갎갏감\n"
    # Pieces of both, and strings of characters chosen by lot
    for i in range(120):
        text = "\n".join(dice.sample(korean, dice.randint(1, 5))) + "\n"
        yield f"mix/ko-{i}.txt", text.encode("cp949"), text
        text = "".join(chr(dice.choice((dice.randint(0xac00, 0xd7a3), dice.randint(0x3131, 0x318e), 0x20,
                                        dice.randint(0xac00, 0xd7a3)))) for _ in range(dice.randint(2, 16))).strip()
        text = " ".join(text.split()).replace("\u3164", "")
        if text:
            yield f"mix/lot-{i}.txt", (text + "\n").encode("cp949"), text + "\n"
        for name in ("shift_jis", "euc_jp"):
            text = "\n".join(dice.sample(japanese, dice.randint(3, 6))) + "\n"
            yield f"mix/{name}-{i}.txt", text.encode(name), text


# HWP 5 -------------------------------------------------------------------

def compound(streams, shift=9, filler=0):
    """A compound file from {name: bytes}. Small ones go to the mini stream."""
    size, end, free = 1 << shift, 0xfffffffe, 0xffffffff
    sectors, fat = [], []

    def store(data):
        if not data:
            return end
        first = len(sectors)
        for i in range(0, len(data), size):
            sectors.append(data[i:i + size].ljust(size, b"\0"))
            fat.append(len(sectors))
        fat[-1] = end
        return first

    if filler:
        store(bytes(filler))
    entries, mini, table = [], b"", []
    for name, data in streams.items():
        if len(data) >= 4096:
            # Not in one piece: other data between the sectors
            first = len(sectors)
            for i in range(0, len(data), size):
                if i % (size * 5) == 0:
                    store(b"\x55" * size)
                    if i:
                        fat[last] = len(sectors)
                    else:
                        first = len(sectors)
                last = len(sectors)
                sectors.append(data[i:i + size].ljust(size, b"\0"))
                fat.append(last + 1)
            fat[last] = end
        else:
            first = len(table)
            n = (len(data) + 63) // 64
            table += list(range(first + 1, first + n)) + [end]
            mini += data.ljust(n * 64, b"\0")
        entries.append((name, 2, first, len(data)))
    entries.insert(0, ("Root Entry", 5, store(mini), len(mini)))
    small = store(struct.pack("<%dI" % len(table), *table))
    body = b""
    for name, kind, first, n in entries:
        code = name.encode("utf-16-le") + b"\0\0"
        body += code.ljust(64, b"\0") + struct.pack("<HBB3I", len(code), kind, 1, free, free, 1 if kind == 5 else free) \
            + bytes(36) + struct.pack("<IQ", first, n)
    directory = store(body)
    per = size // 4
    count = 0
    while count * per < len(fat) + count + max(0, count - 109 + per - 2) // (per - 1):
        count += 1
    where = list(range(len(sectors), len(sectors) + count))
    fat += [0xfffffffd] * count
    more, spare = end, where[109:]
    lists = [spare[i:i + per - 1] for i in range(0, len(spare), per - 1)]
    extra = b""
    if lists:
        more = len(fat)
        for i, part in enumerate(lists):
            part = part + [free] * (per - 1 - len(part))
            extra += struct.pack("<%dI" % per, *part, more + i + 1 if i + 1 < len(lists) else end)
            fat.append(0xfffffffc)
    fat += [free] * (count * per - len(fat))
    head = bytes.fromhex("d0cf11e0a1b11ae1") + bytes(16) + struct.pack("<5H", 0x3e, 3 if shift == 9 else 4, 0xfffe, shift, 6)
    head += bytes(10) + struct.pack("<9I", count, directory, 0, 4096, small, 1, more, len(lists), 0)[:32]
    first = (where + [free] * 109)[:109]
    head += struct.pack("<109I", *first)
    return head.ljust(size, b"\0") + b"".join(sectors) + struct.pack("<%dI" % len(fat), *fat) + extra


def record(tag, level, data):
    head = tag | level << 10
    if len(data) >= 0xfff:
        return struct.pack("<II", head | 0xfff << 20, len(data)) + data
    return struct.pack("<I", head | len(data) << 20) + data


def wide(text):
    return text.encode("utf-16-le")


def paragraph(text, level=0, shape=0, style=0, objects=()):
    """A paragraph. Every "\\x0b" is the place of the next object."""
    codes = b""
    left = list(objects)
    for c in text:
        if c == "\x0b":
            mark = left.pop(0)[1][:4]
            place = {b"dces": 2, b" lbt": 11, b" osg": 11, b"deqe": 11, b"onta": 18, b"tudt": 23}.get(mark, 17)
            codes += struct.pack("<H", place) + mark + bytes(8) + struct.pack("<H", place)
        elif c == "\t":
            codes += struct.pack("<8H", 9, 0, 0, 0, 0, 0, 0, 9)
        elif c == "\n":
            codes += struct.pack("<H", 10)
        else:
            codes += wide(c)
    codes += struct.pack("<H", 13)
    out = record(0x42, level, struct.pack("<IIHBB", len(codes) // 2 | 1 << 31, 0, shape, style, 0) + bytes(12))
    if text:
        out += record(0x43, level + 1, codes)
    out += record(0x44, level + 1, bytes(8)) + record(0x45, level + 1, bytes(36))
    for items, head in objects:
        out += record(0x47, level + 1, head) + b"".join(make(level + 2) for make in items)
    return out


def cell(col, row, paragraphs, across=1, down=1):
    def make(level):
        out = record(0x48, level, struct.pack("<HI5H", len(paragraphs), 0, 0, col, row, across, down) + bytes(20))
        # The first word is a count of 16 bits and two unused bytes.
        return out + b"".join(p(level) if callable(p) else paragraph(p, level) for p in paragraphs)
    return make


def grid(rows, cols, cells, caption=None):
    items = []
    if caption:
        items.append(lambda level: record(0x48, level, struct.pack("<HIH", 1, 0, 0) + bytes(14)) + paragraph(caption, level))
    items.append(lambda level: record(0x4d, level, struct.pack("<IHH", 0, rows, cols) + bytes(10)))
    return items + cells, b" lbt" + bytes(40)


def table_of(rows, **more):
    return grid(len(rows), max(map(len, rows)), [cell(x, y, [t]) for y, row in enumerate(rows) for x, t in enumerate(row)], **more)


def listed(head, paragraphs):
    return [lambda level: record(0x48, level, struct.pack("<HI", len(paragraphs), 0) + bytes(10))
            + b"".join(paragraph(p, level) for p in paragraphs)], head


def styles():
    """Shapes: 0 plain, 1 to 3 outline, 4 and 5 numbers, 6 bullet"""
    def numbering(forms):
        out = b""
        for text, kind in forms:
            out += struct.pack("<IHHI", 12 | kind << 5, 0, 50, 0xffffffff) + struct.pack("<H", len(text)) + wide(text)
        return record(0x17, 1, out + struct.pack("<H", 0) + struct.pack("<7I", *[1] * 7))

    out = numbering([("제^1장", 0), ("^2.", 8), ("^3)", 0), ("^4)", 8), ("(^5)", 0), ("(^6)", 8), ("^7", 1)])
    out += numbering([("^1.", 0), ("^1.^2.", 0), ("^3)", 5), ("^4", 2), ("^5", 3), ("^6", 10), ("^7", 12)])
    out += record(0x18, 1, struct.pack("<IHHI", 0, 0, 50, 0xffffffff) + struct.pack("<H", 0xf06c) + bytes(8))
    for kind, level, number in ((0, 0, 0), (1, 0, 0), (1, 1, 0), (1, 2, 0), (2, 0, 2), (2, 1, 2), (3, 0, 1), (2, 2, 2)):
        out += record(0x19, 1, struct.pack("<I", kind << 23 | level << 25) + bytes(24) + struct.pack("<HH", 0, number) + bytes(22))
    for name in ("바탕글", "제목"):
        out += record(0x1a, 1, struct.pack("<H", len(name)) + wide(name) + struct.pack("<H", 0) + bytes(10))
    return out


def hwp(*sections, pack=True, flags=0, preview="", info=None, head=b"HWP Document File", damage=None, **more):
    def squeeze(data):
        if not pack:
            return data
        z = zlib.compressobj(9, zlib.DEFLATED, -15)
        return z.compress(data) + z.flush()

    streams = {"FileHeader": head.ljust(32, b"\0") + struct.pack("<II", 0x5000500, flags | pack) + bytes(216)}
    streams["DocInfo"] = squeeze(styles() if info is None else info)
    for i, s in enumerate(sections):
        streams[f"Section{i}"] = squeeze(s)
        if damage is not None:
            streams[f"Section{i}"] = damage
    streams["PrvText"] = wide(preview)
    streams["\5HwpSummaryInformation"] = bytes(300)
    return compound(streams, **more)


def hangul():
    first = ([lambda level: record(0x49, level, bytes(40))], b"dces" + bytes(14) + struct.pack("<H", 1) + bytes(20))
    note = lambda n, text: \
        ([lambda level: record(0x48, level, struct.pack("<HI", 1, 0) + bytes(10)) + paragraph(
            "\x0b " + text, level, objects=[([], b"onta" + struct.pack("<IHHHH", 1, n, 0, 0, 0x29))])],
         b"  nf" + struct.pack("<I", n) + bytes(8))
    text = paragraph("\x0b봄 여행 계획", style=1, objects=[first])
    text += paragraph("우리는 4월에 기차를 타고\t남쪽으로 간다.\x0b 비가 와도 간다.", objects=[note(1, "꽃이 피는 때에 맞춘다.")])
    text += paragraph("준비", shape=1) + paragraph("옷", shape=2) + paragraph("가벼운 외투", shape=4) + paragraph("우산", shape=4)
    text += paragraph("접는 것", shape=5) + paragraph("작은 것", shape=5) + paragraph("모자", shape=4)
    text += paragraph("먹을 것", shape=2) + paragraph("물", shape=6) + paragraph("빵", shape=6) + paragraph("") + paragraph("일정", shape=1)
    text += paragraph("\x0b", objects=[table_of([["날", "곳", "값"], ["첫날", "바닷가", "12,000"], ["둘째 날", "섬", "9,500"]], caption="표 1. 가는 곳")])
    text += paragraph("첫 줄\n둘째 줄")
    want = "# 봄 여행 계획\n> [1] 꽃이 피는 때에 맞춘다.\n# 제1장 준비\n# 가. 옷\n1. 가벼운 외투\n2. 우산\n  2.1. 접는 것\n" \
        "  2.2. 작은 것\n3. 모자\n# 나. 먹을 것\n● 물\n● 빵\n# 제2장 일정\n표 1. 가는 곳\n= 날 | 곳 | 값\n첫날 | 바닷가 | 12,000\n" \
        "둘째 날 | 섬 | 9,500\n첫 줄\n둘째 줄\n"
    yield "hwp-text.hwp", hwp(text), want
    yield "hwp-plain.hwp", hwp(text, pack=False), want
    yield "hwp-large.hwp", hwp(text + paragraph("긴 글이 이어진다. " * 30) * 400 + paragraph("끝"), pack=False), want + "끝\n"
    yield "hwp-sector.hwp", hwp(text * 40, pack=False, shift=12), want
    yield "hwp-far.hwp", hwp(text, pack=False, filler=9 << 20), want
    yield "hwp-parts.hwp", hwp(*[paragraph(f"{i}번째 구역") for i in range(12)]), "0번째 구역\n1번째 구역\n9번째 구역\n10번째 구역\n11번째 구역\n"

    # A form: joined cells, a heading over all columns, a table in a cell
    banner = grid(3, 3, [cell(0, 0, ["신청서"], across=3)] + [cell(x, y, [t]) for y, row in enumerate(
        (["이름", "나이", "사는 곳"], ["김봄", "21", "바닷가"]), 1) for x, t in enumerate(row)])
    form = grid(3, 4, [cell(0, 0, ["이름"]), cell(1, 0, ["김봄"], across=3), cell(0, 1, ["전화"]), cell(1, 1, ["123-4567"]),
                       cell(2, 1, ["나이"]), cell(3, 1, ["21"]), cell(0, 2, ["하고 싶은 말"], across=2), cell(2, 2, ["첫 문단", "둘째 문단"], across=2)])
    frame = grid(1, 1, [cell(0, 0, ["알림", "문은 여섯 시에 닫는다."])])
    nested = grid(2, 2, [cell(0, 0, ["밖"]), cell(1, 0, ["값"]), cell(0, 1, ["안쪽"]),
                         cell(1, 1, [lambda level: paragraph("\x0b", level, objects=[table_of([["ㄱ", "ㄴ"], ["ㄷ", "ㄹ"]])])])])
    blank = table_of([["", ""], ["", ""]])
    text = b"".join(paragraph("\x0b", objects=[t]) for t in (banner, form, frame, nested, blank)) + paragraph("끝")
    yield "hwp-tables.hwp", hwp(text, pack=False), "신청서\n= 이름 | 나이 | 사는 곳\n김봄 | 21 | 바닷가\n이름 │ 김봄\n전화 │ 123-4567 │ 나이 │ 21\n" \
        "하고 싶은 말\n첫 문단\n둘째 문단\n알림\n문은 여섯 시에 닫는다.\n= 밖 | 값\n안쪽 | ㄱ ㄴ ㄷ ㄹ\n끝\n"

    box = listed(b" osg" + bytes(40), ["그림 옆의 글", "둘째 줄"])
    ruby = ([], b"tudt" + struct.pack("<H", 2) + wide("漢字") + struct.pack("<H", 2) + wide("한자") + bytes(12))
    formula = ([lambda level: record(0x58, level, struct.pack("<IH", 0, 9) + wide("a^2 +b^2=") + bytes(8))], b"deqe" + bytes(40))
    header = listed(b"daeh" + bytes(8), ["머리말은 안 보인다"])
    text = paragraph("앞\x0b뒤", objects=[box]) + paragraph("\x0b를 읽는다", objects=[ruby]) + paragraph("식 \x0b", objects=[formula])
    text += paragraph("\x0b본문만", objects=[header]) + paragraph("짝 \U0001f600 \U0002a6a5 기호 \uf0a7 \U000f02b1 끝")
    yield "hwp-objects.hwp", hwp(text, pack=False), "앞\n그림 옆의 글\n둘째 줄\n뒤\n漢字(한자)를 읽는다\n식 a^2 +b^2=\n본문만\n짝 \U0001f600 \U0002a6a5 기호 ■ ① 끝\n"

    yield "hwp-empty.hwp", hwp(paragraph("")), "> 글자가 없는 쪽이에요.\n"
    yield "hwp-password.hwp", hwp(text, flags=2), "! 암호가 걸린 문서예요\n"
    yield "hwp-copy.hwp", hwp(text, flags=4), "! 배포용 문서라서 열 수 없어요\n"
    yield "hwp-old.hwp", b"HWP Document File V3.00 \x1a\1\2\3\4\5" + bytes(4000), "! 한글 프로그램에서 HWPX로 저장하세요\n"
    yield "hwp-other.hwp", hwp(text, head=b"Another file"), "! 책 형식 또는 인코딩 확인\n"
    yield "hwp-torn.hwp", hwp(text, preview="미리 보는 글\r\n둘째 줄", damage=b"\xff" * 700), \
        "> 본문이 손상되어 미리보기만 보여요.\n미리 보는 글\n둘째 줄\n"
    yield "hwp-lists.hwp", hwp(paragraph("번호가 없어도 읽는다", shape=5), info=b"\xff" * 50), "번호가 없어도 읽는다\n"


# PPTX and XLSX -----------------------------------------------------------

XML = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
RELATIONS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"


def package(parts, pack=True):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED if pack else zipfile.ZIP_STORED) as z:
        for name, data in parts.items():
            z.writestr(zipfile.ZipInfo(name, (2026, 1, 2, 3, 4, 6)), XML + data, z.compression)
    return out.getvalue()


def relations(targets):
    return "<Relationships>" + "".join(f'<Relationship Id="rId{i}" Type="{RELATIONS}/x" Target="{t}"/>'
                                       for i, t in enumerate(targets, 1)) + "</Relationships>"


def slides():
    def shape(paragraphs, kind=None):
        ph = "" if kind is None else f'<p:nvPr><p:ph {kind}/></p:nvPr>'
        body = "".join(p if p.startswith("<") else f"<a:p><a:r><a:rPr lang=\"ko-KR\"/><a:t>{p}</a:t></a:r></a:p>" for p in paragraphs)
        return f"<p:sp><p:nvSpPr>{ph}</p:nvSpPr><p:txBody><a:bodyPr/>{body}</p:txBody></p:sp>"

    def slide(*shapes):
        return "<p:sld xmlns:a=\"a\" xmlns:p=\"p\"><p:cSld><p:spTree>" + "".join(shapes) + "</p:spTree></p:cSld></p:sld>"

    def item(text, head):
        return f"<a:p><a:pPr {head}</a:pPr><a:r><a:t>{text}</a:t></a:r></a:p>"

    grid = "".join(f"<a:tr h=\"1\">" + "".join(f"<a:tc><a:txBody><a:p><a:r><a:t>{c}</a:t></a:r></a:p></a:txBody></a:tc>" for c in row) + "</a:tr>"
                   for row in (("곳", "값"), ("바닷가", "12,000"), ("섬", "9,500")))
    first = slide(shape(["사진 &amp; 여행"], 'type="subTitle" idx="1"'), shape(["봄 여행"], 'type="ctrTitle"'), shape(["3"], 'type="sldNum"'))
    second = slide(
        shape(["준비할 것"], 'type="title"'),
        shape(["옷", item("가벼운 외투", 'lvl="1">'), item("표시 없음", "><a:buNone/>"), item("하나", '><a:buAutoNum type="arabicPeriod"/>'),
               item("둘", '><a:buAutoNum type="arabicPeriod"/>'), "<a:p><a:r><a:t>두 </a:t></a:r><a:r><a:t>조각</a:t></a:r><a:br/><a:r><a:t>다음 줄</a:t></a:r></a:p>",
               "<a:p><a:endParaRPr/></a:p>"], 'idx="1"'),
        '<p:graphicFrame><a:graphic><a:tbl><a:tblPr firstRow="1"/><a:tblGrid/>' + grid + "</a:tbl></a:graphic></p:graphicFrame>",
        "<mc:AlternateContent><mc:Choice>" + shape(["새 글"]) + "</mc:Choice><mc:Fallback>" + shape(["옛 글"]) + "</mc:Fallback></mc:AlternateContent>",
        shape([item("별표", '><a:buChar char="*"/>'), item("그림 글자", '><a:buChar char="&#xF0A7;"/>')]))
    parts = {"ppt/slides/slide2.xml": first, "ppt/slides/slide1.xml": second, "ppt/slides/slide10.xml": slide("<p:pic/>")}
    main = '<p:presentation><p:sldIdLst><p:sldId id="256" r:id="rId2"/><p:sldId id="257" r:id="rId3"/><p:sldId id="258" r:id="rId1"/></p:sldIdLst></p:presentation>'
    want = ["# 봄 여행\n사진 & 여행\n", "# 준비할 것\n• 옷\n  • 가벼운 외투\n표시 없음\n1. 하나\n2. 둘\n• 두 조각\n다음 줄\n"
            "= 곳 | 값\n바닷가 | 12,000\n섬 | 9,500\n새 글\n* 별표\n• 그림 글자\n", "> 글자가 없는 쪽이에요.\n"]
    links = relations(["slides/slide10.xml", "/ppt/slides/slide2.xml", "slides/slide1.xml"])
    yield "slides.pptx", package({"ppt/presentation.xml": main, "ppt/_rels/presentation.xml.rels": links, **parts}), "".join(want)
    # Without the main part the numbers of the files give the order.
    yield "slides-torn.pptx", package(parts, pack=False), want[1] + want[0] + want[2]


def sheets():
    strings = ["이름", "날짜", "값", "비율", "김봄", "이<b>", "덧말"]
    shared = "<sst>" + "".join(f"<si><t>{s.replace('<', '&lt;')}</t></si>" for s in strings[:-1]) + \
        "<si><r><t>두 </t></r><r><t xml:space=\"preserve\">조각</t></r><rPh><t>독음</t></rPh></si></sst>"
    styles = '<styleSheet><numFmts><numFmt numFmtId="164" formatCode="yyyy&quot;년&quot;\\ m&quot;월&quot;"/></numFmts><cellStyleXfs><xf numFmtId="9"/></cellStyleXfs>' \
        "<cellXfs>" + "".join(f'<xf numFmtId="{n}" fontId="0"/>' for n in (0, 14, 3, 10, 164, 22)) + "</cellXfs></styleSheet>"

    def cells(rows):
        out = ""
        for r, row in rows.items():
            out += f'<row r="{r}">'
            for name, (kind, style, v) in row.items():
                body = f"<is><t>{v}</t></is>" if kind == "inlineStr" else f"<f>A1</f><v>{v}</v>" if v != "" else ""
                out += f'<c r="{name}{r}" s="{style}"' + (f' t="{kind}"' if kind else "") + f">{body}</c>"
            out += "</row>"
        return "<worksheet><cols/><sheetData>" + out + "</sheetData><mergeCells/></worksheet>"

    s = lambda n: ("s", 0, n)
    first = cells({
        2: {"B": ("inlineStr", 0, "월간 표")},
        3: {"B": s(0), "C": s(1), "D": s(2), "E": s(3)},
        4: {"B": s(4), "C": ("", 1, 46023), "D": ("", 2, 12000.5), "E": ("", 3, 0.256)},
        5: {"B": s(5), "C": ("", 4, 46054), "D": ("", 0, 0.30000000000000004), "E": ("", 0, "")},
        8: {"A": s(6), "B": ("b", 0, 1)},
        9: {"A": ("str", 0, "식 &amp; 글"), "B": ("e", 0, "#N/A")},
        12: {"C": ("", 5, 46023.75)}})
    want = "# 1월 & 2월\n# 월간 표\n= 이름 | 날짜 | 값 | 비율\n김봄 | 2026-01-01 | 12,001 | 25.60%\n이<b> | 2026-02-01 | 0.3\n" \
        "두 조각 | TRUE\n식 & 글 | #N/A\n2026-01-01 18:00\n"
    long = cells({r: {"A": ("", 0, r), "B": ("inlineStr", 0, "줄 " + "가나다라" * 12)} for r in range(1, 30001)})
    book = '<workbook><workbookPr date1904="0"/><sheets><sheet name="1월 &amp; 2월" sheetId="1" r:id="rId3"/>' \
        '<sheet name="숨은 것" sheetId="2" state="hidden" r:id="rId1"/><sheet name="빈 것" sheetId="3" r:id="rId2"/></sheets></workbook>'
    parts = {"xl/workbook.xml": book, "xl/_rels/workbook.xml.rels": relations(["worksheets/sheet2.xml", "worksheets/sheet3.xml", "worksheets/sheet1.xml"]),
             "xl/worksheets/sheet1.xml": first, "xl/worksheets/sheet2.xml": first, "xl/worksheets/sheet3.xml": cells({}),
             "xl/sharedStrings.xml": shared, "xl/styles.xml": styles}
    yield "sheets.xlsx", package(parts), want + "# 빈 것\n> 글자가 없는 쪽이에요.\n"
    yield "sheets-long.xlsx", package({"xl/worksheets/sheet1.xml": long}), "> 이 뒤는 읽을 수 없어요.\n"
    yield "sheets-bare.xlsx", package({"xl/worksheets/sheet1.xml": first}, pack=False), "# 월간 표\n= … | … | … | …\n… | 46023 | 12000.5 | 0.256\n"


def locked():
    for name in ("locked.docx", "locked.xlsx"):
        yield name, compound({"EncryptionInfo": bytes(200), "EncryptedPackage": bytes(9000)}), "! 암호가 걸린 문서예요\n"


def main():
    out = Path(sys.argv[1])
    (out / "mix").mkdir(parents=True, exist_ok=True)
    for make in (pdfs, tables, encodings, hangul, slides, sheets, locked):
        for name, data, want in make():
            (out / name).write_bytes(data)
            (out / (name + ".want")).write_text(want, encoding="utf-8", newline="\n")
            print(name, len(data))


if __name__ == "__main__":
    main()
