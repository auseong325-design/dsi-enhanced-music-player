//! PDF files for ARM9: cross-reference tables and streams, object streams,
//! hybrid, updated and linearized files, and a scan for objects when the
//! tables are damaged (ISO 32000-1, 7.5). A page becomes text that fits the
//! screen (pdf_page.rs) or, for a scan, one picture. No actions, scripts,
//! links or external data. Fixed memory from the caller, no allocation.
use crate::reader::Tables;
use core::{ffi::c_void, mem};

#[path = "pdf_font.rs"]
mod font;
#[path = "pdf_lex.rs"]
mod lex;
#[path = "pdf_names.rs"]
mod names;
#[path = "pdf_page.rs"]
mod page;
#[path = "pdf_stream.rs"]
mod stream;
#[path = "pdf_text.rs"]
mod text;
use lex::*;
use stream::*;

pub const OBJECTS: usize = 131072;
const PAGES: usize = 16384;
/// Dictionaries and arrays are read up to this size.
const OBJECT: usize = 65536;
const PACKED: u32 = 1 << 31; // the rest is the number of an object stream
const FREE: u32 = 1;
const SLOTS: usize = 3;
const SLOT: usize = 65536;
const TABLES: usize = 512; // sections of an updated file
const PARTS: usize = 8192; // object streams found by a scan

const DAMAGED: i32 = 0;
const ENCRYPTED: i32 = -1;

/// A value inside of the buffer it was read into. start is the file offset
/// of the stream data, or zero.
#[derive(Clone, Copy)]
pub struct Object {
    at: usize,
    len: usize,
    start: usize,
}
impl Object {
    fn of<'a>(&self, buf: &'a [u8]) -> &'a [u8] {
        &buf[self.at..self.at + self.len]
    }
    fn within(&self, buf: &[u8], part: &[u8]) -> Object {
        Object {
            at: part.as_ptr() as usize - buf.as_ptr() as usize,
            len: part.len(),
            start: 0,
        }
    }
}

struct Index {
    at: [u32; OBJECTS],
    /// Set when a table pointed to something else than the object.
    broken: core::cell::Cell<bool>,
}
struct Slot {
    id: u32,
    used: u32,
    len: u32,
    first: u32,
    data: [u8; SLOT],
}
pub struct Store {
    index: Index,
    clock: u32,
    slots: [Slot; SLOTS],
    aux: Decoder,
    head: [u8; 1024],
}
pub struct Doc {
    store: Store,
    pages: [u32; PAGES],
    count: usize,
    root: usize,
    tree: usize,
    base: usize,
    encrypted: bool,
    rebuilt: bool,
    walked: bool,
    seen: [u32; TABLES],
    parts: [u32; PARTS],
    a: [u8; OBJECT],
    b: [u8; OBJECT],
}
struct Work {
    doc: Doc,
    view: page::View,
}

// Everything is valid as zero bytes: the caller's calloc() creates it, it is
// never a temporary on the 7 KiB ARM9 stack.
const _: () = assert!(mem::align_of::<Work>() <= mem::align_of::<u64>());
const _: () = assert!(!mem::needs_drop::<Work>());

#[no_mangle]
pub extern "C" fn music_pdf_work() -> usize {
    mem::size_of::<Work>()
}

fn header(t: &mut Tokens) -> Option<usize> {
    let id = number(t.next()?)?;
    number(t.next()?)?;
    // "obj" and the value may be glued: "4 0 obj<<", "4 0 obj5".
    let word = {
        t.skip();
        t.0.strip_prefix(b"obj")?
    };
    t.0 = word;
    Some(id)
}

impl Index {
    fn set(&mut self, id: usize, value: u32) {
        if id != 0 && id < OBJECTS && self.at[id] == 0 {
            self.at[id] = value;
        }
    }
    // Small objects need a short read only. A dictionary beyond the buffer
    // is returned as far as it goes: get() still finds its first entries.
    fn direct(&self, f: &File, id: usize, buf: &mut [u8]) -> Option<Object> {
        let pos = *self.at.get(id)?;
        if pos <= FREE || pos & PACKED != 0 {
            return None;
        }
        let pos = pos as usize;
        let mut size = buf.len().min(1024);
        loop {
            let have = f.bytes(pos, &mut buf[..size])?.len();
            let mut t = Tokens(&buf[..have]);
            if header(&mut t) != Some(id) {
                self.broken.set(true);
                return None;
            }
            t.skip();
            let at = have - t.0.len();
            let value = t.value().map(|v| v.len());
            let last = have < size || size == buf.len();
            // The keyword and line end behind a dictionary belong to it.
            if !last && (value.is_none() || t.0.len() < 16) {
                size = (size * 4).min(buf.len());
                continue;
            }
            let mut start = 0;
            if value.is_some() && t.next() == Some(b"stream") {
                let line = t.0.strip_prefix(b" ").unwrap_or(t.0);
                let line = line.strip_prefix(b"\r").unwrap_or(line);
                let line = line.strip_prefix(b"\n").unwrap_or(line);
                start = pos + have - line.len();
            }
            let len = value.unwrap_or(have - at);
            return Some(Object { at, len, start });
        }
    }
}

type Look<'a> = dyn FnMut(usize, &mut [u8]) -> Option<usize> + 'a;

// A short value, through its reference if there is one.
fn short<'a>(value: Option<&'a [u8]>, buf: &'a mut [u8], look: &mut Look) -> Option<&'a [u8]> {
    match value.and_then(reference) {
        Some(id) => {
            let n = look(id, buf)?;
            Some(&buf[..n])
        }
        None => value,
    }
}

/// Position, size and filters of a stream.
fn spec(f: &File, dict: &[u8], start: usize, look: &mut Look) -> Option<Spec> {
    if start == 0 || start >= f.len || get(dict, b"/F").is_some() {
        return None;
    }
    let rest = f.len - start;
    let mut small = [0u8; 40];
    let len = short(get(dict, b"/Length"), &mut small, look)
        .and_then(number)
        .filter(|&n| n <= rest);
    let mut s = Spec {
        at: start as u32,
        len: len.unwrap_or(rest) as u32,
        ..Spec::RAW
    };
    let mut names = [0u8; 96];
    let mut dicts = [0u8; 160];
    filters(
        short(get(dict, b"/Filter"), &mut names, look),
        short(
            get(dict, b"/DecodeParms").or_else(|| get(dict, b"/DP")),
            &mut dicts,
            look,
        ),
        &mut s,
        look,
    )?;
    if len.is_none() && s.pack != Pack::Flate {
        s.len = stream_end(f, start) as u32;
    }
    Some(s)
}
fn filters(
    filter: Option<&[u8]>,
    params: Option<&[u8]>,
    spec: &mut Spec,
    look: &mut Look,
) -> Option<()> {
    let mut names = Tokens(filter.unwrap_or(b""));
    let mut dicts = Tokens(params.unwrap_or(b""));
    let list = filter.is_some_and(|v| v.starts_with(b"["));
    if list {
        names.next();
    }
    if params.is_some_and(|v| v.starts_with(b"[")) {
        dicts.next();
    }
    while let Some(name) = names.next() {
        if name == b"]" {
            break;
        }
        // An image filter is the last one.
        if spec.image != Image::None {
            return None;
        }
        let mut other = [0u8; 96];
        let dict = short(dicts.value(), &mut other, look).unwrap_or(b"");
        match name {
            b"/ASCII85Decode" | b"/A85" | b"/ASCIIHexDecode" | b"/AHx" => {
                if spec.armour != Armour::None || spec.pack != Pack::None {
                    return None;
                }
                spec.armour = if matches!(name, b"/ASCII85Decode" | b"/A85") {
                    Armour::Ascii85
                } else {
                    Armour::Hex
                };
            }
            b"/FlateDecode" | b"/Fl" | b"/LZWDecode" | b"/LZW" | b"/RunLengthDecode" | b"/RL" => {
                if spec.pack != Pack::None {
                    return None;
                }
                spec.pack = match name {
                    b"/FlateDecode" | b"/Fl" => Pack::Flate,
                    b"/LZWDecode" | b"/LZW" => Pack::Lzw,
                    _ => Pack::Runs,
                };
                let value = |key: &[u8], normal: usize| count(dict, key).unwrap_or(normal);
                spec.predictor = value(b"/Predictor", 1).min(255) as u8;
                spec.colors = value(b"/Colors", 1).clamp(1, 32) as u8;
                spec.bits = value(b"/BitsPerComponent", 8).clamp(1, 16) as u8;
                spec.columns = value(b"/Columns", 1).min(1 << 24) as u32;
                spec.early = value(b"/EarlyChange", 1) != 0;
            }
            b"/DCTDecode" | b"/DCT" => spec.image = Image::Jpeg,
            b"/CCITTFaxDecode" | b"/CCF" => spec.image = Image::Fax,
            b"/Crypt" => return None,
            _ => spec.image = Image::Other,
        }
        if !list {
            break;
        }
    }
    Some(())
}
fn seek(data: &[u8], word: &[u8]) -> Option<usize> {
    data.windows(word.len()).position(|w| w == word)
}
fn stream_end(f: &File, start: usize) -> usize {
    let mut buf = [0u8; 256];
    let mut at = start;
    let mut turns = 0;
    while let Some(data) = f.bytes(at, &mut buf) {
        if let Some(n) = seek(data, b"endstream") {
            return at + n - start;
        }
        if data.len() < 256 {
            break;
        }
        at += data.len() - 8;
        turns += 1;
        if turns % 64 == 0 {
            f.pump();
        }
    }
    f.len - start
}

impl Store {
    /// Reads an object into buf and returns its value.
    fn fetch(&mut self, f: &File, id: usize, buf: &mut [u8]) -> Option<Object> {
        let entry = *self.index.at.get(id)?;
        if entry & PACKED == 0 {
            return self.index.direct(f, id, buf);
        }
        let n = self.unpack(f, id, (entry & !PACKED) as usize, buf)?;
        let len = Tokens(&buf[..n]).value().map_or(n, |v| v.len());
        let mut t = Tokens(&buf[..n]);
        t.skip();
        let at = n - t.0.len();
        Some(Object {
            at,
            len: len.min(n - at),
            start: 0,
        })
    }

    // An object stream starts with pairs of object number and offset.
    fn slot(&mut self, f: &File, part: usize) -> Option<usize> {
        self.clock = self.clock.wrapping_add(1);
        let i = match self.slots.iter().position(|s| s.id == part as u32) {
            Some(i) => i,
            None => {
                let i = (0..SLOTS).min_by_key(|&i| self.slots[i].used)?;
                self.slots[i].id = 0;
                let (spec, first) = self.part(f, part)?;
                if !self.aux.open(&spec) {
                    return None;
                }
                let s = &mut self.slots[i];
                s.len = self.aux.read(f, None, &mut s.data) as u32;
                s.first = first.min(s.len);
                s.id = part as u32;
                i
            }
        };
        self.slots[i].used = self.clock;
        Some(i)
    }
    fn part(&mut self, f: &File, id: usize) -> Option<(Spec, u32)> {
        let o = self.index.direct(f, id, &mut self.head)?;
        let dict = o.of(&self.head);
        if !same(get(dict, b"/Type")?, b"/ObjStm") {
            return None;
        }
        let first = count(dict, b"/First")?;
        let index = &self.index;
        // Its Length is never inside of another object stream.
        let mut look = |id: usize, buf: &mut [u8]| index.short(f, id, buf);
        Some((spec(f, dict, o.start, &mut look)?, first as u32))
    }
    fn unpack(&mut self, f: &File, id: usize, part: usize, buf: &mut [u8]) -> Option<usize> {
        let slot = self.slot(f, part)?;
        let s = &self.slots[slot];
        let data = &s.data[..s.len as usize];
        let first = s.first as usize;
        let mut t = Tokens(&data[..first]);
        let (mut from, mut to) = (None, usize::MAX);
        while let (Some(n), Some(at)) = (t.next().and_then(number), t.next().and_then(number)) {
            if from.is_some() {
                to = at;
                break;
            }
            if n == id {
                from = Some(at);
            }
        }
        let from = from?;
        let want = to.saturating_sub(from).min(buf.len());
        let at = first.checked_add(from)?;
        if at + want <= data.len() || data.len() < SLOT {
            let body = data.get(at..data.len().min(at.saturating_add(want)))?;
            buf[..body.len()].copy_from_slice(body);
            return Some(body.len());
        }
        // Behind the cached part of a large stream.
        let (spec, _) = self.part(f, part)?;
        if !self.aux.open(&spec) || !self.aux.skip(f, at) {
            return None;
        }
        Some(self.aux.read(f, None, &mut buf[..want]))
    }

    /// Follows keys through dictionaries and references. Returns the object
    /// that holds the last value, and the value.
    fn find(
        &mut self,
        f: &File,
        id: usize,
        keys: &[&[u8]],
        buf: &mut [u8],
    ) -> Option<(usize, Object)> {
        let mut id = id;
        let mut o = self.fetch(f, id, buf)?;
        let mut hops = 0;
        let mut keys = keys.iter();
        loop {
            while let Some(next) = reference(o.of(buf)) {
                hops += 1;
                if hops > 32 {
                    return None;
                }
                id = next;
                o = self.fetch(f, id, buf)?;
            }
            let Some(key) = keys.next() else {
                return Some((id, o));
            };
            o = o.within(buf, get(o.of(buf), key)?);
        }
    }
    /// The same for a value that was read already: it may be a reference.
    fn open(&mut self, f: &File, value: &[u8], buf: &mut [u8]) -> Option<(usize, Object)> {
        if let Some(id) = reference(value) {
            return self.find(f, id, &[], buf);
        }
        let len = value.len().min(buf.len());
        buf[..len].copy_from_slice(&value[..len]);
        Some((
            0,
            Object {
                at: 0,
                len,
                start: 0,
            },
        ))
    }
    fn spec(&mut self, f: &File, dict: &[u8], start: usize) -> Option<Spec> {
        let mut look = |id: usize, buf: &mut [u8]| {
            let (_, o) = self.find(f, id, &[], buf)?;
            buf.copy_within(o.at..o.at + o.len, 0);
            Some(o.len)
        };
        spec(f, dict, start, &mut look)
    }
}
impl Index {
    fn short(&self, f: &File, id: usize, buf: &mut [u8]) -> Option<usize> {
        let o = self.direct(f, id, buf)?;
        buf.copy_within(o.at..o.at + o.len, 0);
        Some(o.len)
    }
}

impl Doc {
    fn open(&mut self, f: &File) -> i32 {
        let Some(head) = f.bytes(0, &mut self.a[..1024]) else {
            return DAMAGED;
        };
        let Some(base) = seek(head, b"%PDF-") else {
            return DAMAGED;
        };
        self.base = base;
        let ok = self.tables(f).is_some() && !self.encrypted && self.start(f).is_some();
        if (!ok || self.store.index.broken.get())
            && !self.encrypted
            && (self.rebuild(f).is_none() || self.start(f).is_none())
        {
            return DAMAGED;
        }
        if self.encrypted {
            return ENCRYPTED;
        }
        self.count as i32
    }

    // The catalog, the root of the page tree and the first page.
    fn start(&mut self, f: &File) -> Option<()> {
        self.pages.fill(0);
        self.walked = false;
        let (id, o) = self
            .store
            .find(f, self.root, &[b"/Pages"], &mut self.a)?;
        let dict = o.of(&self.a);
        get(dict, b"/Kids")?;
        self.tree = id;
        self.count = 0;
        let total = get(dict, b"/Count").map(|v| (reference(v), count(dict, b"/Count")));
        let total = match total {
            Some((Some(id), _)) => {
                let (_, o) = self.store.find(f, id, &[], &mut self.b)?;
                number(o.of(&self.b))
            }
            Some((None, n)) => n,
            None => None,
        };
        self.count = total.unwrap_or(0).min(PAGES);
        self.page(f, 0).map(|_| ())
    }

    /// The object number of a page, found on demand.
    fn page(&mut self, f: &File, n: usize) -> Option<usize> {
        if let Some(id) = self.locate(f, n) {
            return Some(id);
        }
        if self.walked {
            return None;
        }
        self.walk(f)?;
        self.locate(f, n)
    }
    // Counts allow to skip whole branches of the tree.
    fn locate(&mut self, f: &File, n: usize) -> Option<usize> {
        if n >= self.count {
            return None;
        }
        let (mut id, mut base) = match self.pages[n] {
            0 => (self.tree, 0),
            v => (v as usize, n),
        };
        'level: for _ in 0..40 {
            let (here, o) = self.store.find(f, id, &[], &mut self.a)?;
            let dict = o.of(&self.a);
            if get(dict, b"/Kids").is_none() {
                self.pages[n] = here as u32;
                return Some(here);
            }
            let total = count(dict, b"/Count");
            let (_, o) = self.store.find(f, here, &[b"/Kids"], &mut self.a)?;
            let mut kids = Tokens(o.of(&self.a));
            kids.take(b"[")?;
            let list = kids;
            let mut some = 0;
            while kids.value().is_some_and(|v| v != b"]") {
                some += 1;
            }
            kids = list;
            if total == Some(some) {
                // Pages only, or one page per branch.
                for i in base..base + some {
                    let kid = kids.value().and_then(reference)?;
                    if let Some(p @ 0) = self.pages.get_mut(i) {
                        *p = kid as u32;
                    }
                }
                id = *self.pages.get(n)? as usize;
                base = n;
                continue;
            }
            while let Some(kid) = kids.value().and_then(reference) {
                let (_, o) = self.store.find(f, kid, &[], &mut self.b)?;
                let dict = o.of(&self.b);
                let pages = match get(dict, b"/Kids") {
                    Some(_) => count(dict, b"/Count")?,
                    None => 1,
                };
                if n < base.saturating_add(pages) {
                    id = kid;
                    continue 'level;
                }
                base += pages;
            }
            return None;
        }
        None
    }
    // Wrong counts: visit every node once. The end of the page list holds
    // the nodes to do.
    fn walk(&mut self, f: &File) -> Option<()> {
        self.walked = true;
        self.pages.fill(0);
        self.b[..OBJECTS / 8].fill(0);
        let mut found = 0;
        let mut todo = PAGES - 1;
        self.pages[todo] = self.tree as u32;
        while todo < PAGES {
            let id = self.pages[todo] as usize;
            self.pages[todo] = 0;
            todo += 1;
            f.pump();
            if self.b[id / 8] & 1 << (id % 8) != 0 {
                return None;
            }
            self.b[id / 8] |= 1 << (id % 8);
            let Some((here, o)) = self.store.find(f, id, &[], &mut self.a) else {
                continue;
            };
            if get(o.of(&self.a), b"/Kids").is_none() {
                self.pages[found] = here as u32;
                found += 1;
                continue;
            }
            let Some((_, o)) = self.store.find(f, here, &[b"/Kids"], &mut self.a) else {
                continue;
            };
            let mut kids = Tokens(o.of(&self.a));
            kids.take(b"[")?;
            let from = todo;
            while let Some(kid) = kids.value().and_then(reference) {
                if todo <= found + 1 {
                    return None;
                }
                todo -= 1;
                self.pages[todo] = kid as u32;
            }
            self.pages[todo..from].reverse();
        }
        self.count = found;
        (found > 0).then_some(())
    }

    // Cross-reference sections, the newest first: a later one does not
    // change an entry.
    fn tables(&mut self, f: &File) -> Option<()> {
        let tail = f.bytes(f.len.saturating_sub(2048), &mut self.a[..2048])?;
        let at = tail.windows(9).rposition(|p| p == b"startxref")?;
        let mut pos = number(Tokens(&tail[at + 9..]).next()?)?;
        for i in 0..TABLES {
            if self.seen[..i].contains(&(pos as u32)) {
                break;
            }
            self.seen[i] = pos as u32;
            f.pump();
            match self.section(f, pos.checked_add(self.base)?) {
                Some(Some(prev)) if !self.encrypted => pos = prev,
                Some(_) => break,
                None => return None,
            }
        }
        (self.root != 0).then_some(())
    }
    // One section with its trailer. The result is the Prev entry.
    fn section(&mut self, f: &File, at: usize) -> Option<Option<usize>> {
        let bytes = f.bytes(at, &mut self.a[..64])?;
        let mut t = Tokens(bytes);
        t.skip();
        if !t.0.starts_with(b"xref") {
            return self.packed_section(f, at, false);
        }
        let mut pos = at + bytes.len() - t.0.len() + 4;
        loop {
            let bytes = f.bytes(pos, &mut self.a[..64])?;
            let n = bytes.len();
            let mut t = Tokens(bytes);
            t.skip();
            if t.0.starts_with(b"trailer") {
                pos += n - t.0.len() + 7;
                break;
            }
            let first = number(t.next()?)?;
            let count = number(t.next()?)?;
            t.skip();
            let at = pos + n - t.0.len();
            pos = self.rows(f, at, first, count)?;
        }
        let bytes = f.bytes(pos, &mut self.b)?;
        let (prev, hidden) = {
            let v = Tokens(bytes).value().unwrap_or(bytes);
            Self::trailer(v, &mut self.root, &mut self.encrypted);
            (count(v, b"/Prev"), count(v, b"/XRefStm"))
        };
        if let Some(hidden) = hidden {
            // Hybrid file: objects that old readers must not see are free
            // in the table.
            self.packed_section(f, hidden.checked_add(self.base)?, true);
        }
        Some(prev)
    }
    fn trailer(dict: &[u8], root: &mut usize, encrypted: &mut bool) {
        if *root == 0 {
            *root = get(dict, b"/Root").and_then(reference).unwrap_or(0);
        }
        *encrypted |= get(dict, b"/Encrypt").is_some_and(|v| v != b"null");
    }

    // Rows have 20 bytes. Other line ends are read as tokens.
    fn rows(&mut self, f: &File, mut pos: usize, first: usize, count: usize) -> Option<usize> {
        let end = first.checked_add(count).filter(|&n| n < 1 << 24)?;
        let mut id = first;
        while id < end {
            f.pump();
            let want = (end - id).min(OBJECT / 20) * 20;
            let data = f.bytes(pos, &mut self.b[..want])?;
            let size = data.len();
            let mut n = 0;
            let mut row = |offset: usize, used: bool, id: usize| {
                let at = offset + self.base;
                if used && offset > 0 && at < f.len {
                    self.store.index.set(id, at as u32);
                } else if !used {
                    self.store.index.set(id, FREE);
                }
            };
            for line in data.as_chunks::<20>().0 {
                if line[10] != b' ' || line[16] != b' ' || !matches!(line[17], b'n' | b'f') {
                    break;
                }
                row(number(&line[..10])?, line[17] == b'n', id);
                id += 1;
                n += 20;
            }
            if id < end && (n == 0 || size < want) {
                let mut t = Tokens(&data[n..]);
                let from = id;
                while id < end && (t.0.len() > 40 || size < want) {
                    let mut probe = t;
                    let offset = probe.next().and_then(number);
                    let other = probe.next().and_then(number);
                    let kind = probe.next();
                    if !matches!(kind, Some(b"n" | b"f")) || other.is_none() {
                        break;
                    }
                    row(offset?, kind == Some(b"n"), id);
                    t = probe;
                    id += 1;
                }
                n = size - t.0.len();
                if id == from {
                    // Fewer rows than promised.
                    return Some(pos + n);
                }
            }
            pos += n;
        }
        Some(pos)
    }

    fn packed_section(&mut self, f: &File, at: usize, hybrid: bool) -> Option<Option<usize>> {
        let bytes = f.bytes(at, &mut self.a)?;
        let mut t = Tokens(bytes);
        header(&mut t)?;
        let dict = t.value()?;
        if t.next() != Some(b"stream") || !same(get(dict, b"/Type")?, b"/XRef") {
            return None;
        }
        let line = t.0.strip_prefix(b"\r").unwrap_or(t.0);
        let line = line.strip_prefix(b"\n").unwrap_or(line);
        let start = at + bytes.len() - line.len();
        let mut w = Tokens(get(dict, b"/W")?);
        w.take(b"[")?;
        let mut width = [0usize; 3];
        for v in &mut width {
            *v = number(w.next()?).filter(|&n| n <= 8)?;
        }
        let row = width.iter().sum::<usize>();
        // Nothing here can be a reference: there is no table yet.
        let spec = spec(f, dict, start, &mut |_, _| None)?;
        if row == 0 || !self.store.aux.open(&spec) {
            return None;
        }
        Self::trailer(dict, &mut self.root, &mut self.encrypted);
        let prev = count(dict, b"/Prev");
        let mut list = Tokens(get(dict, b"/Index").unwrap_or(b""));
        let given = list.next() == Some(b"[");
        let mut lines = [0u8; 256];
        let batch = lines.len() / row;
        loop {
            let (first, count) = if given {
                match (list.next().and_then(number), list.next().and_then(number)) {
                    (Some(a), Some(b)) => (a, b),
                    _ => break,
                }
            } else {
                (0, count(dict, b"/Size")?)
            };
            let end = first.saturating_add(count);
            let mut id = first;
            while id < end {
                let want = (end - id).min(batch) * row;
                let got = self.store.aux.read(f, None, &mut lines[..want]);
                for line in lines[..got].chunks_exact(row) {
                    let mut at = 0;
                    let mut field = [0usize; 3];
                    for (v, &n) in field.iter_mut().zip(&width) {
                        for &c in &line[at..at + n] {
                            *v = v.wrapping_shl(8) | c as usize;
                        }
                        at += n;
                    }
                    let index = &mut self.store.index;
                    if hybrid && id < OBJECTS && index.at[id] == FREE {
                        index.at[id] = 0;
                    }
                    match if width[0] == 0 { 1 } else { field[0] } {
                        0 => index.set(id, FREE),
                        1 => {
                            let at = field[1].wrapping_add(self.base);
                            if field[1] != 0 && at < f.len {
                                index.set(id, at as u32);
                            }
                        }
                        2 if field[1] != 0 && field[1] < OBJECTS => {
                            index.set(id, PACKED | field[1] as u32)
                        }
                        _ => {}
                    }
                    id += 1;
                }
                if got < want {
                    return Some(prev);
                }
            }
            if !given {
                break;
            }
        }
        Some(prev)
    }

    // Without a usable table: the last "N G obj" of a number is its object.
    fn rebuild(&mut self, f: &File) -> Option<()> {
        if self.rebuilt {
            return None;
        }
        self.rebuilt = true;
        self.store.index.at.fill(0);
        self.store.index.broken.set(false);
        for s in &mut self.store.slots {
            s.id = 0;
        }
        self.root = 0;
        let mut catalog = 0;
        let mut parts = 0;
        let mut pos = 0;
        const LAP: usize = 1024;
        while let Some(data) = f.bytes(pos, &mut self.a) {
            f.pump();
            let size = data.len();
            let last = size < OBJECT;
            let stop = if last { size } else { size - LAP };
            let mut i = 3;
            while i < stop {
                // "obj" ends at i.
                let c = data[i - 1];
                if c == b'r' && data[..i].ends_with(b"trailer") {
                    let v = Tokens(&data[i..]).value().unwrap_or(b"");
                    let mut root = 0;
                    Self::trailer(v, &mut root, &mut self.encrypted);
                    if root != 0 {
                        self.root = root;
                    }
                }
                if c != b'j' || &data[i - 3..i] != b"obj" {
                    i += 1;
                    continue;
                }
                if let Some((id, at)) = front(&data[..i - 3]).filter(|v| v.0 < OBJECTS) {
                    self.store.index.at[id] = (pos + at) as u32;
                    let mut t = Tokens(&data[i..(i + LAP).min(size)]);
                    t.skip();
                    let dict = t.0;
                    match get(dict, b"/Type") {
                        Some(b"/Catalog") => catalog = id,
                        Some(b"/ObjStm") if parts < PARTS => {
                            self.parts[parts] = id as u32;
                            parts += 1;
                        }
                        Some(b"/XRef") => {
                            let mut root = 0;
                            Self::trailer(dict, &mut root, &mut self.encrypted);
                            if root != 0 {
                                self.root = root;
                            }
                        }
                        _ => {}
                    }
                }
                i += 1;
            }
            if last {
                break;
            }
            pos += stop - 32;
        }
        for i in 0..parts {
            f.pump();
            let part = self.parts[i] as usize;
            let Some(slot) = self.store.slot(f, part) else {
                continue;
            };
            let s = &self.store.slots[slot];
            let index = &mut self.store.index;
            let data = &s.data[..s.len as usize];
            let mut t = Tokens(&data[..s.first as usize]);
            let here = index.at[part];
            while let (Some(id), Some(at)) = (t.next().and_then(number), t.next().and_then(number))
            {
                if id == 0 || id >= OBJECTS || id == part {
                    continue;
                }
                let old = match index.at[id] {
                    v if v & PACKED != 0 => index.at[(v & !PACKED) as usize],
                    v => v,
                };
                if old & PACKED == 0 && old <= here {
                    index.at[id] = PACKED | part as u32;
                }
                let body = data.get((s.first as usize).saturating_add(at)..);
                if body.and_then(|v| get(v, b"/Type")) == Some(b"/Catalog") {
                    catalog = id;
                }
            }
        }
        if self.root == 0 || self.store.index.at.get(self.root).is_none_or(|&v| v == 0) {
            self.root = catalog;
        }
        (self.root != 0).then_some(())
    }
}

// Object number in front of "obj", and where it starts.
fn front(data: &[u8]) -> Option<(usize, usize)> {
    let mut n = data.len();
    let mut value = 0;
    for _ in 0..2 {
        let end = data[..n].iter().rposition(|&c| !blank(c))? + 1;
        let from = data[..end]
            .iter()
            .rposition(|c| !c.is_ascii_digit())
            .map_or(0, |v| v + 1);
        value = number(&data[from..end])?;
        // The generation needs a blank before it, "obj" does not.
        n = from;
    }
    (value != 0).then_some((value, n))
}

#[repr(C)]
pub struct Page {
    offset: u32,
    bytes: u32,
    width: u32,
    height: u32,
    text: *const u8,
}

/// # Safety
/// work is an exclusive, aligned music_pdf_work()-byte zeroed allocation on
/// the first call (-1), retained until close. The read callback writes only
/// the requested bytes. Any text pointer is valid until the next call.
/// The result of the first call is the number of pages, 0 for a damaged and
/// -1 for an encrypted file.
#[no_mangle]
pub unsafe extern "C" fn music_pdf(
    ctx: *mut c_void,
    read: Read,
    len: u32,
    work: *mut c_void,
    page: i32,
    out: *mut Page,
    pump: Pump,
    tables: *const Tables,
) -> i32 {
    if ctx.is_null() || work.is_null() || tables.is_null() || len > i32::MAX as u32 {
        return 0;
    }
    let f = File {
        ctx,
        len: len as usize,
        read,
        pump,
    };
    let work = unsafe { &mut *work.cast::<Work>() };
    work.view.tables = unsafe { *tables };
    if page < 0 {
        return work.doc.open(&f);
    }
    if out.is_null() {
        return 0;
    }
    let mut parsed = work.view.page(&mut work.doc, &f, page as usize);
    if parsed.is_none() && work.doc.store.index.broken.get() && work.doc.rebuild(&f).is_some() {
        parsed = work
            .doc
            .start(&f)
            .and_then(|_| work.view.page(&mut work.doc, &f, page as usize));
    }
    let Some(parsed) = parsed else {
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
    use std::{ffi::c_void, panic, sync::Mutex, time::Instant};

    unsafe extern "C" fn from_memory(ctx: *mut c_void, at: u32, dst: *mut u8, n: usize) -> bool {
        let data = unsafe { &*ctx.cast::<Vec<u8>>() };
        match data.get(at as usize..at as usize + n) {
            Some(v) => {
                unsafe { core::ptr::copy_nonoverlapping(v.as_ptr(), dst, n) };
                true
            }
            None => false,
        }
    }
    struct Book {
        data: Vec<u8>,
        work: Box<Work>,
        tables: Tables,
    }
    impl Book {
        fn new(data: Vec<u8>) -> (Book, i32) {
            let mut v = Book {
                data,
                work: unsafe { Box::new_zeroed().assume_init() },
                tables: unsafe { mem::zeroed() },
            };
            let n = v.call(-1, core::ptr::null_mut());
            (v, n)
        }
        fn call(&mut self, page: i32, out: *mut Page) -> i32 {
            unsafe {
                music_pdf(
                    (&raw mut self.data).cast(),
                    from_memory,
                    self.data.len() as u32,
                    (&raw mut *self.work).cast(),
                    page,
                    out,
                    None,
                    &self.tables,
                )
            }
        }
        fn text(&mut self, page: i32) -> Option<String> {
            let mut out: Page = unsafe { mem::zeroed() };
            if self.call(page, &mut out) != 1 {
                return None;
            }
            if out.bytes == 0 {
                return None;
            }
            if out.text.is_null() {
                assert!(out.offset as usize + out.bytes as usize <= self.data.len());
                return Some(format!("[{}x{}]", out.width, out.height));
            }
            let text = unsafe { core::slice::from_raw_parts(out.text, out.bytes as usize) };
            Some(std::str::from_utf8(text).unwrap().to_string())
        }
    }

    /// PDF_FILE=file PDF_PAGE=n: details of one page.
    #[test]
    #[ignore]
    fn one() {
        let (mut v, n) = Book::new(std::fs::read(std::env::var("PDF_FILE").unwrap()).unwrap());
        let i = std::env::var("PDF_PAGE").map_or(0, |v| v.parse().unwrap());
        let text = v.text(i);
        println!("pages {n} known {:?}", v.work.view.counts());
        println!("{}", text.unwrap_or("nothing".into()));
    }

    /// PDF_SAMPLES=folder: every file may fail, none may panic or hang.
    #[test]
    #[ignore]
    fn samples() {
        let folder = std::env::var("PDF_SAMPLES").unwrap();
        let mut list: Vec<_> = std::fs::read_dir(folder)
            .unwrap()
            .map(|v| v.unwrap().path())
            .collect();
        list.sort();
        let list = Mutex::new(list);
        let lines = Mutex::new(Vec::new());
        std::thread::scope(|s| {
            for _ in 0..6 {
                s.spawn(|| loop {
                    let Some(path) = list.lock().unwrap().pop() else {
                        break;
                    };
                    let name = path.file_name().unwrap().to_string_lossy().into_owned();
                    let start = Instant::now();
                    let line = panic::catch_unwind(|| {
                        let (mut v, n) = Book::new(std::fs::read(&path).unwrap());
                        let (mut text, mut scans, mut none) = (0, 0, 0);
                        for i in 0..n.min(40) {
                            match v.text(i) {
                                Some(s) if s.starts_with('[') && s.ends_with(']') => scans += 1,
                                Some(s) => text += s.len(),
                                None => none += 1,
                            }
                        }
                        format!("pages {n} text {text} scans {scans} none {none}")
                    })
                    .unwrap_or("PANIC".into());
                    lines
                        .lock()
                        .unwrap()
                        .push(format!("{name}: {line} {} ms", start.elapsed().as_millis()));
                });
            }
        });
        let mut lines = lines.into_inner().unwrap();
        lines.sort();
        for v in &lines {
            println!("{v}");
        }
        assert!(!lines.iter().any(|v| v.contains("PANIC")));
    }
}
