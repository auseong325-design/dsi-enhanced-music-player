//! Small read-only PDF subset for ARM9. Walk the actual page tree, never
//! scan binary streams for text or images. No actions, links or external data.
//! Only classic xrefs, self-contained streams and known font mappings.
//! Unsupported pages are delegated to the desktop renderer.
//! ISO 32000-1 sections 7.3, 7.5, 7.7, 8.9, 9.4 and 9.10.
use core::{ffi::c_void, mem};
use miniz_oxide::inflate::{
    core::{decompress, inflate_flags::*, DecompressorOxide},
    TINFLStatus,
};

const OBJECTS: usize = 32768;
const PAGES: usize = 4096;
const DICT: usize = 32768;
const STREAM: usize = 192 * 1024;
type Read = unsafe extern "C" fn(*mut c_void, u32, *mut u8, usize) -> bool;
type Pump = Option<extern "C" fn()>;

#[repr(C)]
pub struct Page {
    offset: u32,
    bytes: u32,
    width: u32,
    height: u32,
    text: *const u8,
}

struct Index {
    offsets: [u32; OBJECTS],
    pages: [u32; PAGES],
    count: usize,
}

struct Scratch {
    a: [u8; DICT],
    data: [u8; STREAM],
    content: [u8; STREAM],
    cmap: [u8; STREAM],
    glyphs: [u32; 65536],
    text: [u8; STREAM],
    inflate: DecompressorOxide,
}
struct Work {
    index: Index,
    scratch: Scratch,
}

// miniz_oxide supports zero-initialized storage. Create it in the caller's
// heap workspace, never as a temporary on the 7 KiB ARM9 stack.
const _: DecompressorOxide = unsafe { mem::zeroed() };
const _: () = assert!(mem::align_of::<Work>() <= mem::align_of::<u64>());
const _: () = assert!(!mem::needs_drop::<Work>());

#[no_mangle]
pub extern "C" fn music_pdf_work() -> usize {
    mem::size_of::<Work>()
}

fn blank(c: u8) -> bool {
    matches!(c, 0 | 9 | 10 | 12 | 13 | 32)
}
fn delim(c: u8) -> bool {
    blank(c) || b"()<>[]{}/%".contains(&c)
}
fn number(s: &[u8]) -> Option<usize> {
    if s.is_empty() || s.len() > 10 {
        return None;
    }
    let mut n = 0usize;
    for &c in s {
        if !c.is_ascii_digit() {
            return None;
        }
        n = n.checked_mul(10)?.checked_add((c - b'0') as usize)?;
    }
    Some(n)
}
fn hex(c: u8) -> Option<u8> {
    match c {
        b'0'..=b'9' => Some(c - b'0'),
        b'a'..=b'f' => Some(c - b'a' + 10),
        b'A'..=b'F' => Some(c - b'A' + 10),
        _ => None,
    }
}

#[derive(Clone, Copy)]
struct Tokens<'a>(&'a [u8]);
impl<'a> Tokens<'a> {
    fn skip(&mut self) {
        loop {
            while self.0.first().is_some_and(|&c| blank(c)) {
                self.0 = &self.0[1..];
            }
            if self.0.first() != Some(&b'%') {
                break;
            }
            let n = self
                .0
                .iter()
                .position(|&c| c == 10 || c == 13)
                .unwrap_or(self.0.len());
            self.0 = &self.0[n..];
        }
    }
    fn next(&mut self) -> Option<&'a [u8]> {
        self.skip();
        let s = self.0;
        let c = *s.first()?;
        let mut n = 1;
        if (c == b'<' || c == b'>') && s.get(1) == Some(&c) {
            n = 2;
        } else if c == b'<' {
            n = s.iter().position(|&v| v == b'>')? + 1;
        } else if c == b'(' {
            let mut depth = 1usize;
            while depth != 0 {
                match *s.get(n)? {
                    b'\\' => n += 1,
                    b'(' => depth += 1,
                    b')' => depth -= 1,
                    _ => {}
                }
                n += 1;
            }
        } else if !delim(c) || c == b'/' {
            while n < s.len() && !delim(s[n]) {
                n += 1;
            }
        }
        self.0 = &s[n..];
        Some(&s[..n])
    }
    fn value(&mut self) -> Option<&'a [u8]> {
        self.skip();
        let s = self.0;
        let first = self.next()?;
        if matches!(first, b"[" | b"<<") {
            let mut depth = 1;
            while depth > 0 {
                match self.next()? {
                    b"[" | b"<<" => depth += 1,
                    b"]" | b">>" => depth -= 1,
                    _ => {}
                }
                if depth > 24 {
                    return None;
                }
            }
        } else if number(first).is_some() {
            let mut probe = *self;
            if probe.next().is_some_and(|t| number(t).is_some()) && probe.next() == Some(b"R") {
                *self = probe;
            }
        }
        Some(&s[..s.len() - self.0.len()])
    }
    fn take(&mut self, expected: &[u8]) -> Option<()> {
        (self.next()? == expected).then_some(())
    }
}
fn reference(value: &[u8]) -> Option<usize> {
    let mut t = Tokens(value);
    let id = number(t.next()?)?;
    t.take(b"0")?;
    t.take(b"R")?;
    (t.0.is_empty() && id > 0 && id < OBJECTS).then_some(id)
}

fn get<'a>(dict: &'a [u8], name: &[u8]) -> Option<&'a [u8]> {
    let mut t = Tokens(dict);
    t.take(b"<<")?;
    loop {
        let key = t.next()?;
        if !key.starts_with(b"/") {
            return None;
        }
        let val = t.value()?;
        if key == name {
            return Some(val);
        }
    }
}

struct File {
    ctx: *mut c_void,
    len: usize,
    read: Read,
    pump: Pump,
}

impl File {
    fn bytes<'a>(&self, offset: usize, block: &'a mut [u8]) -> Option<&'a mut [u8]> {
        let n = block.len().min(self.len.checked_sub(offset)?);
        if n == 0 || !unsafe { (self.read)(self.ctx, offset as u32, block.as_mut_ptr(), n) } {
            return None;
        }
        Some(&mut block[..n])
    }
    fn object<'a>(&self, index: &Index, id: usize, buf: &'a mut [u8]) -> Option<(&'a [u8], usize)> {
        let pos = *index.offsets.get(id)? as usize;
        if pos == 0 {
            return None;
        }
        let bytes = self.bytes(pos, buf)?;
        let mut t = Tokens(bytes);
        if number(t.next()?)? != id {
            return None;
        }
        t.take(b"0")?;
        t.take(b"obj")?;
        let dict = t.value()?;
        if !dict.starts_with(b"<<") {
            return None;
        }
        let mut start = 0;
        if t.next() == Some(b"stream") {
            let line = t.0.strip_prefix(b"\r").unwrap_or(t.0);
            start = pos + bytes.len() - line.strip_prefix(b"\n")?.len();
        }
        Some((dict, start))
    }

    // Once we have an object number the old dictionary can be discarded.
    fn resolve(
        &self,
        index: &Index,
        mut id: usize,
        mut keys: &[&[u8]],
        a: &mut [u8],
    ) -> Option<usize> {
        while !keys.is_empty() {
            let mut val = self.object(index, id, a)?.0;
            loop {
                val = get(val, keys.first()?)?;
                keys = &keys[1..];
                if let Some(next) = reference(val) {
                    id = next;
                    break;
                }
            }
        }
        Some(id)
    }

    fn index(&self, work: &mut Work) -> Option<usize> {
        let Work { index, scratch: s } = work;
        let head = self.bytes(0, &mut s.a[..8])?;
        if !head.starts_with(b"%PDF-1.") {
            return None;
        }
        let tail = self.bytes(self.len.saturating_sub(2048), &mut s.a[..2048])?;
        let at = tail.windows(9).rposition(|p| p == b"startxref")?;
        let mut pos = number(Tokens(&tail[at + 9..]).next()?)?;
        let mut first = true;
        let mut prev = 0;
        let catalog = loop {
            let bytes = self.bytes(pos, &mut s.a)?;
            let mut tok = Tokens(bytes);
            if first {
                tok.take(b"xref")?;
                first = false;
            }
            let start = tok.next()?;
            if start == b"trailer" {
                let dict = tok.value()?;
                if get(dict, b"/Encrypt").is_some()
                    || get(dict, b"/Prev").is_some()
                    || get(dict, b"/XRefStm").is_some()
                {
                    return None;
                }
                break reference(get(dict, b"/Root")?)?;
            }
            let start = number(start)?;
            let count = number(tok.next()?)?;
            let end = start.checked_add(count)?;
            if count == 0 || start < prev || end > OBJECTS {
                return None;
            }
            prev = end;
            tok.skip();
            pos += bytes.len() - tok.0.len();
            let mut i = start;
            while i < end {
                let entries = (end - i).min(STREAM / 20);
                let data = self.bytes(pos, &mut s.data[..entries * 20])?;
                if data.len() != entries * 20 {
                    return None;
                }
                for row in data.as_chunks::<20>().0 {
                    let offset = number(&row[..10])?;
                    if row[17] == b'n' && &row[11..16] == b"00000" && offset < self.len {
                        index.offsets[i] = offset as u32;
                    }
                    i += 1;
                }
                pos += entries * 20;
            }
        };
        let (dict, _) = self.object(index, catalog, &mut s.a)?;
        let tree = reference(get(dict, b"/Pages")?)?;
        let (pending, visited) = s.glyphs.split_at_mut(PAGES);
        pending[0] = tree as u32;
        let mut depth = 1usize;
        let mut seen = 0;
        let mut total = 0;
        while depth != 0 {
            seen += 1;
            if seen > PAGES * 2 {
                return None;
            }
            depth -= 1;
            let id = pending[depth] as usize;
            if *visited.get(id)? != 0 {
                return None;
            }
            visited[id] = 1;
            let (dict, _) = self.object(index, id, &mut s.a)?;
            match get(dict, b"/Type")? {
                b"/Page" => {
                    *index.pages.get_mut(index.count)? = id as u32;
                    index.count += 1;
                }
                b"/Pages" => {
                    if seen == 1 {
                        total = number(get(dict, b"/Count")?)?;
                        if total > PAGES {
                            return None;
                        }
                    }
                    let mut kids = Tokens(get(dict, b"/Kids")?);
                    kids.take(b"[")?;
                    let from = depth;
                    loop {
                        let child = kids.value()?;
                        if child == b"]" {
                            break;
                        }
                        *pending.get_mut(depth)? = reference(child)? as u32;
                        depth += 1;
                    }
                    pending[from..depth].reverse();
                }
                _ => return None,
            }
        }
        if index.count != total {
            return None;
        }
        Some(total)
    }
}
fn ascii85(data: &[u8], dst: &mut [u8]) -> Option<usize> {
    let mut n = 0usize;
    let mut value = 0u64;
    let mut digits = 0usize;
    for i in 0..data.len() {
        match data[i] {
            c if blank(c) => continue,
            b'z' if digits == 0 => {
                digits = 5;
            }
            b'!'..=b'u' => {
                value = value * 85 + (data[i] - 33) as u64;
                digits += 1;
            }
            b'~' if data.get(i + 1) == Some(&b'>') && digits != 1 => {
                if digits > 1 {
                    for _ in digits..5 {
                        value = value * 85 + 84;
                    }
                    dst.get_mut(n..n + digits - 1)?
                        .copy_from_slice(&u32::try_from(value).ok()?.to_be_bytes()[..digits - 1]);
                    n += digits - 1;
                }
                return Some(n);
            }
            _ => return None,
        }
        if digits == 5 {
            // The short form 'z' expands into four bytes even at the start.
            dst.get_mut(n..n + 4)?
                .copy_from_slice(&u32::try_from(value).ok()?.to_be_bytes());
            digits = 0;
            n += 4;
            value = 0;
        }
    }
    None
}

struct Load<'a> {
    a: &'a mut [u8],
    data: &'a mut [u8],
    inflate: &'a mut DecompressorOxide,
}
impl File {
    fn stream(&self, index: &Index, id: usize, s: &mut Load<'_>, dst: &mut [u8]) -> Option<usize> {
        let (d, offset) = self.object(index, id, s.a)?;
        if offset == 0 || get(d, b"/F").is_some() || get(d, b"/DecodeParms").is_some() {
            return None;
        }
        let size = number(get(d, b"/Length")?)?;
        let mut filters = Tokens(get(d, b"/Filter").unwrap_or(b""));
        let mut f = filters.next();
        let array = f == Some(b"[");
        if array {
            f = filters.next()
        }
        let input = self.bytes(offset, s.data.get_mut(..size)?)?;
        if input.len() != size {
            return None;
        }
        let mut n = size;
        let encoded = matches!(f, Some(b"/ASCII85Decode" | b"/A85"));
        if encoded {
            n = ascii85(input, dst)?;
            f = filters.next();
        }

        if matches!(f, Some(b"/FlateDecode" | b"/Fl")) {
            if encoded {
                s.data.get_mut(..n)?.copy_from_slice(&dst[..n]);
            }
            let input = &s.data[..n];
            s.inflate.init();
            let mut read = 0;
            let mut written = 0;
            loop {
                if let Some(pump) = self.pump {
                    pump()
                }
                let end = n.min(read + 8192);
                let (status, taken, made) = decompress(
                    s.inflate,
                    &input[read..end],
                    dst,
                    written,
                    TINFL_FLAG_PARSE_ZLIB_HEADER
                        | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF
                        | if end < n {
                            TINFL_FLAG_HAS_MORE_INPUT
                        } else {
                            0
                        },
                );
                written += made;
                read += taken;
                if status == TINFLStatus::Done {
                    break;
                }
                if status != TINFLStatus::NeedsMoreInput || taken == 0 || read >= n {
                    return None;
                }
            }
            n = written;
            f = filters.next();
        } else if !encoded {
            dst.get_mut(..n)?.copy_from_slice(input);
        }
        if array && f != Some(b"]") || !array && f.is_some() {
            return None;
        }
        Some(n)
    }
}

fn code(token: &[u8]) -> Option<(usize, usize)> {
    let digits = token.strip_prefix(b"<")?.strip_suffix(b">")?;
    if !matches!(digits.len(), 2 | 4 | 8) {
        return None;
    }
    let mut n = 0;
    for &c in digits {
        n = (n << 4) | hex(c)? as usize;
    }
    Some((n, digits.len() / 2))
}
fn destination(token: &[u8]) -> Option<u32> {
    let (v, n) = code(token)?;
    if n == 2 {
        return Some(v as u32);
    }
    if n == 4 {
        let (hi, lo) = (v >> 16, v & 65535);
        if (0xd800..0xdc00).contains(&hi) && (0xdc00..0xe000).contains(&lo) {
            return Some((0x10000 + ((hi - 0xd800) << 10) + lo - 0xdc00) as u32);
        }
    }
    None
}

fn cmap(data: &[u8], map: &mut [u32]) -> Option<usize> {
    map.fill(0);
    let mut t = Tokens(data);
    let mut width = 0;
    let mut changes = 0usize;
    while let Some(mark) = t.next() {
        let range = mark == b"beginbfrange";
        if mark != b"beginbfchar" && !range {
            continue;
        }
        loop {
            let first = t.next()?;
            if first == b"endbfchar" || first == b"endbfrange" {
                break;
            }
            let (start, bytes) = code(first)?;
            if bytes > 2 || width != 0 && width != bytes {
                return None;
            }
            width = bytes;
            let end = if range { code(t.next()?)?.0 } else { start };
            if start > end || end >= map.len() {
                return None;
            }
            changes += end + 1 - start;
            if changes > map.len() {
                return None;
            }
            let val = t.next()?;
            let entries = &mut map[start..=end];
            if val == b"[" {
                for item in entries {
                    *item = destination(t.next()?)?;
                }
                t.take(b"]")?;
            } else {
                let base = destination(val)?;
                for (i, item) in entries.iter_mut().enumerate() {
                    *item = base + i as u32;
                }
            }
        }
    }
    (width > 0).then_some(width)
}

struct Text<'a> {
    map: &'a mut [u32],
    out: &'a mut [u8],
    used: usize,
    width: usize,
}
impl Text<'_> {
    fn newline(&mut self) -> Option<()> {
        if self.used > 0 && self.out[self.used - 1] != b'\n' {
            *self.out.get_mut(self.used)? = b'\n';
            self.used += 1;
        }
        Some(())
    }
    fn emit(&mut self, code: usize) -> Option<()> {
        let c = if self.width == 0 {
            if !(32..=126).contains(&code) && !(160..=255).contains(&code) {
                return None;
            }
            char::from_u32(code as u32)?
        } else {
            let v = *self.map.get(code)?;
            if v == 0 {
                return None;
            }
            char::from_u32(v)?
        };
        if self.used + 4 >= self.out.len() {
            return None;
        }
        self.used += c.encode_utf8(&mut self.out[self.used..]).len();
        Some(())
    }

    fn string(&mut self, token: &[u8]) -> Option<()> {
        let data = token.get(1..token.len().checked_sub(1)?)?;
        let mut first = None;
        let mut push = |byte: u8| -> Option<()> {
            if self.width == 2 {
                if let Some(last) = first.take() {
                    self.emit(u16::from_be_bytes([last, byte]) as usize)
                } else {
                    first = Some(byte);
                    Some(())
                }
            } else {
                self.emit(byte as usize)
            }
        };
        if token.starts_with(b"<") {
            let mut hi = None;
            for &v in data {
                if blank(v) {
                    continue;
                }
                if let Some(a) = hi.take() {
                    push((a << 4) | hex(v)?)?
                } else {
                    hi = Some(hex(v)?)
                }
            }
            if let Some(h) = hi {
                push(h << 4)?;
            }
        } else if token.starts_with(b"(") {
            let mut i = 0;
            while i < data.len() {
                let mut v = data[i];
                i += 1;
                if v == b'\\' {
                    v = *data.get(i)?;
                    i += 1;
                    match v {
                        b'0'..=b'7' => {
                            v -= b'0';
                            for _ in 0..2 {
                                if let Some(&d @ b'0'..=b'7') = data.get(i) {
                                    v = (v << 3) | (d - b'0');
                                    i += 1;
                                } else {
                                    break;
                                }
                            }
                        }
                        10 => continue,
                        13 => {
                            if data.get(i) == Some(&10) {
                                i += 1;
                            }
                            continue;
                        }
                        b'n' => v = 10,
                        b'r' => v = 13,
                        b't' => v = 9,
                        b'b' => v = 8,
                        b'f' => v = 12,
                        _ => {}
                    }
                }
                push(v)?;
            }
        } else {
            return None;
        }
        first.is_none().then_some(())
    }

    fn array(&mut self, value: &[u8]) -> Option<()> {
        let mut t = Tokens(value);
        t.take(b"[")?;
        loop {
            let word = t.next()?;
            if word == b"]" {
                return Some(());
            }
            if word.starts_with(b"<") || word.starts_with(b"(") {
                self.string(word)?;
            } else if word
                .strip_prefix(b"-")
                .and_then(number)
                .is_some_and(|v| v > 220)
                && self.used > 0
                && self.out[self.used - 1] != b' '
            {
                *self.out.get_mut(self.used)? = b' ';
                self.used += 1;
            }
        }
    }
}

impl File {
    fn page(&self, work: &mut Work, number_: usize) -> Option<Page> {
        let Work { index, scratch: s } = work;
        let mut load = Load {
            a: &mut s.a,
            data: &mut s.data,
            inflate: &mut s.inflate,
        };
        let page = *index.pages.get(..index.count)?.get(number_)? as usize;
        let (dict, _) = self.object(index, page, load.a)?;
        let mut stream = get(dict, b"/Contents")?;
        if stream.starts_with(b"[") {
            let mut one = Tokens(stream);
            one.take(b"[")?;
            stream = one.value()?;
            one.take(b"]")?;
        }
        let stream = reference(stream)?;
        let mut resource = page;
        for _ in 0..12 {
            let (dict, _) = self.object(index, resource, load.a)?;
            if get(dict, b"/Rotate").is_some_and(|t| t != b"0") {
                return None;
            }
            if get(dict, b"/Resources").is_some() {
                break;
            }
            resource = reference(get(dict, b"/Parent")?)?;
        }
        let n = self.stream(index, stream, &mut load, &mut s.content)?;
        let mut t = Tokens(&s.content[..n]);
        let mut text = Text {
            map: &mut s.glyphs,
            out: &mut s.text,
            used: 0,
            width: 0,
        };
        let mut last: &[u8] = b"";
        let mut before = last;
        let mut picture = None;
        let mut image_count = 0;
        let mut font_name = last;
        let mut selected = last;
        let mut inside = false;
        let mut switches = 0;
        while let Some(word) = t.value() {
            match word {
                b"BI" => return None,
                b"Do" => {
                    picture = Some(last);
                    image_count += 1;
                }
                b"BT" => {
                    inside = true;
                    text.newline()?
                }
                b"ET" => {
                    inside = false;
                    text.newline()?
                }
                b"Tf" => {
                    font_name = before;
                }
                b"T*" | b"Tm" | b"TD" | b"Td" if inside => text.newline()?,
                b"Tj" | b"TJ" | b"'" | b"\"" if inside => {
                    if font_name.is_empty() {
                        return None;
                    }
                    if selected != font_name {
                        switches += 1;
                        if switches > 128 {
                            return None;
                        }
                        let font = self.resolve(
                            index,
                            resource,
                            &[b"/Resources", b"/Font", font_name],
                            load.a,
                        )?;
                        let (fd, _) = self.object(index, font, load.a)?;
                        text.width = if let Some(mapping) = get(fd, b"/ToUnicode") {
                            let oid = reference(mapping)?;
                            let size = self.stream(index, oid, &mut load, &mut s.cmap)?;
                            cmap(&s.cmap[..size], text.map)?
                        } else if matches!(get(fd, b"/Subtype"), Some(b"/Type1" | b"/TrueType"))
                            && matches!(
                                get(fd, b"/Encoding"),
                                None | Some(b"/WinAnsiEncoding" | b"/StandardEncoding")
                            )
                        {
                            0
                        } else {
                            return None;
                        };
                        selected = font_name;
                    }
                    if word == b"TJ" {
                        text.array(last)?;
                    } else {
                        if word != b"Tj" {
                            text.newline()?
                        }
                        text.string(last)?;
                    }
                }
                _ => {}
            }
            before = last;
            last = word;
        }
        if text.used > 0 {
            return Some(Page {
                offset: 0,
                bytes: text.used as u32,
                width: 0,
                height: 0,
                text: text.out.as_ptr(),
            });
        }
        if image_count != 1 {
            return None;
        }
        let id = self.resolve(
            index,
            resource,
            &[b"/Resources", b"/XObject", picture?],
            load.a,
        )?;
        let (img, offset) = self.object(index, id, load.a)?;
        if get(img, b"/Subtype")? != b"/Image"
            || get(img, b"/Filter")? != b"/DCTDecode"
            || !matches!(get(img, b"/ColorSpace")?, b"/DeviceRGB" | b"/DeviceGray")
            || get(img, b"/BitsPerComponent")? != b"8"
            || get(img, b"/SMask").is_some()
            || get(img, b"/Decode").is_some()
        {
            return None;
        }
        let bytes = number(get(img, b"/Length")?)?;
        let w = number(get(img, b"/Width")?)?;
        let h = number(get(img, b"/Height")?)?;
        if offset == 0
            || !(4..=12 * 1024 * 1024).contains(&bytes)
            || offset.checked_add(bytes)? > self.len
            || !(1..=4096).contains(&w)
            || !(1..=6144).contains(&h)
        {
            return None;
        }
        Some(Page {
            offset: offset as u32,
            bytes: bytes as u32,
            width: w as u32,
            height: h as u32,
            text: core::ptr::null(),
        })
    }
}

/// # Safety
/// work is an exclusive, aligned music_pdf_work()-byte zeroed allocation on
/// the first call (-1), retained until close. The read callback writes only
/// the requested bytes. Any text pointer is valid until the next call.
#[no_mangle]
pub unsafe extern "C" fn music_pdf(
    ctx: *mut c_void,
    read: Read,
    len: u32,
    work: *mut c_void,
    page: i32,
    out: *mut Page,
    pump: Pump,
) -> u32 {
    if ctx.is_null() || work.is_null() || len > i32::MAX as u32 {
        return 0;
    }
    let f = File {
        ctx,
        len: len as usize,
        read,
        pump,
    };
    let work = unsafe { &mut *work.cast::<Work>() };
    if page < 0 {
        return f.index(work).unwrap_or(0) as u32;
    }
    if out.is_null() {
        return 0;
    }
    let Some(parsed) = f.page(work, page as usize) else {
        return 0;
    };
    unsafe {
        out.write(parsed);
    }
    1
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn adobe_ascii85_expansion_and_invalid_input() {
        let mut dst = [0xab; 16];
        assert_eq!(ascii85(b"z 87cURD]j7BEbo80~>", &mut dst), Some(16));
        assert_eq!(&dst, b"\0\0\0\0Hello world!");
        assert_eq!(ascii85(b"!!~>", &mut dst), Some(1));
        for bad in [
            b"uuuuu~>".as_slice(),
            b"!~>",
            b"!!z~>",
            b"!!!!!",
            b"z~>",
            b"!!~x",
        ] {
            assert_eq!(ascii85(bad, &mut dst[..3]), None);
        }
        assert_eq!(ascii85(b"uuuuu~>", &mut dst), None);
    }

    #[test]
    fn korean_font_map_and_truncated_ranges() {
        let mut map = [0; 8];
        let font = b"1 beginbfchar <01> <D55C> endbfchar
          2 beginbfrange <02> <03> [<AE00> <D83DDE00>] <04> <06> <0041> endbfrange";
        assert_eq!(cmap(font, &mut map), Some(1));
        assert_eq!(map, [0, '한' as u32, '글' as u32, 0x1f600, 65, 66, 67, 0]);
        assert_eq!(
            cmap(b"beginbfrange <01> <08> <0041> endbfrange", &mut map),
            None
        );
        assert_eq!(cmap(b"beginbfrange <01> <03> [<0041>]", &mut map), None);
        assert_eq!(reference(b"32768 0 R"), None);
        assert_eq!(get(b"<< /Contents [3 0 R", b"/Contents"), None);
    }
}
