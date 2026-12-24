//! Slides (PPTX) and sheets (XLSX) as text. C opens the archive and hands
//! over one part of it at a time, a long sheet perhaps without its end.
use crate::{
    ebook::{entity, Item, Link, Output, Parser, Pump, Tag},
    table::{Table, ITEM},
};
use core::{ffi::c_void, slice, str};

/// Calls back for every character, with the entities replaced.
fn chars(mut data: &[u8], call: &mut dyn FnMut(char) -> Option<()>) -> Option<()> {
    while !data.is_empty() {
        let n = data.iter().position(|c| *c == b'&').unwrap_or(data.len());
        for c in str::from_utf8(&data[..n]).ok()?.chars() {
            call(c)?;
        }
        data = &data[n..];
        if data.is_empty() {
            break;
        }
        let end = data.iter().take(14).position(|c| *c == b';');
        match end.and_then(|n| Some((n, entity(&data[1..n])?))) {
            Some((n, c)) => {
                call(c)?;
                data = &data[n + 1..];
            }
            None => {
                call('&')?;
                data = &data[1..];
            }
        }
    }
    Some(())
}

fn number(s: &[u8]) -> Option<u32> {
    str::from_utf8(s).ok()?.parse().ok()
}

fn yes(v: Option<&[u8]>) -> bool {
    matches!(v, Some(b"1" | b"true" | b"on"))
}

/// The relations of a part (mode 1: id and file) or the slides or sheets in
/// their order (mode 2: id and name).
fn links(data: &[u8], mode: u32, ctx: *mut c_void, call: Link, pump: Pump) -> Option<()> {
    let mut p = Parser::new(data, pump);
    while !p.input.is_empty() {
        let Item::Tag(t) = p.next()? else {
            continue;
        };
        if t.end {
            continue;
        }
        let (id, text) = if mode == 1 && t.is(b"Relationship") {
            if t.attr(b"TargetMode").is_some_and(|m| m.eq_ignore_ascii_case(b"External")) {
                continue;
            }
            (t.attr(b"Id"), t.attr(b"Target"))
        } else if mode == 2 && (t.is(b"sldId") || t.is(b"sheet")) {
            if matches!(t.attr(b"state"), Some(b"hidden" | b"veryHidden")) {
                continue;
            }
            (t.relation(), Some(t.attr(b"name").unwrap_or(b"")))
        } else {
            continue;
        };
        let (Some(id), Some(text)) = (id, text) else {
            continue;
        };
        if id.len() > 255 || text.len() > 1024 {
            continue;
        }
        // A name is cut to what the list of contents can show.
        let mut name = [0; 60];
        let mut out = Output::new(&mut name);
        let text = if mode == 2 {
            chars(text, &mut |c| out.put(c));
            &out.buf[..out.n]
        } else {
            text
        };
        if !unsafe { call(ctx, mode, id.as_ptr(), id.len(), text.as_ptr(), text.len()) } {
            return None;
        }
    }
    Some(())
}

/// # Safety
/// data is readable for n bytes, the callback keeps no pointer.
#[no_mangle]
pub unsafe extern "C" fn music_office_links(
    data: *const u8,
    n: usize,
    mode: u32,
    ctx: *mut c_void,
    call: Link,
    pump: Pump,
) -> bool {
    !data.is_null() && links(unsafe { slice::from_raw_parts(data, n) }, mode, ctx, call, pump).is_some()
}

// Slides

/// Title shapes or the others, in the order of the file
fn shapes(data: &[u8], titles: bool, out: &mut Output<'_>, pump: Pump) -> Option<()> {
    let mut p = Parser::new(data, pump);
    let (mut title, mut list, mut skip) = (false, false, false);
    let (mut level, mut mark, mut fresh, mut text) = (0, None, false, false);
    let mut counts = [0u32; 6];
    let mut table: Option<Table> = None;
    let (mut inside, mut heading, mut cells) = (false, false, 0);
    while !p.input.is_empty() {
        let t = match p.next()? {
            Item::Skip => continue,
            Item::Text(s) => {
                if !text || skip || title != titles {
                    continue;
                }
                if let Some(t) = &mut table {
                    chars(s, &mut |c| t.put(out, c))?;
                    continue;
                }
                if fresh && !s.iter().all(u8::is_ascii_whitespace) {
                    // The mark of a paragraph waits for its text.
                    fresh = false;
                    out.line()?;
                    if title {
                        out.raw(b"# ")?;
                    } else if let Some(c) = mark {
                        out.raw(&[ITEM, b'0' + level as u8])?;
                        if c == '1' {
                            counts[level] += 1;
                            digits(counts[level] as u64, 1, &mut |c| out.put(c))?;
                            out.put('.')?;
                        } else {
                            out.put(c)?;
                        }
                        out.put(' ')?;
                    }
                }
                chars(s, &mut |c| out.put(c))?;
                continue;
            }
            Item::Tag(t) => t,
        };
        let open = !t.end;
        if t.is(b"Fallback") && open && !t.single {
            p.skip(t.name)?;
        } else if t.is(b"sp") {
            (title, list, skip) = (false, false, false);
            counts = [0; 6];
        } else if t.is(b"ph") && open {
            match t.attr(b"type").unwrap_or(b"") {
                b"title" | b"ctrTitle" => title = true,
                b"sldNum" | b"dt" | b"ftr" | b"hdr" => skip = true,
                b"" | b"body" | b"obj" => list = true,
                _ => (),
            }
        } else if t.is(b"p") {
            if open {
                fresh = true;
                level = 0;
                mark = list.then_some('•');
                if let (Some(t), false) = (&mut table, titles) {
                    t.put(out, ' ')?;
                }
            }
        } else if t.is(b"pPr") && open {
            level = t.attr(b"lvl").and_then(number).unwrap_or(0).min(5) as usize;
        } else if t.is(b"buNone") {
            mark = None;
        } else if t.is(b"buChar") {
            // Characters of symbol fonts have no meaning of their own.
            let c = t.attr(b"char").and_then(|s| str::from_utf8(s).ok()?.chars().next());
            mark = Some(c.filter(|c| matches!(*c, '-' | '–' | '→' | '■' | '□' | '◦' | '※' | '*')).unwrap_or('•'));
        } else if t.is(b"buAutoNum") {
            if let Some(n) = t.attr(b"startAt").and_then(number) {
                if counts[level] == 0 {
                    counts[level] = n.saturating_sub(1).min(9999);
                }
            }
            mark = Some('1');
        } else if t.is(b"t") {
            text = open && !t.single;
        } else if t.is(b"br") && open && !titles && title == titles {
            match &mut table {
                Some(t) => t.put(out, ' ')?,
                None if !fresh => out.line()?,
                None => (),
            }
        } else if t.is(b"br") && open && title == titles {
            out.put(' ')?;
        } else if !titles && t.is(b"tbl") {
            if let Some(t) = table.take() {
                t.end(out)?;
            }
            (inside, heading) = (open, false);
        } else if inside && t.is(b"tblPr") && open {
            heading = yes(t.attr(b"firstRow"));
        } else if inside && t.is(b"tr") && open {
            match &mut table {
                Some(t) => t.row(out)?,
                None => table = Some(Table::new(out, heading)?),
            }
            cells = 0;
        } else if inside && t.is(b"tc") && open {
            if let Some(t) = &mut table {
                if cells > 0 {
                    t.cell(out)?;
                }
                cells += 1;
            }
        }
        // Lists count on through deeper entries and start again below others.
        if t.is(b"p") && !open {
            counts[level + 1..].fill(0);
        }
    }
    if let Some(t) = table {
        t.end(out)?;
    }
    Some(())
}

/// Text of a slide: its title first.
/// # Safety
/// Input and output are initialized and do not overlap.
#[no_mangle]
pub unsafe extern "C" fn music_slide_text(
    src: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    pump: Pump,
) -> i32 {
    if src.is_null() || dst.is_null() || cap < 2 {
        return -1;
    }
    let data = unsafe { slice::from_raw_parts(src, n) };
    let mut out = Output::new(unsafe { slice::from_raw_parts_mut(dst, cap - 1) });
    let done = shapes(data, true, &mut out, pump).and_then(|_| shapes(data, false, &mut out, pump));
    if done.is_none() {
        return -1;
    }
    finish(&mut out);
    out.n as i32
}

/// Without empty lines at the end. C puts its zero there.
fn finish(out: &mut Output<'_>) {
    while out.n > 0 && out.buf[out.n - 1] == b'\n' {
        out.n -= 1;
    }
}

// Sheets

const GENERAL: u8 = 0;
const DATE: u8 = 1;
const TIME: u8 = 2;
const MOMENT: u8 = 3;
const ELAPSED: u8 = 4;
const FIXED: u8 = 5;
const PERCENT: u8 = 6;
const COMMA: u8 = 8;

/// What to do with the number of a cell: the kind, COMMA, decimals * 16
fn known(id: u32) -> u8 {
    match id {
        1 => FIXED,
        2 => FIXED | 2 << 4,
        3 | 37 | 38 | 41 | 42 => FIXED | COMMA,
        4 | 39 | 40 | 43 | 44 => FIXED | COMMA | 2 << 4,
        5..=8 => FIXED | COMMA,
        9 => PERCENT,
        10 => PERCENT | 2 << 4,
        14..=17 | 27..=31 | 34..=36 | 50..=58 => DATE,
        18..=21 | 32 | 33 | 45 | 47 => TIME,
        22 => MOMENT,
        46 => ELAPSED,
        _ => GENERAL,
    }
}

fn format(code: &[u8]) -> u8 {
    let (mut date, mut time, mut elapsed, mut percent, mut comma) = (false, false, false, false, false);
    let (mut decimals, mut point, mut zeros) = (0u8, false, false);
    let mut quote = false;
    let mut hide = false; // the next character stands for itself
    let mut bracket = 0; // place in a [bracket], from 1
    let _ = chars(code, &mut |c| {
        if core::mem::take(&mut hide) {
            return Some(());
        }
        if c == '"' {
            quote = !quote;
        } else if quote {
        } else if bracket > 0 {
            elapsed |= bracket == 1 && matches!(c, 'h' | 'H' | 'm' | 's');
            bracket = if c == ']' { 0 } else { bracket + 1 };
        } else {
            match c {
                '\\' | '_' | '*' => hide = true,
                '[' => bracket = 1,
                ';' => return None,
                'y' | 'Y' | 'd' | 'D' => date = true,
                'h' | 'H' | 's' | 'S' => time = true,
                '%' => percent = true,
                ',' if zeros => comma = true,
                '.' => point = true,
                '0' | '#' | '?' => {
                    zeros = true;
                    decimals += (point && decimals < 9) as u8;
                }
                // Powers, fractions, text
                'E' | 'e' | '/' if zeros => {
                    zeros = false;
                    return None;
                }
                '@' => return None,
                _ => (),
            }
        }
        Some(())
    });
    if elapsed {
        ELAPSED
    } else if date && time {
        MOMENT
    } else if date {
        DATE
    } else if time {
        TIME
    } else if percent {
        PERCENT | decimals << 4
    } else if zeros {
        FIXED | (comma as u8) << 3 | decimals << 4
    } else {
        GENERAL
    }
}

fn styles(data: &[u8], out: &mut [u8], pump: Pump) -> Option<usize> {
    let mut own = [(0u16, 0u8); 64];
    let (mut n, mut count, mut inside) = (0, 0, false);
    let mut p = Parser::new(data, pump);
    while !p.input.is_empty() {
        let Item::Tag(t) = p.next()? else {
            continue;
        };
        if t.is(b"cellXfs") {
            inside = !t.end;
        } else if t.end {
        } else if t.is(b"numFmt") && !inside && n < own.len() {
            if let (Some(id), Some(code)) = (t.attr(b"numFmtId").and_then(number), t.attr(b"formatCode")) {
                own[n] = (id.min(65535) as u16, format(code));
                n += 1;
            }
        } else if inside && t.is(b"xf") {
            let id = t.attr(b"numFmtId").and_then(number).unwrap_or(0);
            let kind = own[..n].iter().find(|o| o.0 as u32 == id);
            *out.get_mut(count)? = kind.map_or_else(|| known(id), |o| o.1);
            count += 1;
        }
    }
    Some(count)
}

/// Number formats of the cell styles, one byte for each. Returns how many.
/// # Safety
/// Both buffers are initialized.
#[no_mangle]
pub unsafe extern "C" fn music_sheet_styles(
    src: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    pump: Pump,
) -> usize {
    let (data, out) = unsafe { (slice::from_raw_parts(src, n), slice::from_raw_parts_mut(dst, cap)) };
    styles(data, out, pump).unwrap_or(0)
}

/// Places of the shared strings in their file. Without a buffer they are
/// only counted.
/// # Safety
/// src has n bytes, index is NULL or has room for cap numbers.
#[no_mangle]
pub unsafe extern "C" fn music_sheet_strings(
    src: *const u8,
    n: usize,
    index: *mut u32,
    cap: usize,
    pump: Pump,
) -> usize {
    let data = unsafe { slice::from_raw_parts(src, n) };
    let index = if index.is_null() {
        &mut [][..]
    } else {
        unsafe { slice::from_raw_parts_mut(index, cap) }
    };
    let mut p = Parser::new(data, pump);
    let mut count = 0;
    while !p.input.is_empty() {
        match p.next() {
            Some(Item::Tag(t)) if t.is(b"si") && !t.end => {
                if let Some(slot) = index.get_mut(count) {
                    // An entry without anything in it points at its end.
                    *slot = if t.single { n } else { n - p.input.len() } as u32;
                } else if !index.is_empty() {
                    break;
                }
                count += 1;
            }
            Some(_) => (),
            None => break,
        }
    }
    count
}

#[repr(C)]
pub struct Book {
    strings: *const u8,
    size: usize,
    index: *const u32,
    count: usize,
    styles: *const u8,
    kinds: usize,
    from_1904: bool,
}

struct Shared<'a> {
    strings: &'a [u8],
    index: &'a [u32],
    styles: &'a [u8],
    from_1904: bool,
}

#[derive(Clone, Copy, PartialEq)]
enum Kind {
    Number,
    Shared,
    Text,
    Bool,
}

/// One cell with something in it
#[derive(Clone, Copy)]
struct Cell<'a> {
    row: u32,
    col: u32,
    kind: Kind,
    style: usize,
    value: &'a [u8],
    // Rest of the file behind the start of an inline text
    inline: Option<&'a [u8]>,
}

impl Cell<'_> {
    fn number(&self) -> u32 {
        matches!(self.kind, Kind::Number | Kind::Bool) as u32
    }
}

struct Cells<'a> {
    p: Parser<'a>,
    row: u32,
    col: u32,
    torn: bool,
}

/// "BC23": column 54 and row 22, both from 0
fn place(s: &[u8]) -> Option<(u32, u32)> {
    let n = s.iter().take_while(|c| c.is_ascii_alphabetic()).count();
    if !(1..=3).contains(&n) {
        return None;
    }
    let col = s[..n].iter().fold(0, |v, c| v * 26 + (c & 31) as u32);
    Some((col - 1, number(&s[n..])?.checked_sub(1)?))
}

impl<'a> Cells<'a> {
    fn next(&mut self) -> Option<Cell<'a>> {
        while !self.p.input.is_empty() {
            let Some(item) = self.p.next() else {
                self.torn = true;
                return None;
            };
            let Item::Tag(t) = item else {
                continue;
            };
            if t.is(b"row") && !t.end {
                let r = t.attr(b"r").and_then(number);
                self.row = r.unwrap_or(self.row + 1).clamp(1, 1 << 21);
                self.col = 0;
            } else if t.is(b"sheetData") && t.end {
                self.p.input = &[];
            } else if t.is(b"c") && !t.end {
                let at = t.attr(b"r").and_then(place);
                let col = at.map_or(self.col, |p| p.0);
                self.col = col.saturating_add(1);
                if t.single {
                    continue;
                }
                let cell = self.cell(&t, col);
                if cell.is_some() || self.torn {
                    return cell;
                }
            }
        }
        None
    }
    fn cell(&mut self, t: &Tag<'a>, col: u32) -> Option<Cell<'a>> {
        let mut cell = Cell {
            row: self.row,
            col,
            kind: match t.attr(b"t").unwrap_or(b"") {
                b"s" => Kind::Shared,
                b"" | b"n" => Kind::Number,
                b"b" => Kind::Bool,
                _ => Kind::Text,
            },
            style: t.attr(b"s").and_then(number).map_or(0, |v| v as usize),
            value: b"",
            inline: None,
        };
        let mut value = false;
        loop {
            if self.p.input.is_empty() {
                self.torn = true;
                return None;
            }
            match self.p.next() {
                Some(Item::Tag(t)) => {
                    if t.is(b"v") {
                        value = !t.end && !t.single;
                    } else if t.is(b"is") && !t.end && !t.single {
                        cell.inline = Some(self.p.input);
                    } else if t.is(b"c") && t.end {
                        break;
                    }
                }
                Some(Item::Text(s)) if value => cell.value = s,
                Some(_) => (),
                None => {
                    self.torn = true;
                    return None;
                }
            }
        }
        (cell.inline.is_some() || !cell.value.is_empty()).then_some(cell)
    }
    fn copy(&self) -> Self {
        Self {
            p: Parser::new(self.p.input, self.p.pump),
            row: self.row,
            col: self.col,
            torn: false,
        }
    }
}

/// Text of a shared or an inline string up to its end, without the reading
/// aids for Japanese
fn string(data: &[u8], end: &[u8], put: &mut dyn FnMut(char) -> Option<()>) -> Option<()> {
    let mut p = Parser::new(data, None);
    let mut text = false;
    while !p.input.is_empty() {
        match p.next() {
            Some(Item::Tag(t)) => {
                if t.is(b"rPh") && !t.end && !t.single {
                    p.skip(t.name)?;
                } else if t.is(b"t") {
                    text = !t.end && !t.single;
                } else if t.is(end) && t.end {
                    break;
                }
            }
            Some(Item::Text(s)) if text => chars(s, put)?,
            Some(_) => (),
            None => break,
        }
    }
    Some(())
}

/// Digits of a number, at least as many as wanted
fn digits(mut n: u64, least: usize, put: &mut dyn FnMut(char) -> Option<()>) -> Option<()> {
    let mut buf = [b'0'; 20];
    let mut k = buf.len();
    while n > 0 {
        k -= 1;
        buf[k] = b'0' + (n % 10) as u8;
        n /= 10;
    }
    let k = k.min(buf.len() - least.clamp(1, 20));
    buf[k..].iter().try_for_each(|c| put(*c as char))
}

/// value * 10^-scale
#[derive(Clone, Copy)]
struct Decimal {
    minus: bool,
    value: u64,
    scale: i32,
}

impl Decimal {
    fn new(s: &[u8]) -> Option<Self> {
        let s = s.trim_ascii();
        let minus = s.first() == Some(&b'-');
        let s = &s[minus as usize..];
        let n = s.iter().position(|c| matches!(c, b'e' | b'E')).unwrap_or(s.len());
        let (mut value, mut scale, mut point, mut any) = (0u64, 0i32, false, false);
        for &c in &s[..n] {
            match c {
                b'0'..=b'9' => {
                    any = true;
                    if value < 100_000_000_000_000_000 {
                        value = value * 10 + (c - b'0') as u64;
                        scale += point as i32;
                    } else if !point {
                        scale -= 1;
                    }
                }
                b'.' if !point => point = true,
                _ => return None,
            }
        }
        if n < s.len() {
            let e = s[n + 1..].strip_prefix(b"+").unwrap_or(&s[n + 1..]);
            let e: i32 = str::from_utf8(e).ok()?.parse().ok()?;
            scale = scale.checked_sub(e)?;
        }
        (any && (-400..400).contains(&scale)).then_some(Self { minus, value, scale })
    }
    /// At most so many places behind the point
    fn round(mut self, places: i32) -> Self {
        while self.scale > places {
            // Only the last step rounds.
            self.value = if self.scale == places + 1 { (self.value + 5) / 10 } else { self.value / 10 };
            self.scale -= 1;
        }
        self
    }
    fn length(self) -> i32 {
        self.value.checked_ilog10().map_or(1, |n| n as i32 + 1)
    }
    /// Without zeros at the end, and with no more digits than are exact
    fn plain(self) -> Self {
        let exact = self.scale - (self.length() - 11).max(0);
        let mut d = self.round(exact.max(self.scale.min(0)));
        while d.value % 10 == 0 && d.scale > 0 {
            d.value /= 10;
            d.scale -= 1;
        }
        d
    }
    /// Very large and very small: 1.5E+30
    fn power(self, put: &mut dyn FnMut(char) -> Option<()>) -> Option<()> {
        let mut d = self;
        while d.value % 10 == 0 && d.value > 0 {
            d.value /= 10;
            d.scale -= 1;
        }
        let places = d.length() - 1;
        let power = places - d.scale;
        d.scale = places;
        let (whole, rest, _) = d.split()?;
        digits(whole, 1, put)?;
        if places > 0 {
            put('.')?;
            digits(rest, places as usize, put)?;
        }
        put('E')?;
        put(if power < 0 { '-' } else { '+' })?;
        digits(power.unsigned_abs() as u64, 2, put)
    }
    /// The whole part and the rest in parts of 10^-scale
    fn split(self) -> Option<(u64, u64, u64)> {
        if self.scale <= 0 {
            return Some((self.value.checked_mul(10u64.checked_pow(-self.scale as u32)?)?, 0, 1));
        }
        match 10u64.checked_pow(self.scale as u32) {
            Some(unit) => Some((self.value / unit, self.value % unit, unit)),
            None => Some((0, 0, 1)),
        }
    }
    fn show(self, places: usize, comma: bool, put: &mut dyn FnMut(char) -> Option<()>) -> Option<()> {
        if self.minus && self.value > 0 {
            put('-')?;
        }
        let Some((whole, rest, _)) = self.split() else {
            return self.power(put);
        };
        if comma && whole >= 1000 {
            let mut unit = 1000u64;
            while whole / unit >= 1000 {
                unit *= 1000;
            }
            digits(whole / unit, 1, put)?;
            while unit > 1 {
                let left = whole % unit;
                unit /= 1000;
                put(',')?;
                digits(left / unit, 3, put)?;
            }
        } else {
            digits(whole, 1, put)?;
        }
        if places > 0 {
            put('.')?;
            let have = self.scale.clamp(0, places as i32) as usize;
            if have > 0 {
                digits(rest, have, put)?;
            }
            (have..places).try_for_each(|_| put('0'))?;
        }
        Some(())
    }
}

/// Year, month and day of a day number of a spreadsheet
fn date(day: u64, from_1904: bool) -> (u64, u64, u64) {
    // Days since 0000-03-01, with the year that begins in March. The first
    // two months of 1900 are one day off, as in every spreadsheet.
    let n = day + 693_899 + if from_1904 { 1462 } else { 0 };
    let era = n / 146_097;
    let d = n % 146_097;
    let y = (d - d / 1460 + d / 36_524 - d / 146_096) / 365;
    let d = d - (365 * y + y / 4 - y / 100);
    let m = (5 * d + 2) / 153;
    let month = if m < 10 { m + 3 } else { m - 9 };
    (era * 400 + y + (month < 3) as u64, month, d - (153 * m + 2) / 5 + 1)
}

fn value(cell: &Cell<'_>, book: &Shared<'_>, put: &mut dyn FnMut(char) -> Option<()>) -> Option<()> {
    if let Some(s) = cell.inline {
        return string(s, b"is", put);
    }
    match cell.kind {
        Kind::Shared => {
            let at = number(cell.value).and_then(|n| book.index.get(n as usize));
            return match at {
                Some(at) => string(book.strings.get(*at as usize..).unwrap_or(b""), b"si", put),
                None => put('…'),
            };
        }
        Kind::Bool => {
            let s = if cell.value == b"0" { "FALSE" } else { "TRUE" };
            return s.chars().try_for_each(put);
        }
        Kind::Text => return chars(cell.value, put),
        Kind::Number => (),
    }
    let Some(n) = Decimal::new(cell.value) else {
        return chars(cell.value, put);
    };
    let style = book.styles.get(cell.style).copied().unwrap_or(GENERAL);
    let places = (style >> 4) as i32;
    let kind = style & 7;
    // Days up to the year 9999
    let days = matches!(kind, DATE | TIME | MOMENT | ELAPSED) && !n.minus;
    if let Some((whole, rest, unit)) = n.round(9).split().filter(|v| days && v.0 < 2_958_466) {
        // Seconds are rounded, never up to the next day.
        let seconds = ((rest as u128 * 86400 + unit as u128 / 2) / unit as u128).min(86399) as u64;
        if kind == DATE || kind == MOMENT {
            let (y, m, d) = date(whole, book.from_1904);
            digits(y, 4, put)?;
            put('-')?;
            digits(m, 2, put)?;
            put('-')?;
            digits(d, 2, put)?;
            if kind == DATE {
                return Some(());
            }
            put(' ')?;
        }
        let hours = seconds / 3600 + if kind == ELAPSED { whole * 24 } else { 0 };
        digits(hours, 2, put)?;
        put(':')?;
        digits(seconds / 60 % 60, 2, put)?;
        if seconds % 60 != 0 {
            put(':')?;
            digits(seconds % 60, 2, put)?;
        }
        return Some(());
    }
    match kind {
        PERCENT => {
            let n = Decimal { scale: n.scale - 2, ..n };
            n.round(places).show(places as usize, false, put)?;
            put('%')
        }
        FIXED => n.round(places).show(places as usize, style & COMMA != 0, put),
        _ => {
            let n = n.plain();
            if n.value > 0 && n.scale - n.length() > 8 {
                if n.minus {
                    put('-')?;
                }
                return n.power(put);
            }
            n.show(n.scale.max(0) as usize, false, put)
        }
    }
}

/// A sheet as tables. An empty row ends a table and starts the next one.
fn sheet(data: &[u8], book: &Shared<'_>, out: &mut Output<'_>, pump: Pump) -> Option<bool> {
    let mut cells = Cells {
        p: Parser::new(data, pump),
        row: 0,
        col: 0,
        torn: false,
    };
    let mut next = cells.next();
    while let Some(first) = next {
        // Look ahead for the columns of this block and its first two rows.
        let (mut left, mut right, mut last) = (first.col, first.col, first.row);
        let (mut names, mut numbers, mut below) = (1, first.number(), 0);
        let mut ahead = cells.copy();
        while let Some(c) = ahead.next().filter(|c| c.row <= last + 1 && c.row >= last) {
            left = left.min(c.col);
            right = right.max(c.col);
            if c.row == first.row {
                names += 1;
                numbers += c.number();
            } else {
                below += (c.row == first.row + 1) as u32;
            }
            last = c.row;
        }
        if names == 1 && (below != 1 || left == right) {
            // A line above a table, or just text
            let title = below > 1 && first.number() == 0;
            out.line()?;
            if title {
                out.raw(b"# ")?;
            }
            value(&first, book, &mut |c| out.put(c))?;
            out.line()?;
            next = cells.next();
            continue;
        }
        let heading = numbers == 0 && names == right - left + 1 && last > first.row;
        let mut table = Table::new(out, heading)?;
        let (mut row, mut col) = (first.row, left);
        while let Some(c) = next {
            if c.row > row + 1 || c.row < row {
                next = Some(c);
                break;
            }
            if c.row != row {
                table.row(out)?;
                (row, col) = (c.row, left);
            }
            while col < c.col && col < right {
                table.cell(out)?;
                col += 1;
            }
            value(&c, book, &mut |c| table.put(out, c))?;
            next = cells.next();
        }
        table.end(out)?;
    }
    Some(!cells.torn)
}

/// Text of one sheet. *whole is false if the end is missing.
/// # Safety
/// All pointers of the book are valid for their counts or NULL with 0.
#[no_mangle]
pub unsafe extern "C" fn music_sheet_text(
    src: *const u8,
    n: usize,
    book: *const Book,
    dst: *mut u8,
    cap: usize,
    whole: *mut bool,
    pump: Pump,
) -> i32 {
    if src.is_null() || dst.is_null() || cap < 2 {
        return -1;
    }
    fn part<'a, T>(p: *const T, n: usize) -> &'a [T] {
        if p.is_null() {
            &[]
        } else {
            unsafe { slice::from_raw_parts(p, n) }
        }
    }
    let b = unsafe { &*book };
    let shared = Shared {
        strings: part(b.strings, b.size),
        index: part(b.index, b.count),
        styles: part(b.styles, b.kinds),
        from_1904: b.from_1904,
    };
    let mut out = Output::new(unsafe { slice::from_raw_parts_mut(dst, cap - 1) });
    let done = sheet(part(src, n), &shared, &mut out, pump);
    if pump.is_some_and(|f| !f()) {
        return -1;
    }
    unsafe { *whole = done == Some(true) };
    if done.is_none() {
        // Full or damaged: up to the last complete line
        while out.n > 0 && out.buf[out.n - 1] != b'\n' {
            out.n -= 1;
        }
    }
    finish(&mut out);
    out.n as i32
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::string::String;

    fn show(v: &str, style: u8) -> String {
        let cell = Cell {
            row: 0,
            col: 0,
            kind: Kind::Number,
            style: 0,
            value: v.as_bytes(),
            inline: None,
        };
        let book = Shared {
            strings: b"",
            index: &[],
            styles: &[style],
            from_1904: false,
        };
        let mut s = String::new();
        value(&cell, &book, &mut |c| {
            s.push(c);
            Some(())
        })
        .unwrap();
        s
    }

    #[test]
    fn numbers() {
        for (v, want) in [
            ("12.300000000000001", "12.3"),
            ("0.1", "0.1"),
            ("-5", "-5"),
            ("1.2E-2", "0.012"),
            ("1E+30", "1E+30"),
            ("1.25E+25", "1.25E+25"),
            ("123456789012", "123456789012"),
            ("0.30000000000000004", "0.3"),
            ("1.0000000000000001E-20", "1E-20"),
            ("-1.25E-12", "-1.25E-12"),
            ("0.00001", "0.00001"),
            ("0E-30", "0"),
            ("abc", "abc"),
            ("0", "0"),
            ("-0", "0"),
        ] {
            assert_eq!(show(v, 0), want, "{v}");
        }
        assert_eq!(show("1234567.891", known(4)), "1,234,567.89");
        assert_eq!(show("999.995", known(4)), "1,000.00");
        assert_eq!(show("1000000", known(3)), "1,000,000");
        assert_eq!(show("0.256", known(9)), "26%");
        assert_eq!(show("0.25", known(10)), "25.00%");
        assert_eq!(show("3", known(2)), "3.00");
        assert_eq!(show("1E+300", known(4)), "1E+300");
    }

    /// Damaged parts give an error or less text, never a panic.
    #[test]
    fn noise() {
        const SLIDE: &str = "<p:sp><p:ph type=\"title\"/><a:p><a:r><a:t>A &amp; B</a:t></a:r></a:p></p:sp><p:sp><p:ph idx=\"1\"/>\
            <a:p><a:pPr lvl=\"3\"><a:buAutoNum startAt=\"4\"/></a:pPr><a:t>one</a:t><a:br/><a:t>two</a:t></a:p></p:sp><a:tbl><a:tblPr firstRow=\"1\"/>\
            <a:tr><a:tc><a:p><a:t>1</a:t></a:p></a:tc><a:tc/></a:tr><a:tr><a:tc><a:p><a:t>x</a:t></a:p></a:tc></a:tr></a:tbl><mc:Fallback>q</mc:Fallback>";
        const SHEET: &str = "<sheetData><row r=\"1\"><c r=\"B1\" t=\"s\"><v>0</v></c><c r=\"C1\" t=\"inlineStr\"><is><t>\u{ac00}</t></is></c></row>\
            <row r=\"2\"><c r=\"B2\" s=\"1\"><v>45000.25</v></c><c r=\"C2\" s=\"2\"><v>-1.25E+3</v></c></row><row r=\"9\"><c><v>7</v></c></row></sheetData>";
        const STRINGS: &str = "<sst><si><t>ab</t></si><si/><si><r><t>c</t></r><rPh><t>d</t></rPh></si></sst>";
        const STYLES: &str = "<numFmt numFmtId=\"170\" formatCode=\"[h]:mm;@\"/><cellXfs><xf numFmtId=\"0\"/><xf numFmtId=\"22\"/><xf numFmtId=\"170\"/></cellXfs>";
        let mut seed = 7u32;
        let mut dice = |n: usize| {
            seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
            (seed >> 8) as usize % n
        };
        for round in 0..20000 {
            let mut parts = [SLIDE, SHEET, STRINGS, STYLES].map(|s| s.as_bytes().to_vec());
            for p in &mut parts {
                for _ in 0..dice(5) * (round > 0) as usize {
                    let (i, n) = (dice(p.len()), 1 + dice(9));
                    match dice(4) {
                        0 => p[i] = b"<>/\"=&;0195sB \x00\xff"[dice(16)],
                        1 => p[i] = dice(256) as u8,
                        2 => drop(p.drain(i..(i + n).min(p.len() - (i == 0) as usize))),
                        _ => {
                            let copy = p[i..(i + n * 4).min(p.len())].to_vec();
                            let to = dice(p.len());
                            p.splice(to..to, copy);
                        }
                    }
                }
            }
            let [slide, sheet, strings, styles] = &parts;
            let mut index = [0u32; 8];
            let mut kinds = [0u8; 4];
            let mut dst = [0u8; 400];
            unsafe {
                let count = music_sheet_strings(strings.as_ptr(), strings.len(), index.as_mut_ptr(), 8, None).min(8);
                let kinds_n = music_sheet_styles(styles.as_ptr(), styles.len(), kinds.as_mut_ptr(), 4, None);
                let cap = 2 + dice(399);
                let n = music_slide_text(slide.as_ptr(), slide.len(), dst.as_mut_ptr(), cap, None);
                assert!(n < cap as i32 && (n < 0 || str::from_utf8(&dst[..n as usize]).is_ok()));
                assert!(round > 0 || cap < 200 || str::from_utf8(&dst[..n as usize]).unwrap().starts_with("# A & B\n\x0634. one\ntwo"));
                let book = Book {
                    strings: strings.as_ptr(),
                    size: strings.len(),
                    index: index.as_ptr(),
                    count,
                    styles: kinds.as_ptr(),
                    kinds: kinds_n,
                    from_1904: round % 2 == 1,
                };
                let mut whole = false;
                let n = music_sheet_text(sheet.as_ptr(), sheet.len(), &book, dst.as_mut_ptr(), cap, &mut whole, None);
                assert!(n < cap as i32 && n >= 0 && str::from_utf8(&dst[..n as usize]).is_ok());
            }
        }
    }

    #[test]
    fn days() {
        assert_eq!(show("1", known(14)), "1899-12-31");
        assert_eq!(show("61", known(14)), "1900-03-01");
        assert_eq!(show("36526", known(14)), "2000-01-01");
        assert_eq!(show("45351", known(14)), "2024-02-29");
        assert_eq!(show("45352", known(14)), "2024-03-01");
        assert_eq!(show("46379.5", known(22)), "2026-12-23 12:00");
        assert_eq!(show("0.75", known(20)), "18:00");
        assert_eq!(show("0.999999999", known(21)), "23:59:59");
        assert_eq!(show("1.5", known(46)), "36:00");
        assert_eq!(date(0, true), (1904, 1, 1));
        assert_eq!(date(1462, false), (1904, 1, 1));
    }

    #[test]
    fn formats() {
        for (code, want) in [
            ("yyyy\\-mm\\-dd", DATE),
            ("yyyy&quot;년&quot; m&quot;월&quot; d&quot;일&quot;", DATE),
            ("[$-412]AM/PM h:mm;@", TIME),
            ("m/d/yy h:mm", MOMENT),
            ("[h]:mm:ss", ELAPSED),
            ("#,##0", FIXED | COMMA),
            ("[Red]#,##0.00_ ;[Blue]-#,##0", FIXED | COMMA | 2 << 4),
            ("0.0%", PERCENT | 1 << 4),
            ("General", GENERAL),
            ("@", GENERAL),
            ("0.00E+00", GENERAL),
            ("# ?/?", GENERAL),
            ("&quot;days&quot;0", FIXED),
        ] {
            assert_eq!(format(code.as_bytes()), want, "{code}");
        }
        assert_eq!(place(b"BC23"), Some((54, 22)));
        assert_eq!((place(b"23"), place(b"ABCD1"), place(b"A0"), place(b"A")), (None, None, None, None));
    }
}
