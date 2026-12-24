//! Text of HWP 5 documents: the compound file around it, the records of a
//! section and the order in which they are read. Written from the format
//! description that Hancom published:
//! 본 제품은 한글과컴퓨터의 한글 문서 파일(.hwp) 공개 문서를 참고하여 개발하였습니다.
//!
//! C owns the memory and opens the file. A section is unpacked in one pass
//! that keeps only the records with text, tables and numbers.
use crate::{
    ebook::{Output, Pump},
    table::{Table, ITEM},
};
use core::{ffi::c_void, mem::size_of, slice};
use miniz_oxide::inflate::{
    core::{decompress, inflate_flags::*, DecompressorOxide},
    TINFLStatus,
};

type Read = unsafe extern "C" fn(*mut c_void, u32, *mut u8, usize) -> bool;

const SECTIONS: usize = 256;
const NONE: u32 = 0xffff_fffa; // and above: end of a chain, free, tables
const WINDOW: usize = 32768;
const SHAPES: usize = 4096;
const LISTS: usize = 48;
const LEVELS: usize = 7;
const FORMAT: usize = 12;

// Records
const NUMBERING: u32 = 0x17;
const BULLET: u32 = 0x18;
const SHAPE: u32 = 0x19;
const STYLE: u32 = 0x1a;
const PARA: u32 = 0x42;
const TEXT: u32 = 0x43;
const CTRL: u32 = 0x47;
const LIST: u32 = 0x48;
const GRID: u32 = 0x4d;
const FORMULA: u32 = 0x58;

#[derive(Clone, Copy)]
struct Entry {
    start: u32,
    size: u32,
}

#[derive(Clone, Copy)]
struct Format {
    kind: u8,
    start: u16,
    text: [u16; FORMAT],
}

/// Everything about an open file. Valid when filled with zeros.
pub struct Work {
    size: u32,
    shift: u32,
    mini: Entry, // the stream of the small streams
    small: u32,  // first sector of their table
    limit: u32,
    fats: [u32; 1024],
    cached: u32, // number of the sector of the table in memory, plus one
    fat: [u8; 4096],
    packed: bool,
    locked: u32,
    sections: [Entry; SECTIONS],
    count: usize,
    info: Entry,
    preview: Entry,
    shapes: [u32; SHAPES], // kind, level and number of the list of a paragraph
    styles: [bool; 256],   // of titles
    formats: [[Format; LEVELS]; LISTS],
    counters: [[u16; LEVELS]; LISTS],
    bullets: [u16; LISTS],
    lists: usize,
    marks: usize,
    kinds: usize,
    names: usize,
    outline: usize,
    inflate: DecompressorOxide,
    window: [u8; WINDOW],
    input: [u8; 4096],
}

struct File {
    ctx: *mut c_void,
    read: Read,
    pump: Pump,
}
impl File {
    fn read(&self, at: u32, out: &mut [u8]) -> Option<()> {
        unsafe { (self.read)(self.ctx, at, out.as_mut_ptr(), out.len()) }.then_some(())
    }
    fn alive(&self) -> Option<()> {
        self.pump.is_none_or(|f| f()).then_some(())
    }
}

fn le16(b: &[u8], at: usize) -> u32 {
    b.get(at..at + 2).map_or(0, |b| b[0] as u32 | (b[1] as u32) << 8)
}
fn le32(b: &[u8], at: usize) -> u32 {
    le16(b, at) | le16(b, at + 2) << 16
}

impl Work {
    // The compound file

    fn place(&self, sector: u32) -> Option<u32> {
        let at = (sector as u64 + 1) << self.shift;
        (at < self.size as u64).then_some(at as u32)
    }
    fn next(&mut self, file: &File, sector: u32) -> Option<u32> {
        let per = self.shift - 2;
        let table = *self.fats.get((sector >> per) as usize)?;
        if self.cached != table.wrapping_add(1) {
            let at = self.place(table)?;
            self.cached = 0;
            file.read(at, self.fat.get_mut(..1 << self.shift)?)?;
            self.cached = table.wrapping_add(1);
        }
        Some(le32(&self.fat, (sector as usize & ((1 << per) - 1)) * 4))
    }
    /// The sector at an offset of a chain
    fn seek(&mut self, file: &File, mut sector: u32, offset: u32) -> Option<u32> {
        for _ in 0..offset >> self.shift {
            sector = self.next(file, sector)?;
        }
        Some(sector)
    }
    fn mount(&mut self, file: &File, size: u32) -> Option<()> {
        let mut head = [0; 80];
        file.read(0, &mut head)?;
        if head[..8] != [0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1] {
            return None;
        }
        self.size = size;
        self.shift = le16(&head, 30);
        if !matches!(self.shift, 9 | 12) || le16(&head, 32) != 6 {
            return None;
        }
        self.limit = le32(&head, 56);
        self.small = le32(&head, 60);
        self.fats = [u32::MAX; 1024];
        let mut n = 109;
        file.read(76, &mut self.input[..n * 4])?;
        for (i, f) in self.fats[..n].iter_mut().enumerate() {
            *f = le32(&self.input, i * 4);
        }
        // More of the list for files above 7 MB
        let mut more = le32(&head, 68);
        while more < NONE && n < self.fats.len() {
            let at = self.place(more)?;
            let words = (1usize << self.shift) / 4;
            file.read(at, &mut self.input[..words * 4])?;
            for i in 0..words - 1 {
                if let Some(f) = self.fats.get_mut(n) {
                    *f = le32(&self.input, i * 4);
                }
                n += 1;
            }
            more = le32(&self.input, words * 4 - 4);
        }
        self.directory(file, le32(&head, 48))
    }
    fn directory(&mut self, file: &File, mut sector: u32) -> Option<()> {
        let mut entry = [0; 128];
        let mut header = None;
        let per = 1u32 << (self.shift - 7);
        for i in 0..8192u32 {
            if sector >= NONE {
                break;
            }
            let at = self.place(sector)? + (i % per) * 128;
            file.read(at, &mut entry)?;
            if i % per == per - 1 {
                sector = self.next(file, sector)?;
            }
            let e = Entry {
                start: le32(&entry, 116),
                size: le32(&entry, 120).min(self.size),
            };
            let mut name = [0; 24];
            for (i, c) in name.iter_mut().enumerate() {
                *c = le16(&entry, i * 2).min(255) as u8;
            }
            let n = (le16(&entry, 64) as usize / 2).saturating_sub(1).min(24);
            match (entry[66], &name[..n]) {
                (5, _) => self.mini = e,
                (2, b"FileHeader") => header = Some(e),
                (2, b"DocInfo") => self.info = e,
                (2, b"PrvText") => self.preview = e,
                (2, name) => {
                    let digits = name.strip_prefix(b"Section").unwrap_or(b"");
                    if (1..=3).contains(&digits.len()) && digits.iter().all(u8::is_ascii_digit) {
                        let k = digits.iter().fold(0, |n, d| n * 10 + (d - b'0') as usize);
                        if let Some(s) = self.sections.get_mut(k).filter(|s| s.size == 0) {
                            *s = e;
                            self.count = self.count.max(k + 1);
                        }
                    }
                }
                _ => (),
            }
        }
        let header = header?;
        let mut start = [0; 40];
        let mut got = 0;
        self.stream(file, header, &mut |b| {
            let n = b.len().min(start.len() - got);
            start[got..got + n].copy_from_slice(&b[..n]);
            got += n;
            got < start.len()
        })?;
        if !start.starts_with(b"HWP Document File") {
            return None;
        }
        let flags = le32(&start, 36);
        self.packed = flags & 1 != 0;
        // 2 password, 4 distribution copy, 16 and 256 rights management
        self.locked = flags & (2 | 4 | 16 | 256);
        Some(())
    }
    /// Bytes of a stream in pieces, until the callback has enough.
    fn stream(&mut self, file: &File, e: Entry, call: &mut dyn FnMut(&[u8]) -> bool) -> Option<()> {
        let small = e.size < self.limit;
        let mut left = e.size;
        let mut sector = e.start;
        let step = if small { 64 } else { 1u32 << self.shift };
        // Where the table of the small ones and their stream were read last
        let (mut table, mut near) = ((0, self.small), (0, self.mini.start));
        while left > 0 {
            if sector >= NONE {
                return None;
            }
            let at = if small {
                let offset = sector.checked_mul(64)?;
                if offset >= self.mini.size {
                    return None;
                }
                let block = offset >> self.shift;
                if block < near.0 {
                    near = (0, self.mini.start);
                }
                near = (block, self.seek(file, near.1, (block - near.0) << self.shift)?);
                self.place(near.1)? + (offset & ((1 << self.shift) - 1))
            } else {
                self.place(sector)?
            };
            // Neighbours are read together.
            let mut n = left.min(step);
            let mut following = if small {
                let offset = sector.checked_mul(4)?;
                let block = offset >> self.shift;
                if block < table.0 {
                    table = (0, self.small);
                }
                table = (block, self.seek(file, table.1, (block - table.0) << self.shift)?);
                let mut word = [0; 4];
                let at = self.place(table.1)? + (offset & ((1 << self.shift) - 1));
                file.read(at, &mut word)?;
                le32(&word, 0)
            } else {
                self.next(file, sector)?
            };
            while !small && left > n && following == sector + 1 && n + step <= 4096 {
                sector = following;
                following = self.next(file, sector)?;
                n += (left - n).min(step);
            }
            let data = self.input.get_mut(..n as usize)?;
            file.read(at, data)?;
            left -= n;
            // The callbacks do not touch the input buffer.
            let data: *const [u8] = data;
            if !call(unsafe { &*data }) {
                return Some(());
            }
            sector = following;
            file.alive()?;
        }
        Some(())
    }

    /// The records of a stream: tag, level, and the first bytes of each as
    /// many as the filter asks for.
    fn records(&mut self, file: &File, e: Entry, sift: &mut Sift<'_>) -> Option<()> {
        if !self.packed {
            return self.stream(file, e, &mut |b| sift.feed(b));
        }
        // The state is taken out while the file is read.
        self.inflate.init();
        let state: *mut DecompressorOxide = &mut self.inflate;
        let window: *mut [u8; WINDOW] = &mut self.window;
        // Nothing in stream() touches these two.
        let (state, window) = unsafe { (&mut *state, &mut *window) };
        let (mut at, mut ok, mut done) = (0, true, false);
        self.stream(file, e, &mut |mut b| {
            loop {
                let (status, used, made) =
                    decompress(state, b, window, at, TINFL_FLAG_HAS_MORE_INPUT);
                let more = sift.feed(&window[at..at + made]);
                at = (at + made) & (WINDOW - 1);
                b = &b[used..];
                match status {
                    TINFLStatus::HasMoreOutput if more => continue,
                    TINFLStatus::NeedsMoreInput if more => return true,
                    TINFLStatus::Done => done = true,
                    _ if !more => done = true,
                    _ => ok = false,
                }
                return false;
            }
        })?;
        (ok || done || sift.n > 0).then_some(())
    }

    // Lists and styles of the document

    fn describe(&mut self, file: &File) -> Option<()> {
        let info = self.info;
        let mut buf = [0u8; 400];
        let me: *mut Self = self;
        let mut sift = Sift::new(&mut buf);
        let mut each = |tag, data: &[u8]| {
            // Only fields that the file part does not use
            let w = unsafe { &mut *me };
            match tag {
                NUMBERING if w.lists < LISTS => {
                    let mut at = 0;
                    for f in &mut w.formats[w.lists] {
                        f.kind = (le32(data, at) >> 5 & 31) as u8;
                        let n = le16(data, at + 12) as usize;
                        for (i, c) in f.text.iter_mut().take(n).enumerate() {
                            *c = le16(data, at + 14 + i * 2) as u16;
                        }
                        at += 14 + n * 2;
                    }
                    for (i, f) in w.formats[w.lists].iter_mut().enumerate() {
                        f.start = le32(data, at + 2 + i * 4).clamp(1, 60000) as u16;
                    }
                    w.lists += 1;
                }
                BULLET if w.marks < LISTS => {
                    w.bullets[w.marks] = le16(data, 12) as u16;
                    w.marks += 1;
                }
                SHAPE if w.kinds < SHAPES => {
                    w.shapes[w.kinds] = (le32(data, 0) >> 23 & 31) << 16 | le16(data, 30);
                    w.kinds += 1;
                }
                STYLE if w.names < 256 => {
                    let n = le16(data, 0) as usize;
                    let title = |at: usize, s: &str| {
                        s.encode_utf16().enumerate().all(|(i, c)| le16(data, at + i * 2) == c as u32)
                    };
                    w.styles[w.names] = title(2, "제목") || title(4 + n * 2, "Heading") || title(4 + n * 2, "Title");
                    w.names += 1;
                }
                _ => (),
            }
        };
        sift.each = Some(&mut each);
        self.records(file, info, &mut sift)
    }
}

/// Cuts a stream into records and keeps the useful part of them. With a
/// callback every record is handed over, else they are collected.
struct Sift<'a> {
    buf: &'a mut [u8],
    n: usize,
    head: [u8; 8],
    have: usize,
    left: u32,
    keep: u32,
    full: bool,
    #[allow(clippy::type_complexity)]
    each: Option<&'a mut dyn FnMut(u32, &[u8])>,
}
/// In front of a collected record: tag, level and length
const HEAD: usize = 8;

impl<'a> Sift<'a> {
    fn new(buf: &'a mut [u8]) -> Self {
        Self {
            buf,
            n: 0,
            head: [0; 8],
            have: 0,
            left: 0,
            keep: 0,
            full: false,
            each: None,
        }
    }
    fn feed(&mut self, mut b: &[u8]) -> bool {
        while !b.is_empty() && !self.full {
            if self.left > 0 {
                let n = b.len().min(self.left as usize);
                let k = n.min(self.keep as usize);
                if let Some(to) = self.buf.get_mut(self.n..self.n + k) {
                    to.copy_from_slice(&b[..k]);
                    self.n += k;
                }
                self.keep -= k as u32;
                self.left -= n as u32;
                b = &b[n..];
                if self.left == 0 {
                    self.finish();
                }
                continue;
            }
            self.head[self.have] = b[0];
            self.have += 1;
            b = &b[1..];
            let word = le32(&self.head, 0);
            let long = word >> 20 == 0xfff;
            if self.have < 4 || long && self.have < 8 {
                continue;
            }
            self.have = 0;
            self.left = if long { le32(&self.head, 4) } else { word >> 20 };
            let tag = word & 1023;
            let want = match tag {
                PARA => 12,
                TEXT => u32::MAX,
                CTRL => 200,
                LIST | GRID => 16,
                FORMULA => 1000,
                NUMBERING | BULLET | SHAPE | STYLE => 390,
                _ => 0,
            };
            self.keep = want.min(self.left);
            if self.each.is_some() {
                self.n = HEAD;
            }
            // Text is only kept as a whole.
            let room = self.buf.len().saturating_sub(self.n + HEAD + 2);
            if want != 0 && room < self.keep as usize {
                if self.each.is_none() {
                    self.full = true;
                    break;
                }
                self.keep = room as u32;
            }
            if want != 0 {
                if self.each.is_some() {
                    self.n = 0;
                }
                let head = [tag as u8, (word >> 10 & 1023).min(255) as u8, 0, 0];
                self.buf[self.n..self.n + 4].copy_from_slice(&head);
                self.buf[self.n + 4..self.n + 8].copy_from_slice(&self.keep.to_le_bytes());
                self.n += HEAD;
            }
            if self.left == 0 {
                self.finish();
            }
        }
        !self.full
    }
    fn finish(&mut self) {
        if let Some(call) = &mut self.each {
            if self.n >= HEAD {
                let tag = self.buf[0] as u32;
                call(tag, &self.buf[HEAD..self.n]);
            }
            self.n = 0;
            self.buf[0] = 0;
        }
    }
}

// The text

#[derive(Clone, Copy)]
struct Record<'a> {
    tag: u32,
    level: u8,
    data: &'a [u8],
    next: usize,
}

struct Writer<'a, 'o, 'b> {
    w: &'a mut Work,
    data: &'a [u8],
    out: &'o mut Output<'b>,
    table: Option<Table>,
    // Table rows without columns: the cells stand behind each other.
    flat: bool,
    // What belongs in front of the next character
    label: [u8; 48],
    labels: usize,
    high: u32,
    pump: Pump,
    check: usize,
}

const DEPTH: u8 = 3;

impl<'a> Writer<'a, '_, '_> {
    fn record(&self, at: usize) -> Option<Record<'a>> {
        let head = self.data.get(at..at + HEAD)?;
        let n = le32(head, 4) as usize;
        Some(Record {
            tag: head[0] as u32,
            level: head[1],
            data: self.data.get(at + HEAD..(at + HEAD).checked_add(n)?)?,
            next: at + HEAD + n,
        })
    }
    /// The end of what belongs to the record at a place
    fn end(&self, at: usize) -> usize {
        let Some(r) = self.record(at) else {
            return self.data.len();
        };
        let mut next = r.next;
        while let Some(n) = self.record(next).filter(|n| n.level > r.level) {
            next = n.next;
        }
        next
    }
    fn put(&mut self, c: char) -> Option<()> {
        if let Some(t) = &mut self.table {
            return t.put(self.out, c);
        }
        if c > ' ' && self.labels > 0 {
            let n = core::mem::take(&mut self.labels);
            self.out.line()?;
            let label = self.label;
            self.out.raw(&label[..n])?;
        }
        self.out.put(c)
    }
    fn line(&mut self) -> Option<()> {
        self.high = 0;
        if self.table.is_some() || self.flat {
            return self.put(' ');
        }
        self.out.line()
    }
    fn word(&mut self, c: u32) -> Option<()> {
        let c = match c {
            0xd800..=0xdbff => {
                self.high = c;
                return Some(());
            }
            0xdc00..=0xdfff if self.high != 0 => 0x10000 + ((self.high - 0xd800) << 10) + c - 0xdc00,
            _ => c,
        };
        self.high = 0;
        self.put(sign(c))
    }
    fn string(&mut self, data: &[u8], n: usize) -> Option<()> {
        data.as_chunks::<2>().0.iter().take(n).try_for_each(|c| {
            let c = u16::from_le_bytes(*c);
            self.word(if c < 32 { 32 } else { c as u32 })
        })
    }
    fn number(&mut self, n: u32, kind: u8) -> Option<()> {
        numeral(n, kind, &mut |c| self.put(c))
    }

    /// Paragraphs of one list, from a place on. Returns where they end.
    fn paragraphs(&mut self, mut at: usize, level: u8, depth: u8) -> Option<usize> {
        while let Some(r) = self.record(at) {
            if r.level < level || (r.level == level && r.tag != PARA) {
                break;
            }
            let end = self.end(at);
            if r.tag == PARA && r.level == level {
                self.paragraph(at, end, depth)?;
            }
            at = end;
        }
        Some(at)
    }

    fn paragraph(&mut self, at: usize, end: usize, depth: u8) -> Option<()> {
        if at - self.check.min(at) >= 8192 {
            self.check = at;
            if self.pump.is_some_and(|f| !f()) {
                return None;
            }
        }
        let r = self.record(at)?;
        let mut next = r.next;
        let Some(text) = self.record(next).filter(|t| t.tag == TEXT && next < end) else {
            return self.line();
        };
        next = text.next;
        self.line()?;
        if self.table.is_none() && !self.flat {
            self.mark(r.data)?;
        }
        let mut notes = [0; 6];
        let mut found = 0;
        let words = text.data.as_chunks::<2>().0;
        let mut i = 0;
        while let Some(c) = words.get(i) {
            let c = u16::from_le_bytes(*c) as u32;
            i += 1;
            match c {
                32.. => self.word(c)?,
                9 => {
                    self.put(' ')?;
                    i += 7;
                }
                10 => {
                    // A new line of the same paragraph
                    self.line()?;
                }
                24 => self.put('-')?,
                30 | 31 => self.put(' ')?,
                4..=8 | 19 | 20 => i += 7,
                1..=3 | 11 | 12 | 14..=18 | 21..=23 => {
                    i += 7;
                    // Its object: the next one that belongs to this paragraph
                    while next < end {
                        let Some(o) = self.record(next) else {
                            break;
                        };
                        if o.tag == CTRL && o.level == r.level + 1 {
                            break;
                        }
                        next = o.next;
                    }
                    if next >= end {
                        continue;
                    }
                    let to = self.end(next);
                    let id = self.record(next)?.data.get(..4).unwrap_or(b"    ");
                    if matches!(id, b"  nf" | b"  ne") {
                        let n = le32(self.record(next)?.data, 4);
                        self.put('[')?;
                        self.number(n, 0)?;
                        self.put(']')?;
                        if found < notes.len() {
                            notes[found] = next;
                            found += 1;
                        }
                    } else {
                        self.object(next, to, depth)?;
                    }
                    next = to;
                }
                _ => (),
            }
        }
        self.labels = 0;
        for &at in &notes[..found] {
            // The notes follow their paragraph.
            let n = le32(self.record(at)?.data, 4);
            if self.table.is_none() {
                self.line()?;
                self.label[..2].copy_from_slice(b"> ");
                self.labels = 2;
            }
            self.put('[')?;
            self.number(n, 0)?;
            self.put(']')?;
            self.put(' ')?;
            let to = self.end(at);
            let flat = core::mem::replace(&mut self.flat, true);
            self.lists(at, to, depth)?;
            self.flat = flat;
        }
        if found > 0 {
            self.line()?;
        }
        Some(())
    }

    /// The text of all lists in an object
    fn lists(&mut self, at: usize, end: usize, depth: u8) -> Option<()> {
        if depth >= DEPTH {
            return Some(());
        }
        let mut at = self.record(at)?.next;
        while at < end {
            let r = self.record(at)?;
            at = if r.tag == LIST {
                self.paragraphs(r.next, r.level, depth + 1)?
            } else {
                r.next
            };
        }
        Some(())
    }

    fn object(&mut self, at: usize, end: usize, depth: u8) -> Option<()> {
        let data = self.record(at)?.data;
        match data.get(..4)? {
            b" lbt" => {
                if depth >= DEPTH {
                    return Some(());
                }
                self.line()?;
                self.grid(at, end, depth)?;
                self.line()
            }
            b" osg" => {
                self.line()?;
                self.lists(at, end, depth)?;
                self.line()
            }
            b"onta" => {
                // Notes have their number in front already.
                let kind = le32(data, 4);
                if !matches!(kind & 15, 1 | 2) {
                    self.number(le16(data, 8), (kind >> 4) as u8)?;
                }
                Some(())
            }
            b"dces" => {
                self.w.outline = le16(data, 18) as usize;
                Some(())
            }
            b"tudt" => {
                let n = le16(data, 4) as usize;
                self.string(data.get(6..)?, n)?;
                let rest = data.get(6 + n * 2..).unwrap_or(&[]);
                self.put('(')?;
                self.string(rest.get(2..).unwrap_or(&[]), le16(rest, 0) as usize)?;
                self.put(')')
            }
            b"spct" => self.string(data.get(6..)?, le16(data, 4) as usize),
            b"deqe" => {
                self.lists(at, end, depth)?;
                let mut at = self.record(at)?.next;
                while at < end {
                    let r = self.record(at)?;
                    if r.tag == FORMULA {
                        self.string(r.data.get(6..)?, le16(r.data, 4) as usize)?;
                    }
                    at = r.next;
                }
                self.put(' ')
            }
            _ => Some(()),
        }
    }

    fn grid(&mut self, at: usize, end: usize, depth: u8) -> Option<()> {
        // A caption comes first, then the table, then its cells.
        let mut next = self.record(at)?.next;
        let mut size = (0, 0);
        let mut level = 0;
        while next < end && level == 0 {
            let r = self.record(next)?;
            match r.tag {
                LIST => {
                    next = self.paragraphs(r.next, r.level, depth + 1)?;
                    continue;
                }
                GRID => {
                    size = (le16(r.data, 4), le16(r.data, 6));
                    level = r.level;
                }
                _ => (),
            }
            next = r.next;
        }
        self.line()?;
        let first = next;
        // Look at the cells: which columns are joined, is there a heading?
        let (mut joined, mut empty, mut banner, mut tall) = (0, false, 0, false);
        let mut n = 0;
        while next < end {
            let r = self.record(next)?;
            let mut to = r.next;
            if r.tag == LIST && r.level == level {
                while to < end && self.record(to).is_some_and(|s| s.tag != LIST || s.level != level) {
                    to = self.record(to)?.next;
                }
                let (row, across, down) = (le16(r.data, 10), le16(r.data, 12), le16(r.data, 14));
                let some = self.filled(r.next, to);
                if row == 0 && across >= size.1 && n == 0 && size.1 > 1 && size.0 > 1 {
                    banner = to;
                } else {
                    joined += (across > 1) as u32;
                }
                if row == (banner != 0) as u32 {
                    empty |= !some;
                    tall |= down > 1;
                }
                n += 1;
            }
            next = to;
        }
        let nested = self.table.is_some();
        let rows = size.0 - (banner != 0 && size.0 > 0) as u32;
        let columns = !nested && !self.flat && size.1 > 1 && joined * 4 <= rows && n > 1;
        let shown = columns && size.1 <= 40;
        let mut next = first;
        if banner != 0 && !nested {
            let r = self.record(next)?;
            self.paragraphs(r.next, r.level, depth + 1)?;
            self.line()?;
            next = banner;
        }
        let (mut row, mut col) = ((banner != 0) as u32, 0);
        if shown {
            self.table = Some(Table::new(self.out, rows > 1 && !empty && !tall)?);
        }
        let flat = self.flat;
        while next < end {
            let r = self.record(next)?;
            if r.tag != LIST || r.level != level {
                next = r.next;
                continue;
            }
            let (x, y) = (le16(r.data, 8), le16(r.data, 10));
            if let Some(t) = &mut self.table {
                if shown {
                    while row < y.min(size.0) {
                        t.row(self.out)?;
                        row += 1;
                        col = 0;
                    }
                    while col < x.min(size.1) {
                        t.cell(self.out)?;
                        col += 1;
                    }
                }
            } else if size.1 > 1 {
                // Cells of a form: behind each other, a longer one apart
                let single = le16(r.data, 0) < 2;
                if y != row || !single {
                    self.flat = false;
                    self.line()?;
                    row = y;
                } else if !self.out.start() && self.labels == 0 {
                    self.put(' ')?;
                    self.put('│')?;
                    self.put(' ')?;
                }
                self.flat = flat || single;
            }
            next = self.paragraphs(r.next, r.level, depth + 1)?.max(r.next);
            self.labels = 0;
        }
        self.flat = flat;
        if shown {
            self.table.take()?.end(self.out)?;
        }
        Some(())
    }
    /// Is there any text in a cell?
    fn filled(&self, mut at: usize, end: usize) -> bool {
        while at < end {
            let Some(r) = self.record(at) else {
                return false;
            };
            if r.tag == TEXT && r.data.as_chunks::<2>().0.iter().any(|c| u16::from_le_bytes(*c) > 32) {
                return true;
            }
            at = r.next;
        }
        false
    }

    /// Number, bullet or heading of a paragraph
    #[inline(never)]
    fn mark(&mut self, data: &[u8]) -> Option<()> {
        let chars = le32(data, 0) & 0x7fff_ffff;
        let shape = le16(data, 8) as usize;
        let title = data.get(10).is_some_and(|s| self.w.styles[*s as usize]);
        let shape = self.w.shapes.get(shape).copied().unwrap_or(0);
        let kind = shape >> 16 & 3;
        let level = ((shape >> 18) as usize & 7).min(LEVELS - 1);
        let id = match kind {
            1 => self.w.outline,
            _ => shape as usize & 0xffff,
        }
        .clamp(1, LISTS)
            - 1;
        let mut label = [0u8; 48];
        let mut n = 0;
        let mut put = |c: char| {
            let k = c.len_utf8();
            if n + k < label.len() - 8 {
                c.encode_utf8(&mut label[n..]);
                n += k;
            }
            Some(())
        };
        if title || kind == 1 && level < 3 && chars < 60 {
            put('#');
            put(' ');
        } else if kind != 0 {
            put(ITEM as char);
            put((b'0' + level.min(5) as u8) as char);
        }
        if matches!(kind, 1 | 2) && id < self.w.lists {
            // Outlines and numbers of the same list count together.
            let formats = &self.w.formats[id];
            let count = &mut self.w.counters[id];
            for (i, c) in count.iter_mut().enumerate() {
                if i > level {
                    *c = 0;
                } else if *c == 0 {
                    *c = formats[i].start;
                } else if i == level {
                    *c = c.saturating_add(1);
                }
            }
            let text = &formats[level].text;
            let mut i = 0;
            while i < text.len() && text[i] != 0 {
                let next = text.get(i + 1).copied().unwrap_or(0) as u32;
                match (text[i] as u32, char::from_u32(next)) {
                    (0x5e, Some(d @ '1'..='7')) => {
                        let k = d as usize - '1' as usize;
                        numeral(count[k].max(1) as u32, formats[k].kind, &mut put)?;
                        i += 1;
                    }
                    (0x5e, Some(d @ ('n' | 'N'))) => {
                        for k in 0..=level {
                            if k > 0 {
                                put('.');
                            }
                            numeral(count[k].max(1) as u32, formats[k].kind, &mut put)?;
                        }
                        if d == 'N' {
                            put('.');
                        }
                        i += 1;
                    }
                    // A space inside would end the mark for the reader.
                    (32, _) => (),
                    (c, _) => {
                        put(sign(c));
                    }
                }
                i += 1;
            }
            put(' ');
        } else if kind == 3 {
            let c = self.w.bullets[..self.w.marks].get(id).map_or(0, |c| *c as u32);
            put(if c < 33 { '•' } else { sign(c) });
            put(' ');
        } else if kind != 0 && !title {
            put('•');
            put(' ');
        }
        self.label = label;
        self.labels = n;
        Some(())
    }
}

/// Characters of the private areas: old symbol fonts and boxed numbers.
fn sign(c: u32) -> char {
    match c {
        0xf02b1..=0xf02ba => char::from_u32(0x2460 + c - 0xf02b1),
        0xf000..=0xf0ff => Some(match c & 255 {
            0x6c | 0x9f => '●',
            0x6e | 0xa7 => '■',
            0x71 | 0x6f | 0xa8 => '□',
            0x74..=0x76 => '◆',
            0xd8 | 0xe0 | 0xe8 => '▶',
            0xfc => '√',
            0x46 => '☞',
            0xab | 0xb6 => '★',
            b @ 0x80..=0x8a => char::from_u32(0x2460 + b.saturating_sub(0x81)).unwrap_or('•'),
            _ => '•',
        }),
        0xe000..=0xf8ff | 0xf0000.. => Some('•'),
        0..=31 => Some(' '),
        _ => char::from_u32(c),
    }
    .unwrap_or('\u{fffd}')
}

/// A number in one of the forms of the program
fn numeral(n: u32, kind: u8, put: &mut dyn FnMut(char) -> Option<()>) -> Option<()> {
    let nth = |s: &'static str| s.chars().nth((n.max(1) as usize - 1) % s.chars().count());
    let letter = |first: u32, count: u32| char::from_u32(first + (n.max(1) - 1) % count);
    let one = match kind {
        1 if (1..=20).contains(&n) => char::from_u32(0x2460 + n - 1),
        2 | 3 if n < 4000 => {
            let mut left = n;
            const ROMAN: [(u32, &str); 13] = [
                (1000, "M"), (900, "CM"), (500, "D"), (400, "CD"), (100, "C"), (90, "XC"), (50, "L"),
                (40, "XL"), (10, "X"), (9, "IX"), (5, "V"), (4, "IV"), (1, "I"),
            ];
            for (value, s) in ROMAN {
                while left >= value {
                    left -= value;
                    for c in s.chars() {
                        put(if kind == 3 { c.to_ascii_lowercase() } else { c })?;
                    }
                }
            }
            return Some(());
        }
        4 => letter('A' as u32, 26),
        5 => letter('a' as u32, 26),
        6 => letter(0x24b6, 26),
        7 => letter(0x24d0, 26),
        8 => nth("가나다라마바사아자차카타파하"),
        9 => letter(0x326e, 14),
        10 => nth("ㄱㄴㄷㄹㅁㅂㅅㅇㅈㅊㅋㅌㅍㅎ"),
        11 => letter(0x3260, 14),
        12..=14 if (1..100).contains(&n) => {
            let digits = if kind == 12 { "일이삼사오육칠팔구십" } else { "一二三四五六七八九十" };
            let digit = |k: u32| digits.chars().nth(k as usize - 1).unwrap_or(' ');
            if n >= 20 {
                put(digit(n / 10))?;
            }
            if n >= 10 {
                put(digit(10))?;
            }
            if n % 10 != 0 {
                put(digit(n % 10))?;
            }
            return Some(());
        }
        _ => None,
    };
    if let Some(c) = one {
        return put(c);
    }
    let mut buf = [0; 10];
    let mut k = buf.len();
    let mut n = n;
    loop {
        k -= 1;
        buf[k] = b'0' + (n % 10) as u8;
        n /= 10;
        if n == 0 {
            break;
        }
    }
    buf[k..].iter().try_for_each(|c| put(*c as char))
}

#[no_mangle]
pub extern "C" fn music_hwp_work() -> usize {
    size_of::<Work>()
}

/// Number of sections of a file. 0: not a readable HWP 5 file, -1: password
/// or rights management, -2: distribution copy, -3: older than HWP 5.
/// # Safety
/// work is aligned, zeroed and has music_hwp_work() bytes.
#[no_mangle]
pub unsafe extern "C" fn music_hwp_open(
    ctx: *mut c_void,
    read: Read,
    size: u32,
    work: *mut Work,
    pump: Pump,
) -> i32 {
    let w = unsafe { &mut *work };
    let file = File { ctx, read, pump };
    if size < 1024 {
        return 0;
    }
    let mut head = [0; 24];
    if file.read(0, &mut head).is_some() && head.starts_with(b"HWP Document File V") {
        return -3;
    }
    if w.mount(&file, size).is_none() {
        return 0;
    }
    match w.locked {
        0 => (),
        n if n & 4 != 0 => return -2,
        _ => return -1,
    }
    // Without the lists only the numbers of paragraphs are missing.
    w.describe(&file);
    w.count.max((w.preview.size > 0) as usize) as i32
}

/// Text of one section, or the preview text if that is damaged (*state 1).
/// *state 2: the section is longer than the memory. Negative: no text.
/// # Safety
/// As music_hwp_open() before. The buffers do not overlap.
#[no_mangle]
pub unsafe extern "C" fn music_hwp_text(
    ctx: *mut c_void,
    read: Read,
    work: *mut Work,
    section: u32,
    records: *mut u8,
    records_cap: usize,
    dst: *mut u8,
    cap: usize,
    state: *mut u32,
    pump: Pump,
) -> i32 {
    if records.is_null() || dst.is_null() || cap < 16 {
        return -1;
    }
    let w = unsafe { &mut *work };
    let file = File { ctx, read, pump };
    let records = unsafe { slice::from_raw_parts_mut(records, records_cap) };
    let mut out = Output::new(unsafe { slice::from_raw_parts_mut(dst, cap - 1) });
    unsafe { *state = 0 };
    let entry = w.sections.get(section as usize).copied().filter(|s| s.size > 0);
    if let Some(entry) = entry {
        let mut sift = Sift::new(records);
        let whole = w.records(&file, entry, &mut sift);
        if file.alive().is_none() {
            return -1;
        }
        let (n, full) = (sift.n, sift.full);
        w.counters = [[0; LEVELS]; LISTS];
        let end = out.buf.len();
        let mut writer = Writer {
            w,
            data: &records[..n],
            out: &mut out,
            table: None,
            flat: false,
            label: [0; 48],
            labels: 0,
            high: 0,
            pump,
            check: 0,
        };
        let done = writer.paragraphs(0, 0, 0);
        if file.alive().is_none() {
            return -1;
        }
        let cut = full || done.is_none() && out.n + 64 >= end;
        if cut || whole.is_none() {
            unsafe { *state = 2 };
        }
        if done.is_none() && !cut {
            // Damaged in the middle: what is there up to the last line
            while out.n > 0 && out.buf[out.n - 1] != b'\n' {
                out.n -= 1;
            }
        }
        while out.n > 0 && out.buf[out.n - 1] == b'\n' {
            out.n -= 1;
        }
        // Nothing in a sound section is an empty one.
        if out.n > 0 || w.preview.size == 0 || whole.is_some() && done.is_some() && n > 0 {
            // Never end inside of a character.
            while out.n > 0 && out.n < end && out.buf[out.n - 1] >= 0xc0 {
                out.n -= 1;
            }
            out.buf[out.n] = 0;
            return out.n as i32;
        }
    }
    if section > 0 || w.preview.size == 0 {
        return -1;
    }
    unsafe { *state = 1 };
    let preview = w.preview;
    let (mut low, mut high) = (None, 0u32);
    let read = w.stream(&file, preview, &mut |b| {
        b.iter().all(|&b| {
            let Some(a) = low.take() else {
                low = Some(b);
                return true;
            };
            let c = u16::from_le_bytes([a, b]) as u32;
            if (0xd800..0xdc00).contains(&c) {
                high = c;
                return true;
            }
            let c = match c {
                0xdc00..=0xdfff if high != 0 => 0x10000 + ((high - 0xd800) << 10) + c - 0xdc00,
                _ => c,
            };
            high = 0;
            match c {
                10 => out.line().is_some(),
                13 => true,
                _ => out.put(sign(c)).is_some(),
            }
        })
    });
    if read.is_none() || out.n == 0 || out.n >= cap - 1 {
        return -1;
    }
    out.buf[out.n] = 0;
    out.n as i32
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::string::String;

    #[test]
    fn numbers() {
        let show = |n, kind| {
            let mut s = String::new();
            numeral(n, kind, &mut |c| {
                s.push(c);
                Some(())
            });
            s
        };
        assert_eq!(show(1987, 2), "MCMLXXXVII");
        assert_eq!((show(4, 3), show(12, 1), show(21, 1)), ("iv".into(), "⑫".into(), "21".into()));
        assert_eq!((show(3, 8), show(15, 8), show(2, 9)), ("다".into(), "가".into(), "㉯".into()));
        assert_eq!((show(10, 12), show(24, 12), show(11, 13)), ("십".into(), "이십사".into(), "十一".into()));
        assert_eq!((show(0, 0), show(65535, 0), show(27, 5)), ("0".into(), "65535".into(), "a".into()));
    }
}
