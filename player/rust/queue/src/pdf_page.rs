//! Runs the content of a page: text goes to pdf_text.rs, the largest
//! picture is kept for pages without text (ISO 32000-1, 8 and 9). Drawing
//! operators are skipped. Forms use a list of levels, not recursion.
use super::{font::Fonts, lex::*, stream::*, text::*, Doc, Page};
use crate::reader::Tables;

const CONTENT: usize = 65536;
const FORMS: usize = 256 * 1024;
const LEVELS: usize = 12;
const STATES: usize = 64;
const PARTS: usize = 1024;
const NAMES: usize = 32;
/// Content of one page, unpacked. Drawings of maps have some megabytes.
const LIMIT: usize = 24 << 20;

#[derive(Clone, Copy)]
struct State {
    ctm: Matrix,
    size: Fx,
    chars: Fx,
    words: Fx,
    wide: Fx,
    lead: Fx,
    rise: Fx,
    font: u16, // one more than its number, 0 for none
}
#[derive(Clone, Copy)]
struct Level {
    /// Object that has the /Resources.
    owner: u32,
    at: u32,
    to: u32,
    states: u16,
}
#[derive(Clone, Copy)]
struct Named {
    hash: u32,
    owner: u32,
    font: u16,
}
#[derive(Clone, Copy)]
struct Picture {
    id: u32,
    area: u64,
}
struct Pen {
    now: State,
    states: [State; STATES],
    depth: usize,
    line: Matrix,
    here: Matrix,
    names: [Named; NAMES],
    turn: usize,
    epoch: u32,
    /// Text that stands for the glyphs of a marked part.
    actual: [u16; 48],
    actual_len: usize,
    marks: u32,
    actual_mark: u32,
}
pub struct View {
    main: Decoder,
    feed: Feed<CONTENT>,
    forms: [u8; FORMS],
    levels: [Level; LEVELS],
    parts: [u32; PARTS],
    pen: Pen,
    fonts: Fonts,
    text: Text,
    drawn: bool,
    pub tables: Tables,
}

fn hash(s: &[u8]) -> u32 {
    s.iter()
        .fold(0x811c9dc5, |h, &c| (h ^ c as u32).wrapping_mul(0x01000193))
}
fn unit(v: Fx) -> i32 {
    // 1/64 point
    (v >> 10).clamp(-(1 << 28), 1 << 28) as i32
}

type Ops<'a> = [&'a [u8]; 8];
fn real(v: &[u8]) -> Fx {
    fixed(v).unwrap_or(0)
}
fn matrix(ops: &Ops, n: usize) -> Option<Matrix> {
    if n < 6 {
        return None;
    }
    let v = |i| real(ops[i]);
    Some(Matrix {
        a: v(0),
        b: v(1),
        c: v(2),
        d: v(3),
        e: keep(v(4)),
        f: keep(v(5)),
    })
}

impl Pen {
    fn start(&mut self) {
        self.now = State {
            ctm: Matrix::UNIT,
            size: ONE,
            chars: 0,
            words: 0,
            wide: ONE,
            lead: 0,
            rise: 0,
            font: 0,
        };
        self.depth = 0;
        self.line = Matrix::UNIT;
        self.here = Matrix::UNIT;
        self.names = [Named {
            hash: 0,
            owner: 0,
            font: 0,
        }; NAMES];
        self.actual_mark = 0;
        self.marks = 0;
    }
    fn save(&mut self) {
        if self.depth < STATES {
            self.states[self.depth] = self.now;
        }
        self.depth += 1;
    }
    fn restore(&mut self, floor: usize) {
        if self.depth > floor {
            self.depth -= 1;
            if self.depth < STATES {
                self.now = self.states[self.depth];
            }
        }
    }
    fn next_line(&mut self, x: Fx, y: Fx) {
        self.line = self.line.shift(x, y);
        self.here = self.line;
    }

    fn select(&mut self, doc: &mut Doc, f: &File, fonts: &mut Fonts, owner: u32, name: &[u8]) {
        if self.epoch != fonts.epoch {
            self.epoch = fonts.epoch;
            for v in &mut self.names {
                v.font = 0;
            }
        }
        let key = hash(name);
        if let Some(v) = self
            .names
            .iter()
            .find(|v| v.font != 0 && v.hash == key && v.owner == owner)
        {
            self.now.font = v.font;
            return;
        }
        self.now.font = 0;
        let found = doc.store.find(
            f,
            owner as usize,
            &[b"/Resources", b"/Font", name],
            &mut doc.a,
        );
        let Some((id, o)) = found else {
            return;
        };
        let place = (id as u64) << 32 | o.at as u64;
        let font = 1 + fonts.load(&mut doc.store, f, o.of(&doc.a), place, &mut doc.b) as u16;
        if self.epoch != fonts.epoch {
            // The font of an outer state is loaded again by its next Tf.
            self.epoch = fonts.epoch;
            for v in &mut self.names {
                v.font = 0;
            }
            for v in &mut self.states {
                v.font = 0;
            }
        }
        self.now.font = font;
        self.names[self.turn % NAMES] = Named {
            hash: key,
            owner,
            font,
        };
        self.turn = self.turn.wrapping_add(1);
    }

    // One string or the array of TJ.
    fn show(&mut self, value: &[u8], fonts: &Fonts, tables: &Tables, text: &mut Text) {
        let s = self.now;
        if s.font == 0 {
            return;
        }
        let i = s.font as usize - 1;
        let font = fonts.font(i);
        let m = self.here.then(&s.ctm);
        // Writing direction on the page, the main axis only.
        let (mut x, mut y) = if font.vertical {
            (-m.c, -m.d)
        } else {
            (m.a, m.b)
        };
        if s.size < 0 {
            (x, y) = (-x, -y);
        }
        let slant = x.abs() * 4 > y.abs() && y.abs() * 4 > x.abs();
        let dir = if x.abs() >= y.abs() {
            if x >= 0 {
                0
            } else {
                2
            }
        } else if y > 0 {
            1
        } else {
            3
        };
        let turn = |x: Fx, y: Fx| {
            let (x, y) = (unit(x), unit(y));
            match dir {
                0 => (x, y),
                1 => (y, -x),
                2 => (-x, -y),
                _ => (-y, x),
            }
        };
        let em = s.size.abs();
        let size = unit(mul(em, length(m.c, m.d)).max(1));
        let wide = if font.vertical { ONE } else { s.wide };
        let mut pen: Fx = 0;
        let at = |pen: Fx| {
            let (x, y) = if font.vertical {
                m.at(0, pen)
            } else {
                m.at(pen, s.rise)
            };
            turn(x, y)
        };
        let mut placed = false;
        let mut list = Tokens(value);
        let array = value.starts_with(b"[");
        if array {
            list.next();
        }
        while let Some(v) = list.next() {
            if v.starts_with(b"(") || v.starts_with(b"<") {
                let mut codes = bytes(v);
                while let Some((c, width, space)) = fonts.next(i, &mut codes, tables) {
                    let pair = (c & 0xffff, c >> 16);
                    let (one, two) = if pair.1 < 0x20 { (c, 0) } else { pair };
                    if slant || self.actual_mark != 0 && self.actual_len == 0 {
                        // Watermarks, or replaced glyphs behind the first.
                    } else if one == 32 || one == 0xa0 {
                        text.blank();
                    } else if one == 0 {
                        text.unknown += 1;
                    } else {
                        if !placed {
                            let (u, v) = at(pen);
                            text.place(&Spot {
                                u,
                                v,
                                size,
                                dir,
                                bold: font.bold,
                                fixed: font.fixed,
                            });
                            placed = true;
                        }
                        if self.actual_mark != 0 {
                            for c in char::decode_utf16(
                                self.actual[..self.actual_len].iter().copied(),
                            )
                            .flatten()
                            {
                                text.glyph(c as u32);
                            }
                            self.actual_len = 0;
                        } else {
                            text.glyph(one);
                            if two != 0 {
                                text.glyph(two);
                            }
                        }
                    }
                    let mut step = mul(width, em) + s.chars + if space { s.words } else { 0 };
                    step = mul(step, wide);
                    pen = keep(if font.vertical { pen - mul(em, ONE) } else { pen + step });
                    if placed && one != 32 {
                        text.advance(at(pen - if font.vertical { 0 } else { mul(s.chars, wide) }).0);
                    }
                }
            } else if let Some(v) = fixed(v) {
                // Thousandths of the type size
                let v = -v / 1000;
                // The width scale stretches lines, not columns.
                let step = if font.vertical { mul(v, em) } else { mul(mul(v, em), wide) };
                pen = keep(pen + step);
                if v * 100 > 17 * ONE {
                    text.blank();
                    if v * 4 > 5 * ONE {
                        placed = false;
                    }
                } else if v * 10 < -3 * ONE {
                    text.back();
                }
            } else if !array {
                break;
            }
            if !array {
                break;
            }
        }
        if s.size < 0 {
            pen = -pen;
        }
        self.here = if font.vertical {
            self.here.shift(0, pen)
        } else {
            self.here.shift(pen, 0)
        };
    }

    // BDC with /ActualText
    fn mark(&mut self, props: &[u8]) {
        self.marks += 1;
        if self.actual_mark != 0 {
            return;
        }
        let Some(v) = get(props, b"/ActualText") else {
            return;
        };
        let mut b = bytes(v);
        let mut n = 0;
        let (a, z) = (b.next(), b.next());
        if (a, z) == (Some(0xfe), Some(0xff)) {
            while let (Some(hi), Some(lo)) = (b.next(), b.next()) {
                if n == self.actual.len() {
                    return;
                }
                self.actual[n] = (hi as u16) << 8 | lo as u16;
                n += 1;
            }
        } else {
            for c in a.into_iter().chain(z).chain(b) {
                if n == self.actual.len() || c >= 127 {
                    return;
                }
                self.actual[n] = c as u16;
                n += 1;
            }
        }
        self.actual_len = n;
        self.actual_mark = self.marks;
    }
    fn unmark(&mut self) {
        if self.actual_mark == self.marks {
            self.actual_mark = 0;
        }
        self.marks = self.marks.saturating_sub(1);
    }
}

// The end of inline image data: EI between blanks, followed by text.
fn inline_end(data: &[u8]) -> Option<usize> {
    let mut at = 0;
    loop {
        let n = data[at..].windows(3).position(|w| blank(w[0]) && &w[1..] == b"EI")? + at + 3;
        let rest = &data[n..];
        if rest.first().is_none_or(|&c| blank(c))
            && rest
                .iter()
                .take(12)
                .all(|&c| (32..127).contains(&c) || blank(c) && c != 0)
        {
            return Some(n);
        }
        at = n;
    }
}

impl View {
    #[cfg(test)]
    pub fn counts(&self) -> (usize, usize) {
        (self.text.known, self.text.unknown)
    }
    pub fn page(&mut self, doc: &mut Doc, f: &File, n: usize) -> Option<Page> {
        let id = doc.page(f, n)?;
        self.text.start();
        self.pen.start();
        // Resources are inherited.
        let mut owner = id;
        for _ in 0..32 {
            let (_, o) = doc.store.find(f, owner, &[], &mut doc.a)?;
            let dict = o.of(&doc.a);
            if get(dict, b"/Resources").is_some() {
                break;
            }
            match get(dict, b"/Parent").and_then(reference) {
                Some(up) => owner = up,
                None => break,
            }
        }
        let mut parts = 0;
        if let Some((from, o)) = doc.store.find(f, id, &[b"/Contents"], &mut doc.a) {
            let v = o.of(&doc.a);
            if v.starts_with(b"[") {
                let mut t = Tokens(v);
                t.next();
                while let Some(id) = t.value().and_then(reference).filter(|_| parts < PARTS) {
                    self.parts[parts] = id as u32;
                    parts += 1;
                }
            } else if o.start != 0 {
                self.parts[0] = from as u32;
                parts = 1;
            }
        }
        self.levels[0] = Level {
            owner: owner as u32,
            at: 0,
            to: 0,
            states: 0,
        };
        let picture = self.run(doc, f, parts);
        if self.text.known > 0 && self.text.known * 4 >= self.text.unknown {
            // A scan with a stamp or a page number is still a scan.
            let few = self.text.known < 48;
            if let Some(p) = picture.filter(|p| few && p.area > 1 << 30) {
                if let Some(page) = scan(doc, f, p.id as usize) {
                    return Some(page);
                }
            }
            let text = self.text.finish();
            return Some(Page {
                offset: 0,
                bytes: text.len() as u32,
                width: 0,
                height: 0,
                text: text.as_ptr(),
            });
        }
        if let Some(page) = picture.and_then(|p| scan(doc, f, p.id as usize)) {
            return Some(page);
        }
        // Nothing to read: width tells an empty page (0) from drawings, other
        // pictures and unknown characters (1).
        Some(Page {
            offset: 0,
            bytes: 0,
            width: (picture.is_some() || self.text.unknown > 0 || self.drawn) as u32,
            height: 0,
            text: core::ptr::null(),
        })
    }

    // The largest picture of the page is returned.
    #[inline(never)]
    fn run(&mut self, doc: &mut Doc, f: &File, parts: usize) -> Option<Picture> {
        let mut picture: Option<Picture> = None;
        let mut level = 0;
        let mut part = 0;
        self.drawn = false;
        let mut open = false;
        let mut total = 0;
        let mut turns = 0u32;
        let mut inline = false;
        let mut forms = 0;
        self.feed.start();
        loop {
            turns += 1;
            if turns % 512 == 0 {
                f.pump();
            }
            let here = self.levels[level];
            let main = &mut self.main;
            let list = &self.parts;
            let src: &[u8] = if level == 0 {
                self.feed.fill(|b| {
                    let mut n = 0;
                    while n < b.len() {
                        if open {
                            let got = main.read(f, None, &mut b[n..]);
                            n += got;
                            total += got;
                            if total > LIMIT {
                                return 0;
                            }
                            open = got != 0;
                            if !open && n < b.len() {
                                b[n] = b'\n';
                                n += 1;
                            }
                        } else if part < parts {
                            let id = list[part] as usize;
                            part += 1;
                            let found = doc.store.find(f, id, &[], &mut doc.b);
                            open = found
                                .and_then(|(_, o)| doc.store.spec(f, o.of(&doc.b), o.start))
                                .is_some_and(|s| s.image == Image::None && main.open(&s));
                        } else {
                            break;
                        }
                    }
                    n
                });
                self.feed.left()
            } else {
                &self.forms[here.at as usize..here.to as usize]
            };
            let whole = level != 0 || self.feed.end;

            if inline {
                // Behind the data of an inline image, however large it is.
                let end = inline_end(src);
                let n = end.unwrap_or(if whole { src.len() } else { src.len() - 4 });
                inline = end.is_none() && !whole;
                self.step(level, n);
                continue;
            }

            // Operands and one operator
            let mut t = Tokens(src);
            let mut ops: Ops = [b""; 8];
            let mut n = 0;
            let mut word: &[u8] = b"";
            while let Some(v) = t.operand() {
                if matches!(v[0], b'0'..=b'9' | b'+' | b'-' | b'.' | b'/' | b'(' | b'<' | b'[')
                    || matches!(v, b"true" | b"false" | b"null")
                {
                    if n == ops.len() {
                        ops.rotate_left(1);
                        n -= 1;
                    }
                    ops[n] = v;
                    n += 1;
                } else {
                    word = v;
                    break;
                }
            }
            if word.is_empty() {
                t.skip();
                if whole && t.0.is_empty() {
                    if level == 0 {
                        return picture;
                    }
                    // Back to where the form was used.
                    self.pen.restore_to(here.states as usize);
                    level -= 1;
                    continue;
                }
                // Something that is not closed: go on behind it.
                let skip = src.len() - t.0.len().saturating_sub(1).min(src.len());
                self.step(level, skip.max(1));
                continue;
            }
            let last = if n > 0 { ops[n - 1] } else { b"" };
            let first = real(ops[0]);
            let mut form = None;
            let pen = &mut self.pen;
            match word {
                b"q" => pen.save(),
                b"Q" => pen.restore(here.states as usize),
                b"cm" => {
                    if let Some(m) = matrix(&ops, n) {
                        pen.now.ctm = m.then(&pen.now.ctm);
                    }
                }
                b"BT" => {
                    pen.line = Matrix::UNIT;
                    pen.here = Matrix::UNIT;
                }
                b"Tf" if n >= 2 => {
                    pen.now.size = real(ops[n - 1]).clamp(-(ONE << 12), ONE << 12);
                    pen.select(doc, f, &mut self.fonts, here.owner, ops[n - 2]);
                }
                b"Tc" => pen.now.chars = keep(first),
                b"Tw" => pen.now.words = keep(first),
                b"Tz" => pen.now.wide = (first / 100).clamp(0, ONE << 8),
                b"TL" => pen.now.lead = keep(first),
                b"Ts" => pen.now.rise = keep(first),
                b"Td" => pen.next_line(keep(first), keep(real(ops[1]))),
                b"TD" => {
                    pen.now.lead = keep(-real(ops[1]));
                    pen.next_line(keep(first), keep(real(ops[1])));
                }
                b"Tm" => {
                    if let Some(m) = matrix(&ops, n) {
                        pen.line = m;
                        pen.here = m;
                    }
                }
                b"T*" => pen.next_line(0, -pen.now.lead),
                b"Tj" | b"TJ" => pen.show(last, &self.fonts, &self.tables, &mut self.text),
                b"'" => {
                    pen.next_line(0, -pen.now.lead);
                    pen.show(last, &self.fonts, &self.tables, &mut self.text);
                }
                b"\"" => {
                    pen.now.words = keep(first);
                    pen.now.chars = keep(real(ops[1]));
                    pen.next_line(0, -pen.now.lead);
                    pen.show(last, &self.fonts, &self.tables, &mut self.text);
                }
                b"BMC" => pen.marks += 1,
                b"BDC" => pen.mark(last),
                b"EMC" => pen.unmark(),
                b"gs" if last.starts_with(b"/") => {
                    // [font size] in a graphics state, used by few programs
                    let keys = [b"/Resources".as_slice(), b"/ExtGState", last, b"/Font"];
                    let found = doc.store.find(f, here.owner as usize, &keys, &mut doc.a);
                    if let Some((_, o)) = found {
                        let mut t = Tokens(o.of(&doc.a));
                        t.next();
                        let id = t.value().and_then(reference);
                        let size = t.next().map_or(ONE, real);
                        if let Some((id, o)) =
                            id.and_then(|id| doc.store.find(f, id, &[], &mut doc.a))
                        {
                            let key = (id as u64) << 32 | o.at as u64;
                            let dict = o.of(&doc.a);
                            let i = self.fonts.load(&mut doc.store, f, dict, key, &mut doc.b);
                            pen.now.font = i as u16 + 1;
                            pen.now.size = size.clamp(-(ONE << 12), ONE << 12);
                        }
                    }
                }
                b"Do" if last.starts_with(b"/") => {
                    let keys = [b"/Resources".as_slice(), b"/XObject", last];
                    if let Some((id, o)) =
                        doc.store.find(f, here.owner as usize, &keys, &mut doc.a)
                    {
                        let dict = o.of(&doc.a);
                        match get(dict, b"/Subtype") {
                            Some(b"/Form") => form = Some((id, o)),
                            Some(b"/Image") => {
                                let m = &pen.now.ctm;
                                let (w, h) = (length(m.a, m.b) >> 8, length(m.c, m.d) >> 8);
                                let area = (w * h) as u64;
                                if picture.is_none_or(|p| area > p.area) {
                                    picture = Some(Picture {
                                        id: id as u32,
                                        area,
                                    });
                                }
                            }
                            _ => {}
                        }
                    }
                }
                b"ID" => {
                    inline = true;
                    self.drawn = true;
                }
                b"f" | b"F" | b"f*" | b"B" | b"b" | b"S" | b"s" | b"sh" => self.drawn = true,
                _ => {}
            }
            let used = src.len() - t.0.len();
            self.step(level, used);
            if let Some((id, o)) = form.filter(|_| level + 1 < LEVELS && forms < 2000) {
                forms += 1;
                let at = self.levels[level].to as usize * (level > 0) as usize;
                let dict = o.of(&doc.a);
                let m = get(dict, b"/Matrix").and_then(|v| {
                    let mut t = Tokens(v);
                    t.next();
                    let mut ops: Ops = [b""; 8];
                    for v in &mut ops[..6] {
                        *v = t.next()?;
                    }
                    matrix(&ops, 6)
                });
                let own = get(dict, b"/Resources").is_some();
                let ready = doc
                    .store
                    .spec(f, dict, o.start)
                    .is_some_and(|s| s.image == Image::None && self.main_aux(doc, &s));
                if ready {
                    let n = doc.store.aux.read(f, None, &mut self.forms[at..]);
                    let owner = if own { id as u32 } else { here.owner };
                    level += 1;
                    self.levels[level] = Level {
                        owner,
                        at: at as u32,
                        to: (at + n) as u32,
                        states: 0,
                    };
                    self.pen.save();
                    self.levels[level].states = self.pen.depth as u16;
                    if let Some(m) = m {
                        self.pen.now.ctm = m.then(&self.pen.now.ctm);
                    }
                }
            }
        }
    }
    fn main_aux(&self, doc: &mut Doc, s: &Spec) -> bool {
        doc.store.aux.open(s)
    }
    fn step(&mut self, level: usize, n: usize) {
        if level == 0 {
            self.feed.lo = (self.feed.lo + n).min(self.feed.hi);
        } else {
            let v = &mut self.levels[level];
            v.at = (v.at + n as u32).min(v.to);
        }
    }
}
impl Pen {
    // A form may leave states behind.
    fn restore_to(&mut self, depth: usize) {
        self.depth = depth;
        self.restore(0);
    }
}

// A picture that the JPEG decoder of the C side can show from the file.
fn scan(doc: &mut Doc, f: &File, id: usize) -> Option<Page> {
    let (_, o) = doc.store.find(f, id, &[], &mut doc.a)?;
    let dict = o.of(&doc.a);
    let spec = doc.store.spec(f, dict, o.start)?;
    if spec.image != Image::Jpeg || !spec.plain() {
        return None;
    }
    let w = count(dict, b"/Width").or_else(|| count(dict, b"/W"))?;
    let h = count(dict, b"/Height").or_else(|| count(dict, b"/H"))?;
    let space = get(dict, b"/ColorSpace").unwrap_or(b"/DeviceRGB");
    if holds_cmyk(space)
        || !(1..=4096).contains(&w)
        || !(1..=6144).contains(&h)
        || !(4..=12 * 1024 * 1024).contains(&spec.len)
    {
        return None;
    }
    Some(Page {
        offset: spec.at,
        bytes: spec.len,
        width: w as u32,
        height: h as u32,
        text: core::ptr::null(),
    })
}
fn holds_cmyk(space: &[u8]) -> bool {
    space.starts_with(b"/DeviceCMYK") || space.starts_with(b"/Separation")
}
