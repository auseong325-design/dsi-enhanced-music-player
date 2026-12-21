"""Local text-only imports. Read member bytes in memory, never unpack archives."""
import codecs
from html.parser import HTMLParser
from pathlib import Path
import posixpath
import re
from urllib.parse import unquote, urlsplit
import zipfile

# ".fb2.zip" is accepted by paragraphs() but is not listed: callers that route
# by the last suffix alone would otherwise claim every ".zip" (see is_document).
FORMATS = ("docx", "odt", "fodt", "epub", "kepub", "hwpx", "hml", "htm", "html", "xhtml", "xht", "fb2", "fbz", "rtf", "tcr")
MAX_MEMBER = 12 * 1024**2
MAX_TOTAL = 48 * 1024**2


class Body(HTMLParser):
    def __init__(self):
        super().__init__()
        self.lines = []
        self.parts = []
        self.hidden = 0

    def flush(self):
        line = " ".join("".join(self.parts).split())
        if line:
            self.lines.append(line)
        self.parts.clear()

    def handle_starttag(self, tag, attrs):
        if tag in ("script", "style", "head", "noscript", "template"):
            self.hidden += 1
        if self.hidden:
            return
        if tag in ("p", "li", "div", "br", "tr", "blockquote", "hr"):
            self.flush()
            if tag == "li":
                self.parts.append("- ")
            if tag == "blockquote":
                self.parts.append("> ")
        elif re.fullmatch("h[1-6]", tag):
            self.flush()
            self.parts.append("#" * int(tag[1]) + " ")
        elif tag in ("td", "th"):
            self.parts.append(" ")

    def handle_endtag(self, tag):
        if tag in ("script", "style", "head", "noscript", "template"):
            self.hidden = max(0, self.hidden-1)
        if not self.hidden and (tag in ("p", "li", "div", "tr", "blockquote") or re.fullmatch("h[1-6]", tag)):
            self.flush()

    def handle_data(self, data):
        if not self.hidden:
            self.parts.append(data)


def is_document(path):
    name = Path(path).name.lower()
    return name.endswith(".fb2.zip") or name.rsplit(".", 1)[-1] in FORMATS


def decode_text(raw):
    try:
        return raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        pass
    try:
        return raw.decode("cp949")
    except UnicodeDecodeError:
        raise ValueError("Unknown text encoding (use UTF-8 or CP949)") from None


def html_lines(raw):
    p = Body()
    text = decode_text(raw)
    p.feed(text)
    p.close()
    p.flush()
    return p.lines


def tag(element):
    return element.tag.rsplit("}", 1)[-1]


FB2_SKIP = ("description", "binary", "stylesheet")
FB2_BLOCK = ("p", "v", "subtitle", "text-author", "td", "th")


def fb2_lines(raw):
    from defusedxml.ElementTree import fromstring
    # expat knows only UTF-8/16, Latin-1 and ASCII; older Russian or Korean
    # books declare windows-1251 or EUC-KR, so transcode those first.
    decl = re.match(rb"\s*<\?xml[^>]*?encoding=[\"']([A-Za-z0-9._-]{1,40})[\"']", raw)
    if decl and not re.fullmatch(rb"(?i)utf-?(8|16)|us-ascii|iso-8859-1", decl.group(1)):
        try:
            text = raw.decode(decl.group(1).decode())
        except (LookupError, UnicodeDecodeError):
            raise ValueError("Unknown FB2 text encoding") from None
        raw = re.sub(r"(encoding=[\"'])[^\"']+", r"\g<1>UTF-8", text, count=1).encode("utf-8")
    try:
        root = fromstring(raw)
    except Exception as err:
        raise ValueError(f"Broken FB2 ({err.__class__.__name__})") from None
    if tag(root) != "FictionBook":
        raise ValueError("Not an FB2 book")

    def walk(e, depth, quote):
        name = tag(e)
        if name in FB2_SKIP:
            return
        if name == "title":
            # The book title sits directly in <body>; sections nest one level each.
            text = " / ".join(" ".join("".join(p.itertext()).split()) for p in e if tag(p) == "p")
            if text.strip(" /"):
                yield "#" * min(6, max(1, depth)) + " " + text
            return
        if name in FB2_BLOCK:
            text = " ".join("".join(e.itertext()).split())
            if text:
                prefix = "### " if name == "subtitle" else ""
                yield ("> " if quote else "") + prefix + text
            return
        if name == "empty-line":
            return
        child_depth = depth + 1 if name == "section" else depth
        child_quote = quote or name in ("epigraph", "cite", "poem")
        for child in e:
            yield from walk(child, child_depth, child_quote)

    for body in root:
        if tag(body) == "body":
            yield from walk(body, 1, False)


RTF_SKIP = {"fonttbl", "colortbl", "stylesheet", "info", "pict", "object", "header", "footer",
            "headerl", "headerr", "headerf", "footerl", "footerr", "footerf", "footnote",
            "listtable", "listoverridetable", "revtbl", "rsidtbl", "xmlnstbl", "themedata",
            "colorschememapping", "latentstyles", "datastore", "generator", "fldinst",
            "bkmkstart", "bkmkend", "annotation", "atnid", "atnauthor", "comment", "nonshppict"}
RTF_TOKEN = re.compile(rb"\\([a-zA-Z]{1,32})(-?\d{1,10})? ?|\\'([0-9a-fA-F]{2})|\\([^a-zA-Z])|([{}])|[\r\n]+|([^\\{}\r\n]+)")


def rtf_lines(raw):
    if not raw.lstrip().startswith(b"{\\rtf"):
        raise ValueError("Not an RTF document")
    codepage = "cp1252"
    stack = []
    skip, uc = False, 1
    pending = 0          # characters to drop after \uN
    out, line = [], []
    byte_run = bytearray()

    def flush_bytes():
        if byte_run:
            line.append(byte_run.decode(codepage, "replace"))
            byte_run.clear()

    def end_line():
        flush_bytes()
        text = " ".join("".join(line).split())
        line.clear()
        if text:
            out.append(text)

    first_in_group = False
    for m in RTF_TOKEN.finditer(raw):
        word, arg, hexbyte, sym, brace, text = m.groups()
        if brace == b"{":
            stack.append((skip, uc))
            first_in_group = True
            continue
        if brace == b"}":
            flush_bytes()
            if not stack:
                break
            skip, uc = stack.pop()
            first_in_group = False
            continue
        starts = first_in_group
        first_in_group = False
        if sym == b"*":
            skip = True
            continue
        if word is not None:
            w = word.decode("ascii")
            if starts and w in RTF_SKIP:
                skip = True
                continue
            if w == "ansicpg" and arg:
                try:
                    codecs.lookup(f"cp{int(arg)}")
                    codepage = f"cp{int(arg)}"
                except (LookupError, ValueError):
                    pass
            if skip:
                continue
            if w == "uc" and arg:
                uc = max(0, int(arg))
            elif w == "u" and arg:
                flush_bytes()
                n = int(arg) & 0xFFFF
                line.append(chr(n))
                pending = uc
            elif w in ("par", "line", "page", "sect", "row"):
                end_line()
            elif w in ("tab", "cell", "emspace", "enspace"):
                flush_bytes()
                line.append(" ")
            elif w in ("emdash", "endash"):
                flush_bytes()
                line.append("—" if w == "emdash" else "–")
            elif w in ("lquote", "rquote"):
                flush_bytes()
                line.append("'")
            elif w in ("ldblquote", "rdblquote"):
                flush_bytes()
                line.append('"')
            continue
        if skip:
            continue
        if hexbyte is not None:
            if pending:
                pending -= 1
            else:
                byte_run.append(int(hexbyte, 16))
            continue
        if sym is not None:
            if pending:
                pending -= 1
            elif sym in b"\\{}":
                byte_run.extend(sym)
            elif sym == b"~":
                flush_bytes()
                line.append(" ")
            continue
        if text:
            if pending:
                drop = min(pending, len(text))
                text = text[drop:]
                pending -= drop
            byte_run.extend(text)
    end_line()
    # Surrogate pairs from \uN come out as two halves; join them.
    return [s.encode("utf-16", "surrogatepass").decode("utf-16", "replace") for s in out]


def tcr_lines(raw):
    magic = b"!!8-Bit!!"
    if not raw.startswith(magic):
        raise ValueError("Not a TCR book")
    pos, table = len(magic), []
    for _ in range(256):
        if pos >= len(raw) or pos + 1 + raw[pos] > len(raw):
            raise ValueError("Broken TCR dictionary")
        table.append(raw[pos+1:pos+1+raw[pos]])
        pos += 1 + raw[pos]
    data = bytearray()
    for b in raw[pos:]:
        data += table[b]
        if len(data) > MAX_TOTAL:
            raise ValueError("Document exceeds import budget")
    for line in decode_text(bytes(data)).splitlines():
        line = " ".join(line.split())
        if line:
            yield line


def run_text(p, ns_tag):
    """Text of paragraph p's own runs; nested table paragraphs come later on their own."""
    parts = []
    for run in p:
        if tag(run) != ns_tag[0]:
            continue
        for t in run:
            if tag(t) != ns_tag[1]:
                continue
            parts.append(t.text or "")
            for e in t:
                parts.append("\n" if tag(e) == "lineBreak" else " " if tag(e) == "tab" else "")
                parts.append(e.tail or "")
    for line in "".join(parts).split("\n"):
        line = " ".join(line.split())
        if line:
            yield line


def hml_lines(raw):
    from defusedxml.ElementTree import fromstring
    root = fromstring(raw)
    body = next((e for e in root if tag(e) == "BODY"), None) if tag(root) == "HWPML" else None
    if body is None:
        raise ValueError("Not an HWPML document")
    for p in body.iter():
        if tag(p) == "P":
            yield from run_text(p, ("TEXT", "CHAR"))


def fodt_lines(raw):
    from defusedxml.ElementTree import fromstring
    root = fromstring(raw)
    body = next((e for e in root if tag(e) == "body"), None)
    if tag(root) != "document" or body is None:
        raise ValueError("Not a flat ODF text document")
    for p in body.iter():
        if tag(p) in ("p", "h"):
            text = " ".join("".join(p.itertext()).split())
            if text:
                yield ("# " if tag(p) == "h" else "") + text


def paragraphs(path):
    from defusedxml.ElementTree import fromstring
    path = Path(path)
    ext = ".fb2.zip" if path.name.lower().endswith(".fb2.zip") else path.suffix.lower()
    plain = {".html": html_lines, ".xhtml": html_lines, ".htm": html_lines, ".xht": html_lines,
             ".fb2": fb2_lines, ".rtf": rtf_lines, ".tcr": tcr_lines,
             ".hml": hml_lines, ".fodt": fodt_lines}
    if ext in plain:
        if path.stat().st_size > MAX_MEMBER:
            raise ValueError("Document file too large")
        yield from plain[ext](path.read_bytes())
        return
    if not zipfile.is_zipfile(path):
        raise ValueError("Broken or unsupported archive")

    with zipfile.ZipFile(path) as z:
        total = 0

        def read(name):
            nonlocal total
            info = z.getinfo(name)
            total += info.file_size
            if info.file_size > MAX_MEMBER or total > MAX_TOTAL:
                raise ValueError("Document exceeds import budget")
            return z.read(info)

        if ext in (".fbz", ".fb2.zip"):
            books = [i.filename for i in z.infolist() if not i.is_dir() and i.filename.lower().endswith(".fb2")]
            if not books:
                raise ValueError("No FB2 book inside archive")
            yield from fb2_lines(read(books[0]))
            return

        if ext == ".hwpx":
            # Sections are body text; header.xml and the manifest are skipped.
            sections = sorted((i.filename for i in z.infolist()
                               if re.fullmatch(r"Contents/section\d+\.xml", i.filename)),
                              key=lambda n: int(re.search(r"\d+", n).group()))
            if not sections:
                raise ValueError("No HWPX section inside archive")
            for name in sections:
                for p in fromstring(read(name)).iter():
                    if tag(p) == "p":
                        yield from run_text(p, ("run", "t"))
            return

        if ext in (".epub", ".kepub"):
            # Follow the book's spine, not the filenames or archive order.
            package = next(e.attrib["full-path"] for e in fromstring(read("META-INF/container.xml")).iter()
                           if tag(e) == "rootfile")
            root = fromstring(read(package))
            items = {e.get("id"): e.get("href") for e in root.iter() if tag(e) == "item"}
            for e in root.iter():
                if tag(e) != "itemref" or e.get("linear") == "no":
                    continue
                link = urlsplit(items[e.attrib["idref"]])
                if link.scheme or link.netloc:
                    continue
                member = posixpath.normpath(posixpath.join(posixpath.dirname(package), unquote(link.path)))
                if member.startswith(("../", "/")):
                    raise ValueError("Invalid ebook member")
                if member.lower().endswith((".html", ".htm", ".xhtml")):
                    yield from html_lines(read(member))
            return

        docx = ext == ".docx"
        root = fromstring(read("word/document.xml" if docx else "content.xml"))
        for p in root.iter():
            if tag(p) not in ("p", "h"):
                continue
            heading = tag(p) == "h"
            if docx:
                parts = []
                for e in p.iter():
                    if tag(e) == "t":
                        parts.append(e.text or "")
                    elif tag(e) in ("tab", "br", "cr"):
                        parts.append(" ")
                    elif tag(e) == "pStyle":
                        heading = any(v.lower().startswith(("heading", "title")) for v in e.attrib.values())
                text = "".join(parts).strip()
            else:
                text = "".join(p.itertext()).strip()
            if text:
                yield ("# " if heading else "") + text


def convert_document(path, work):
    # Leave headroom below the 2 MiB reader limit. Prefer chapter/paragraph
    # boundaries and always slice on Unicode code points.
    files = []
    buf = bytearray()

    def flush():
        if buf:
            dest = Path(work) / f"part-{len(files):04}.md"
            dest.write_bytes(buf)
            files.append(dest)
            buf.clear()

    for line in paragraphs(path):
        for start in range(0, len(line), 240000):
            data = (line[start:start+240000] + "\n\n").encode("utf-8")
            if len(buf)+len(data) > 1536 * 1024:
                flush()
            buf.extend(data)
    flush()
    if not files:
        raise ValueError("No readable text found in document")
    return files
