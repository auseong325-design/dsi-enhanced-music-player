//! Fonts of a PDF as far as text needs them: character codes to Unicode and
//! advance widths (ISO 32000-1, 9.6 to 9.10). Sources in this order:
//! ToUnicode, glyph names, the font program, the names of known encodings.
// A character code is the index of several tables at once.
#![allow(clippy::needless_range_loop)]
use super::{lex::*, names, stream::*, Object, Store};
use crate::reader::Tables;

const FONTS: usize = 48;
const POOL: usize = 32768;

#[derive(Clone, Copy)]
pub struct Range {
    lo: u16,
    hi: u16,
    val: u32,
}
/// How a string is cut into codes.
#[derive(Clone, Copy, PartialEq)]
#[repr(u8)]
pub enum Codes {
    Byte = 0,
    Pair,
    Unicode,
    Korean,
    ShiftJis,
    EucJp,
    Jis,
}
/// Fonts with characters in the private area.
#[derive(Clone, Copy, PartialEq)]
#[repr(u8)]
pub enum Marks {
    None = 0,
    Symbol,
    Wings,
}
pub struct Font {
    key: u64,
    used: u32,
    codes: Codes,
    marks: Marks,
    rows: bool,
    pub vertical: bool,
    pub bold: bool,
    pub fixed: bool,
    /// Text space units of one width unit, with 32 fraction bits.
    scale: i64,
    normal: u16,
    map: (u32, u32),
    sizes: (u32, u32),
    // One character, or two in the BMP: first | second << 16.
    text: [u32; 256],
    width: [u16; 256],
}
pub struct Fonts {
    fonts: [Font; FONTS],
    pool: [Range; POOL],
    used: usize,
    full: bool,
    clock: u32,
    /// Changes when numbers of fonts lose their meaning.
    pub epoch: u32,
    feed: Feed<8192>,
}

static HELVETICA: [u16; 95] = [
    278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556,
    556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556, 1015, 667, 667, 722, 722, 667,
    611, 778, 722, 278, 500, 667, 556, 833, 722, 778, 667, 778, 722, 667, 611, 722, 667, 944, 667,
    667, 611, 278, 278, 278, 469, 556, 333, 556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500,
    222, 833, 556, 556, 556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584,
];
static TIMES: [u16; 95] = [
    250, 333, 408, 500, 500, 833, 778, 180, 333, 333, 500, 564, 250, 333, 250, 278, 500, 500, 500,
    500, 500, 500, 500, 500, 500, 500, 278, 278, 564, 564, 564, 444, 921, 722, 667, 667, 722, 611,
    556, 722, 722, 333, 389, 722, 611, 889, 722, 722, 556, 722, 667, 556, 611, 722, 722, 944, 722,
    722, 611, 333, 278, 333, 469, 500, 333, 444, 500, 444, 500, 444, 333, 500, 500, 278, 278, 500,
    278, 778, 500, 500, 500, 500, 333, 389, 278, 500, 500, 722, 500, 500, 444, 480, 200, 480, 541,
];

fn word(data: &[u8], at: usize) -> Option<usize> {
    Some(u16::from_be_bytes(*data.get(at..)?.first_chunk()?) as usize)
}
fn long(data: &[u8], at: usize) -> Option<usize> {
    Some(u32::from_be_bytes(*data.get(at..)?.first_chunk()?) as usize)
}
fn holds(name: &[u8], part: &[u8]) -> bool {
    name.windows(part.len()).any(|w| w == part)
}

/// Unicode of a glyph name, 0 if unknown.
pub fn glyph(name: &[u8]) -> u32 {
    let name = match name.iter().position(|&c| c == b'.') {
        Some(n) if n > 0 => &name[..n],
        _ => name,
    };
    if let Some(n) = name.iter().position(|&c| c == b'_').filter(|&n| n > 0) {
        let (a, b) = (glyph(&name[..n]), glyph(&name[n + 1..]));
        return if a < 65536 && b < 65536 { a | b << 16 } else { a };
    }
    let mut at = 0;
    let mut i = 0;
    while at < names::NAMES.len() {
        let n = names::NAMES[at] as usize;
        if n == name.len() && &names::NAMES[at + 1..at + 1 + n] == name {
            return names::VALUES[i] as u32;
        }
        at += n + 1;
        i += 1;
    }
    let digits = match name {
        [b'u', b'n', b'i', rest @ ..] => &rest[..rest.len().min(4)],
        [b'u', rest @ ..] => rest,
        _ => return 0,
    };
    if !(4..=6).contains(&digits.len()) {
        return 0;
    }
    let mut v = 0;
    for &c in digits {
        let Some(d) = hex(c) else {
            return 0;
        };
        v = v << 4 | d as u32;
    }
    v
}

// Bitmap fonts of TeX call the glyph of code 65 "a65".
fn numbered(name: &[u8], c: usize) -> u32 {
    let digits = name
        .iter()
        .position(|c| c.is_ascii_digit())
        .map_or(&b""[..], |n| &name[n..]);
    if name.len() - digits.len() > 2 || number(digits) != Some(c) {
        return 0;
    }
    match c {
        11 => 0xfb00,
        12 => 0xfb01,
        13 => 0xfb02,
        14 => 0xfb03,
        15 => 0xfb04,
        34 => 0x201d,
        39 => 0x2019,
        92 => 0x201c,
        96 => 0x2018,
        123 => 0x2013,
        124 => 0x2014,
        32..=126 | 192..=255 => c as u32,
        _ => 0,
    }
}

// The text of a ToUnicode entry, UTF-16BE.
fn target(token: &[u8]) -> u32 {
    if let Some(name) = token.strip_prefix(b"/") {
        return glyph(name);
    }
    let mut units = [0u32; 4];
    let mut n = 0;
    let mut hi = None;
    for c in bytes(token) {
        let Some(h) = hi.take() else {
            hi = Some(c);
            continue;
        };
        let unit = (h as u32) << 8 | c as u32;
        // Some tools pad with zeros or spaces.
        if unit != 0 && n < 4 {
            units[n] = unit;
            n += 1;
        }
    }
    if let (0, Some(c)) = (n, hi) {
        return c as u32;
    }
    match (n, units) {
        (0, _) => 0,
        (_, [a @ 0xd800..=0xdbff, b @ 0xdc00..=0xdfff, ..]) => {
            0x10000 + ((a - 0xd800) << 10) + b - 0xdc00
        }
        (3, [0x66, 0x66, 0x69, _]) => 0xfb03,
        (3, [0x66, 0x66, 0x6c, _]) => 0xfb04,
        (1, [a, ..]) => a,
        (_, [a, b, ..]) => a | b << 16,
    }
}
fn single(v: u32) -> bool {
    v >> 16 < 0x20
}

struct Program {
    id: usize,
    kind: u8, // 1 Type 1, 2 TrueType, 3 CFF or OpenType
}

impl Fonts {
    fn push(&mut self, r: Range) {
        if self.used == POOL {
            self.full = true;
            return;
        }
        self.pool[self.used] = r;
        self.used += 1;
    }
    // Neighbours with neighbouring values become one range.
    fn add(&mut self, from: usize, r: Range) {
        if self.used > from {
            let last = &mut self.pool[self.used - 1];
            if last.hi as u32 + 1 == r.lo as u32
                && single(last.val)
                && last.val + (r.lo - last.lo) as u32 == r.val
            {
                last.hi = r.hi;
                return;
            }
        }
        self.push(r);
    }
    fn close(&mut self, from: usize) -> (u32, u32) {
        let part = &mut self.pool[from..self.used];
        if !part.is_sorted_by_key(|r| r.lo) {
            order(part, |r| r.lo);
        }
        (from as u32, self.used as u32)
    }
    fn look(&self, part: (u32, u32), code: usize) -> Option<&Range> {
        let part = &self.pool[part.0 as usize..part.1 as usize];
        let n = part.partition_point(|r| r.lo as usize <= code);
        part[..n].last().filter(|r| r.hi as usize >= code)
    }

    /// The number of a font, loaded if necessary. key tells fonts apart.
    pub fn load(
        &mut self,
        store: &mut Store,
        f: &File,
        dict: &[u8],
        key: u64,
        b: &mut [u8],
    ) -> usize {
        self.clock = self.clock.wrapping_add(1);
        if let Some(i) = self.fonts.iter().position(|v| v.used != 0 && v.key == key) {
            self.fonts[i].used = self.clock;
            return i;
        }
        for _ in 0..2 {
            let i = (0..FONTS)
                .min_by_key(|&i| self.fonts[i].used)
                .unwrap_or(0);
            let font = &mut self.fonts[i];
            font.key = key;
            font.used = 0;
            font.codes = Codes::Byte;
            font.marks = Marks::None;
            font.vertical = false;
            font.rows = false;
            font.bold = false;
            font.fixed = false;
            font.scale = (1i64 << 32) / 1000;
            font.normal = 0;
            font.map = (0, 0);
            font.sizes = (0, 0);
            font.text.fill(0);
            font.width.fill(0);
            self.full = false;
            f.pump();
            if get(dict, b"/Subtype") == Some(b"/Type0") {
                self.composite(store, f, dict, i, b);
            } else {
                self.simple(store, f, dict, i, b);
            }
            self.fonts[i].used = self.clock;
            if !self.full {
                return i;
            }
            // Start over with an empty pool. A single font never fills it
            // up unless it is damaged, then it stays incomplete.
            for v in &mut self.fonts {
                v.used = 0;
            }
            self.used = 0;
            self.epoch = self.epoch.wrapping_add(1);
        }
        0
    }

    fn name(&mut self, dict: &[u8], i: usize) {
        let name = get(dict, b"/BaseFont").unwrap_or(b"");
        let font = &mut self.fonts[i];
        font.bold |= [b"Bold".as_slice(), b"bold", b"Black", b"Heavy"]
            .iter()
            .any(|v| holds(name, v));
        font.fixed |= [b"Courier".as_slice(), b"Mono", b"Consol", b"CMTT", b"Typewriter"]
            .iter()
            .any(|v| holds(name, v));
        if holds(name, b"Symbol") && !holds(name, b"SymbolM") || holds(name, b"SymbolMT") {
            font.marks = Marks::Symbol;
        } else if holds(name, b"Wingdings") || holds(name, b"Webdings") {
            font.marks = Marks::Wings;
        }
    }
    fn descriptor(&mut self, dict: &[u8], i: usize) -> Option<Program> {
        let font = &mut self.fonts[i];
        let flags = count(dict, b"/Flags").unwrap_or(0);
        font.bold |=
            flags & 1 << 18 != 0 || count(dict, b"/FontWeight").is_some_and(|v| v >= 600);
        font.fixed |= flags & 1 != 0;
        if let Some(v) = count(dict, b"/MissingWidth") {
            font.normal = v.min(65535) as u16;
        }
        for (key, kind) in [(b"/FontFile".as_slice(), 1), (b"/FontFile2", 2), (b"/FontFile3", 3)] {
            if let Some(id) = get(dict, key).and_then(reference) {
                return Some(Program { id, kind });
            }
        }
        None
    }

    fn simple(&mut self, store: &mut Store, f: &File, dict: &[u8], i: usize, b: &mut [u8]) {
        self.name(dict, i);
        let base = get(dict, b"/BaseFont").unwrap_or(b"");
        let subtype = get(dict, b"/Subtype").unwrap_or(b"");
        let mut program = None;
        if let Some((_, o)) = get(dict, b"/FontDescriptor").and_then(|v| store.open(f, v, b)) {
            program = self.descriptor(o.of(b), i);
        }
        let unicode = get(dict, b"/ToUnicode");
        let mapped = unicode.is_some_and(|v| reference(v).is_some());

        // The encoding before Differences.
        let encoding = get(dict, b"/Encoding");
        let given = encoding.and_then(|v| store.open(f, v, b)).and_then(|(_, o)| {
            let v = o.of(b);
            let v = if v.starts_with(b"<<") {
                get(v, b"/BaseEncoding")?
            } else {
                v
            };
            match v {
                b"/WinAnsiEncoding" => Some(1),
                b"/MacRomanEncoding" => Some(2),
                b"/StandardEncoding" => Some(3),
                _ => None,
            }
        });
        let text = &mut self.fonts[i].text;
        for c in 32..127 {
            text[c] = c as u32;
        }
        let kind = given.unwrap_or(if subtype == b"/TrueType" { 1 } else { 3 });
        for c in 128..256 {
            text[c] = match kind {
                1 if c < 160 => names::WINDOWS[c - 128] as u32,
                1 => c as u32,
                2 => names::MAC[c - 128] as u32,
                _ => names::STANDARD[c - 128] as u32,
            };
        }
        if kind == 3 {
            text[39] = 0x2019;
            text[96] = 0x2018;
        }
        if given.is_none() {
            let table = if holds(base, b"Dingbats") {
                Some(&names::DINGBATS)
            } else if self.fonts[i].marks == Marks::Symbol {
                Some(&names::SYMBOL)
            } else {
                None
            };
            if let Some(table) = table {
                for (c, &v) in (32..256).zip(table) {
                    self.fonts[i].text[c] = v as u32;
                }
            } else if self.fonts[i].marks == Marks::Wings {
                for c in 32..256 {
                    self.fonts[i].text[c] = 0xf000 + c as u32;
                }
            } else if !mapped && subtype != b"/Type3" {
                match program {
                    Some(Program { id, kind: 1 }) => self.type1(store, f, id, i, b),
                    Some(Program { id, kind: 3 }) => self.cff(store, f, id, i, b),
                    _ => None,
                };
            }
        }
        if subtype == b"/Type3" && !mapped {
            // Its own glyph names only.
            self.fonts[i].text.fill(0);
        }
        if let Some((_, o)) = encoding.and_then(|v| store.open(f, v, b)) {
            if let Some(list) = get(o.of(b), b"/Differences") {
                // Rarely an object of its own.
                let o = match reference(list) {
                    Some(id) => store.find(f, id, &[], b).map(|v| v.1),
                    None => Some(o.within(b, list)),
                };
                self.differences(o.map_or(b"", |o| o.of(b)), i);
            }
        }
        if let Some(id) = unicode.and_then(reference) {
            self.unicode(store, f, id, i, b);
        }

        // Widths
        let first = count(dict, b"/FirstChar").unwrap_or(0);
        let normal = self.fonts[i].normal;
        self.fonts[i].width.fill(normal);
        let widths = get(dict, b"/Widths").and_then(|v| store.open(f, v, b));
        if let Some((_, o)) = widths {
            let mut t = Tokens(o.of(b));
            t.next();
            for c in first..256 {
                let Some(v) = t.value() else {
                    break;
                };
                if v == b"]" {
                    break;
                }
                self.fonts[i].width[c] =
                    ((fixed(v).unwrap_or(0) + ONE / 2) >> 16).clamp(0, 65535) as u16;
            }
        } else {
            let (table, all) = if holds(base, b"Courier") || holds(base, b"Mono") {
                (&HELVETICA, Some(600))
            } else if holds(base, b"Times") || holds(base, b"Serif") {
                (&TIMES, None)
            } else {
                (&HELVETICA, None)
            };
            for c in 32..256 {
                self.fonts[i].width[c] =
                    all.unwrap_or(table.get(c - 32).copied().unwrap_or(556));
            }
        }
        if subtype == b"/Type3" {
            if let Some(m) = get(dict, b"/FontMatrix").and_then(|v| {
                let mut t = Tokens(v);
                t.take(b"[")?;
                fine(t.next()?)
            }) {
                self.fonts[i].scale = m.abs().min(1 << 40);
            }
        }
    }

    fn differences(&mut self, list: &[u8], i: usize) {
        let mut t = Tokens(list);
        t.next();
        let mut c = 0;
        while let Some(v) = t.next() {
            if let Some(n) = number(v) {
                c = n;
            } else if let Some(name) = v.strip_prefix(b"/") {
                if c < 256 {
                    self.fonts[i].text[c] = match glyph(name) {
                        0 => numbered(name, c),
                        v => v,
                    };
                }
                c += 1;
            } else {
                break;
            }
        }
    }

    fn unicode(&mut self, store: &mut Store, f: &File, id: usize, i: usize, b: &mut [u8]) {
        if stream(store, f, id, b).is_none() {
            return;
        }
        let from = self.used;
        let wide = self.fonts[i].codes != Codes::Byte;
        let aux = &mut store.aux;
        self.feed.start();
        // Inside of bfchar or bfrange, and of a list of a range.
        let (mut mode, mut list) = (0, None);
        loop {
            self.feed.fill(|b| aux.read(f, None, b));
            let left = self.feed.left();
            let mut t = Tokens(left);
            let Some(v) = t.next() else {
                if self.feed.end {
                    break;
                }
                self.feed.lo += 1;
                continue;
            };
            let mut entry = None;
            match v {
                b"beginbfchar" => mode = 1,
                b"beginbfrange" => mode = 2,
                b"]" => list = None,
                _ if !v.starts_with(b"<") || v == b"<<" => {
                    if v.starts_with(b"end") {
                        mode = 0;
                        list = None;
                    }
                }
                _ if mode == 0 => {}
                _ => {
                    if let Some((c, last)) = list {
                        entry = Some((c, c, target(v)));
                        list = (c < last).then_some((c + 1, last));
                    } else {
                        let lo = code(v);
                        let hi = if mode == 2 {
                            t.next().map_or(lo, code)
                        } else {
                            lo
                        };
                        match t.next() {
                            Some(b"[") if lo <= hi => list = Some((lo, hi)),
                            Some(v) => entry = Some((lo, hi, target(v))),
                            None => {}
                        }
                    }
                }
            }
            let rest = t.0.len();
            self.feed.at(rest);
            let Some((lo, hi, val)) = entry else {
                continue;
            };
            if lo > hi || hi > 65535 || val == 0 || val == 0xfffd {
                continue;
            }
            if !wide {
                for c in lo..=hi.min(255) {
                    self.fonts[i].text[c] = val + (c - lo) as u32;
                }
            } else {
                let (lo, hi) = (lo as u16, hi as u16);
                self.add(from, Range { lo, hi, val });
            }
        }
        if wide {
            self.fonts[i].map = self.close(from);
        }
    }

    // "dup 65 /A put" in the clear part of a Type 1 font.
    fn type1(
        &mut self,
        store: &mut Store,
        f: &File,
        id: usize,
        i: usize,
        b: &mut [u8],
    ) -> Option<()> {
        stream(store, f, id, b)?;
        let aux = &mut store.aux;
        self.feed.start();
        let mut inside = false;
        let mut words = 0;
        loop {
            self.feed.fill(|b| aux.read(f, None, b));
            let mut t = Tokens(self.feed.left());
            words += 1;
            let v = t.next().filter(|_| words < 8192)?;
            match v {
                b"/Encoding" => {
                    let mut probe = t;
                    if probe.next() == Some(b"StandardEncoding") {
                        return Some(());
                    }
                    inside = true;
                    self.fonts[i].text.fill(0);
                }
                b"dup" if inside => {
                    if let (Some(c), Some(name)) = (t.next().and_then(number), t.next()) {
                        if c < 256 && name.starts_with(b"/") {
                            self.fonts[i].text[c] = glyph(&name[1..]);
                        }
                    }
                }
                b"def" | b"readonly" if inside => return Some(()),
                b"eexec" => return None,
                _ => {}
            }
            let rest = t.0.len();
            self.feed.at(rest);
        }
    }

    // The encoding of a compact font (Adobe TN 5176).
    fn cff(
        &mut self,
        store: &mut Store,
        f: &File,
        id: usize,
        i: usize,
        b: &mut [u8],
    ) -> Option<()> {
        stream(store, f, id, b)?;
        let n = store.aux.read(f, None, b);
        let mut d = &b[..n];
        if d.starts_with(b"OTTO") {
            let (at, _) = table(d, b"CFF ")?;
            d = d.get(at..)?;
        }
        let names = *d.get(2)? as usize;
        let tops = index(d, names)?.end;
        let top = index(d, tops)?;
        let strings = index(d, top.end)?;
        let (mut charset, mut encoding) = (0, 0);
        let body = top.item(d, 0)?;
        let mut at = 0;
        let mut last = 0i64;
        while let Some(&c) = body.get(at) {
            at += 1;
            match c {
                0..=21 => {
                    if c == 12 {
                        // A CID font has no encoding.
                        if body.get(at) == Some(&30) {
                            return None;
                        }
                        at += 1;
                    }
                    let v = usize::try_from(last).unwrap_or(0);
                    if c == 15 {
                        charset = v;
                    } else if c == 16 {
                        encoding = v;
                    }
                }
                28 => {
                    last = word(body, at)? as i64;
                    at += 2;
                }
                29 => {
                    last = long(body, at)? as i64;
                    at += 4;
                }
                30 => {
                    while body.get(at)? & 15 != 15 {
                        at += 1;
                    }
                    at += 1;
                }
                32..=246 => last = c as i64 - 139,
                247..=250 => {
                    last = (c as i64 - 247) * 256 + *body.get(at)? as i64 + 108;
                    at += 1;
                }
                251..=254 => {
                    last = 0;
                    at += 1;
                }
                _ => {}
            }
        }
        if encoding < 2 {
            return Some(());
        }
        let sid = |gid: usize| -> Option<usize> {
            if gid == 0 {
                return Some(0);
            }
            if charset < 3 {
                return (charset == 0).then_some(gid);
            }
            let kind = *d.get(charset)?;
            if kind == 0 {
                return word(d, charset + 1 + (gid - 1) * 2);
            }
            let step = if kind == 1 { 3 } else { 4 };
            let mut at = charset + 1;
            let mut gid = gid - 1;
            loop {
                let first = word(d, at)?;
                let more = if kind == 1 {
                    *d.get(at + 2)? as usize
                } else {
                    word(d, at + 2)?
                };
                if gid <= more {
                    return Some(first + gid);
                }
                gid -= more + 1;
                at += step;
            }
        };
        let named = |sid: usize| -> u32 {
            match names::SID.get(sid) {
                Some(&v) => v as u32,
                None => strings.item(d, sid - 391).map_or(0, glyph),
            }
        };
        let font = &mut self.fonts[i];
        font.text.fill(0);
        let format = *d.get(encoding)?;
        let some = *d.get(encoding + 1)? as usize;
        let mut at = encoding + 2;
        let mut gid = 1;
        for _ in 0..some {
            let c = *d.get(at)? as usize;
            let mut more = 0;
            at += 1;
            if format & 127 != 0 {
                more = *d.get(at)? as usize;
                at += 1;
            }
            for c in c..=(c + more).min(255) {
                font.text[c] = sid(gid).map_or(0, named);
                gid += 1;
            }
        }
        if format & 128 != 0 {
            for n in 0..*d.get(at)? as usize {
                let c = *d.get(at + 1 + n * 3)? as usize;
                font.text[c] = named(word(d, at + 2 + n * 3)?);
            }
        }
        Some(())
    }

    fn composite(&mut self, store: &mut Store, f: &File, dict: &[u8], i: usize, b: &mut [u8]) {
        self.name(dict, i);
        let encoding = get(dict, b"/Encoding").unwrap_or(b"");
        let name = if reference(encoding).is_some() {
            // An embedded CMap: two bytes and its own numbers.
            store
                .open(f, encoding, b)
                .and_then(|(_, o)| {
                    let v = o.of(b);
                    self.fonts[i].vertical = count(v, b"/WMode") == Some(1);
                    get(v, b"/UseCMap").or(Some(v))
                })
                .filter(|v| v.starts_with(b"/"))
                .unwrap_or(b"")
        } else {
            encoding
        };
        self.fonts[i].vertical |= name.ends_with(b"-V") || name == b"/V";
        self.fonts[i].codes = if holds(name, b"UCS2") || holds(name, b"UTF16") {
            Codes::Unicode
        } else if name.starts_with(b"/KSC") {
            Codes::Korean
        } else if holds(name, b"RKSJ") {
            Codes::ShiftJis
        } else if name.starts_with(b"/EUC-") {
            Codes::EucJp
        } else if name == b"/H" || name == b"/V" {
            Codes::Jis
        } else {
            Codes::Pair
        };
        self.fonts[i].normal = 1000;
        let mut program = None;
        let mut order = 0;
        let mut widths = 0;
        let kid = get(dict, b"/DescendantFonts").and_then(|v| store.open(f, v, b));
        let kid = kid.and_then(|(_, o)| {
            let mut t = Tokens(o.of(b));
            t.take(b"[")?;
            t.value().and_then(reference)
        });
        let mut parts = None;
        if let Some((_, o)) = kid.and_then(|id| store.find(f, id, &[], b)) {
            let kid = o.of(b);
            self.name(kid, i);
            if let Some(v) = count(kid, b"/DW") {
                self.fonts[i].normal = v.min(65535) as u16;
            }
            parts = Some((
                get(kid, b"/FontDescriptor").and_then(reference),
                get(kid, b"/CIDSystemInfo").and_then(reference),
            ));
            if let Some(info) = get(kid, b"/CIDSystemInfo") {
                order = ordering(info);
            }
            match get(kid, b"/W") {
                Some(v) if reference(v).is_some() => widths = reference(v).unwrap_or(0),
                Some(v) => {
                    let from = self.used;
                    let o = o.within(b, v);
                    self.widths(o.of(b));
                    self.fonts[i].sizes = self.close(from);
                }
                None => {}
            }
        }
        if let Some((_, o)) = (widths != 0)
            .then(|| store.find(f, widths, &[], b))
            .flatten()
        {
            let from = self.used;
            self.widths(o.of(b));
            self.fonts[i].sizes = self.close(from);
        }
        if let Some((descriptor, info)) = parts {
            let normal = self.fonts[i].normal;
            if let Some((_, o)) = descriptor.and_then(|id| store.find(f, id, &[], b)) {
                program = self.descriptor(o.of(b), i);
            }
            self.fonts[i].normal = normal;
            if let Some((_, o)) = info.and_then(|id| store.find(f, id, &[], b)) {
                order = ordering(o.of(b));
            }
        }
        if let Some(id) = get(dict, b"/ToUnicode").and_then(reference) {
            self.unicode(store, f, id, i, b);
        }
        let font = &self.fonts[i];
        if font.map.0 == font.map.1 && font.codes == Codes::Pair {
            let from = self.used;
            if order != 0 {
                self.fonts[i].rows = true;
                self.collection(order);
            } else if let Some(Program { id, kind: 2 | 3 }) = program {
                self.reverse(store, f, id, b);
            }
            self.fonts[i].map = self.close(from);
        }
    }

    // [ first [w w w] first last w ... ]
    fn widths(&mut self, list: &[u8]) {
        let mut t = Tokens(list);
        t.next();
        while let Some(first) = t.next().and_then(fixed).map(|v| (v >> 16) as usize) {
            let Some(v) = t.next() else {
                break;
            };
            let size = |v: &[u8]| ((fixed(v).unwrap_or(0) + ONE / 2) >> 16).clamp(0, 65535) as u32;
            if v == b"[" {
                let mut c = first;
                while let Some(v) = t.next().filter(|&v| v != b"]") {
                    if c < 65536 {
                        let (lo, val) = (c as u16, size(v));
                        // Same widths in a row.
                        match self.used.checked_sub(1).map(|n| self.pool[n]) {
                            Some(r) if c > first && r.hi as usize + 1 == c && r.val == val => {
                                self.pool[self.used - 1].hi = lo
                            }
                            _ => self.push(Range { lo, hi: lo, val }),
                        }
                    }
                    c += 1;
                }
            } else {
                let last = fixed(v).map_or(first, |v| (v >> 16) as usize);
                let Some(v) = t.next() else {
                    break;
                };
                if first <= last && first < 65536 {
                    self.push(Range {
                        lo: first as u16,
                        hi: last.min(65535) as u16,
                        val: size(v),
                    });
                }
            }
        }
    }

    // Character collections that number a national standard in its order:
    // the first number, and what it is in ROWS.
    fn collection(&mut self, order: u8) {
        let list: &[(u16, u16, u32)] = match order {
            1 => &[
                (1, 95, 32),
                (101, 263, KSX),
                (264, 408, KSX + 188),
                (409, 460, KSX + 334),
                (471, 494, KSX + 408),
                (495, 518, KSX + 440),
                (519, 586, KSX + 470),
                (587, 665, KSX + 564),
                (679, 933, KSX + 674),
                (1086, 3435, KSX + 1410),
                (8094, 8188, 32),
                (9333, 18154, UHC),
            ],
            _ => &[
                (1, 95, 32),
                (231, 325, 32),
                (326, 388, 0xff61),
                (633, 740, JIS),
                (741, 748, JIS + 119),
                (749, 755, JIS + 135),
                (756, 770, JIS + 153),
                (771, 778, JIS + 175),
                (780, 789, JIS + 203),
                (790, 815, JIS + 220),
                (816, 841, JIS + 252),
                (842, 924, JIS + 282),
                (925, 1010, JIS + 376),
                (1011, 1034, JIS + 470),
                (1035, 1058, JIS + 502),
                (1059, 1091, JIS + 564),
                (1092, 1124, JIS + 612),
                (1125, 4089, JIS + 1410),
                (4090, 7477, JIS + 4418),
            ],
        };
        for &(lo, hi, val) in list {
            self.push(Range { lo, hi, val });
        }
    }

    // Character map of the font program: from glyphs back to characters.
    fn reverse(
        &mut self,
        store: &mut Store,
        f: &File,
        id: usize,
        b: &mut [u8],
    ) -> Option<()> {
        let from = self.used;
        let spec = stream(store, f, id, b)?;
        let n = store.aux.read(f, None, &mut b[..2048]);
        let (at, len) = table(&b[..n], b"cmap")?;
        if !store.aux.open(&spec) || !store.aux.skip(f, at) {
            return None;
        }
        let len = len.min(b.len());
        let n = store.aux.read(f, None, &mut b[..len]);
        let d = &b[..n];
        let mut best = (0, 0);
        for n in 0..word(d, 2)?.min(64) {
            let at = 4 + n * 8;
            let sub = long(d, at + 4)?;
            let score = match (word(d, at)?, word(d, at + 2)?, word(d, sub)) {
                (3, 10, Some(12)) => 4,
                (0, _, Some(12)) => 3,
                (3, 1, Some(4)) => 2,
                (0, _, Some(4)) => 1,
                _ => 0,
            };
            if score > best.0 {
                best = (score, sub);
            }
        }
        let d = d.get(best.1..)?;
        match best.0 {
            3 | 4 => {
                for n in 0..long(d, 12)?.min(POOL) {
                    let at = 16 + n * 12;
                    let (a, z, g) = (long(d, at)?, long(d, at + 4)?, long(d, at + 8)?);
                    if a <= z && z < 0x110000 && g + z - a < 65536 {
                        self.add(
                            from,
                            Range {
                                lo: g as u16,
                                hi: (g + z - a) as u16,
                                val: a as u32,
                            },
                        );
                    }
                }
            }
            1 | 2 => {
                let some = word(d, 6)? / 2;
                for n in 0..some {
                    let z = word(d, 14 + n * 2)?;
                    let a = word(d, 16 + (some + n) * 2)?;
                    let delta = word(d, 16 + (some * 2 + n) * 2)?;
                    let here = 16 + (some * 3 + n) * 2;
                    let offset = word(d, here)?;
                    if a > z || z == 65535 && a == 65535 {
                        continue;
                    }
                    let g = (a + delta) & 65535;
                    if offset == 0 && g + z - a < 65536 {
                        self.add(
                            from,
                            Range {
                                lo: g as u16,
                                hi: (g + z - a) as u16,
                                val: a as u32,
                            },
                        );
                        continue;
                    }
                    for c in a..=z {
                        let g = if offset == 0 {
                            c
                        } else {
                            match word(d, here + offset + (c - a) * 2) {
                                Some(0) | None => continue,
                                Some(g) => g,
                            }
                        };
                        let g = ((g + delta) & 65535) as u16;
                        self.add(
                            from,
                            Range {
                                lo: g,
                                hi: g,
                                val: c as u32,
                            },
                        );
                    }
                }
            }
            _ => return None,
        }
        Some(())
    }

    pub fn font(&self, i: usize) -> &Font {
        &self.fonts[i]
    }

    /// The next code of a string: text (see Font::text), width as 48.16
    /// parts of the font size, and whether it is the one-byte code 32.
    pub fn next(&self, i: usize, s: &mut Bytes<'_>, tables: &Tables) -> Option<(u32, Fx, bool)> {
        let font = &self.fonts[i];
        let a = s.next()? as usize;
        let space = a == 32;
        let advance = |w: u32| (w as i64 * font.scale) >> 16;
        let (code, pair) = match font.codes {
            Codes::Byte => {
                return Some((font.mark(font.text[a]), advance(font.width[a] as u32), space));
            }
            Codes::Korean if !(0x81..0xff).contains(&a) => (a, false),
            Codes::ShiftJis if !matches!(a, 0x81..=0x9f | 0xe0..=0xfc) => (a, false),
            Codes::EucJp if !(0xa1..0xff).contains(&a) && a != 0x8e => (a, false),
            _ => (a << 8 | s.next().unwrap_or(0) as usize, true),
        };
        let mut text = 0;
        if let Some(r) = self.look(font.map, code) {
            let n = (code - r.lo as usize) as u32;
            text = match r.val & !0xffff {
                KSX if font.rows => tables.ksx((r.val as u16 as u32 + n) as usize),
                UHC if font.rows => tables.uhc(n as usize),
                JIS if font.rows => tables.jis((r.val as u16 as u32 + n) as usize),
                _ => r.val + n,
            };
        }
        if text == 0 {
            text = match font.codes {
                Codes::Unicode if (0xd800..0xdc00).contains(&code) => {
                    let lo = (s.next().unwrap_or(0) as u32) << 8 | s.next().unwrap_or(0) as u32;
                    0x10000 + ((code as u32 - 0xd800) << 10) + (lo & 0x3ff)
                }
                Codes::Unicode => code as u32,
                Codes::Korean => tables.korean(code),
                Codes::ShiftJis => tables.shift_jis(code),
                Codes::EucJp => tables.euc_jp(code),
                Codes::Jis => tables.euc_jp(code | 0x8080),
                _ => 0,
            };
        }
        let width = match font.codes {
            Codes::Pair => self
                .look(font.sizes, code)
                .map_or(font.normal as u32, |r| r.val),
            // The numbers of the glyphs are not known here.
            Codes::Unicode if code < 0x2000 => 500,
            _ if !pair => 500,
            _ => font.normal as u32,
        };
        Some((font.mark(text), advance(width), space && !pair))
    }
}
// Places in a national standard instead of characters.
const KSX: u32 = 1 << 24;
const UHC: u32 = 2 << 24;
const JIS: u32 = 3 << 24;

impl Font {
    // Private characters of symbol fonts, mostly bullets.
    fn mark(&self, c: u32) -> u32 {
        if !(0xf020..0xf100).contains(&c) {
            return c;
        }
        let i = (c - 0xf000) as usize;
        if self.marks == Marks::Wings {
            return match i as u8 {
                0x4a => 0x263a,
                0x6c | 0x9f | 0xa4 => 0x25cf,
                0x6e | 0xa7 | 0xfe => 0x25a0,
                0x6f..=0x72 | 0xa8 => 0x25a1,
                0x75 | 0x76 | 0xad => 0x25c6,
                0xa1 | 0xa6 => 0x25cb,
                0xd8 | 0xf0 => 0x25b6,
                0xdf => 0x2190,
                0xe0 | 0xe8 | 0xf2 => 0x2192,
                0xfb => 0xd7,
                0xfc => 0x221a,
                0x20 => 32,
                _ => 0x2022,
            };
        }
        // Word writes bullets this way without naming the font.
        names::SYMBOL[i - 32] as u32
    }
}

fn stream(store: &mut Store, f: &File, id: usize, b: &mut [u8]) -> Option<Spec> {
    let (_, o): (_, Object) = store.find(f, id, &[], &mut b[..4096])?;
    let spec = store.spec(f, o.of(b), o.start)?;
    store.aux.open(&spec).then_some(spec)
}
fn ordering(info: &[u8]) -> u8 {
    match get(info, b"/Ordering") {
        Some(b"(Korea1)") => 1,
        Some(b"(Japan1)") => 2,
        _ => 0,
    }
}
fn code(token: &[u8]) -> usize {
    bytes(token).fold(0, |v, c| (v << 8 | c as usize) & 0xffffff)
}
// Like fixed(), with 32 fraction bits.
fn fine(s: &[u8]) -> Option<i64> {
    let whole = fixed(s)?;
    let n = s.iter().position(|&c| c == b'.')?;
    let (mut part, mut scale) = (0u64, 1u64);
    for &c in s[n + 1..].iter().take(9) {
        if !c.is_ascii_digit() {
            break;
        }
        part = part * 10 + (c - b'0') as u64;
        scale *= 10;
    }
    let v = ((whole.unsigned_abs() >> 16) << 32) as i64 + ((part << 32) / scale) as i64;
    Some(if whole < 0 { -v } else { v })
}
// A table of a TrueType or OpenType font.
fn table(d: &[u8], name: &[u8; 4]) -> Option<(usize, usize)> {
    for n in 0..word(d, 4)?.min(64) {
        let at = 12 + n * 16;
        if d.get(at..at + 4)? == name {
            return Some((long(d, at + 8)?, long(d, at + 12)?));
        }
    }
    None
}
struct List {
    at: usize,
    count: usize,
    size: usize,
    end: usize,
}
fn index(d: &[u8], at: usize) -> Option<List> {
    let count = word(d, at)?;
    if count == 0 {
        return Some(List {
            at,
            count,
            size: 1,
            end: at + 2,
        });
    }
    let size = *d.get(at + 2)? as usize;
    if !(1..=4).contains(&size) {
        return None;
    }
    let mut v = List {
        at,
        count,
        size,
        end: 0,
    };
    v.end = v.data(d, count)?;
    Some(v)
}
impl List {
    fn data(&self, d: &[u8], n: usize) -> Option<usize> {
        let at = self.at + 3 + n * self.size;
        let v = d
            .get(at..at + self.size)?
            .iter()
            .fold(0usize, |v, &c| v << 8 | c as usize);
        (self.at + 2 + (self.count + 1) * self.size).checked_add(v)
    }
    fn item<'a>(&self, d: &'a [u8], n: usize) -> Option<&'a [u8]> {
        if n >= self.count {
            return None;
        }
        d.get(self.data(d, n)?..self.data(d, n + 1)?)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn glyph_names_and_unicode_strings() {
        for (name, c) in [
            (b"A".as_slice(), 65),
            (b"zero.oldstyle", 48),
            (b"f_i", 0x66 | 0x69 << 16),
            (b"uniAC00", 0xac00),
            (b"u1F600", 0x1f600),
            (b"ffi", 0xfb03),
            (b"quoteright", 0x2019),
            (b".notdef", 0),
            (b"a65", 0),
            (b"g123", 0),
        ] {
            assert_eq!(glyph(name), c, "{}", String::from_utf8_lossy(name));
        }
        assert_eq!((numbered(b"a65", 65), numbered(b"a65", 66)), (65, 0));
        assert_eq!(target(b"<D55C>"), 0xd55c);
        assert_eq!(target(b"<D83DDE00>"), 0x1f600);
        assert_eq!(target(b"<00660069>"), 0x66 | 0x69 << 16);
        assert_eq!(target(b"<006600660069>"), 0xfb03);
        assert_eq!(target(b"<>"), 0);
        assert_eq!(names::NAMES.first(), Some(&1));
        assert_eq!(fine(b"0.001"), Some((1i64 << 32) / 1000));
    }
}
