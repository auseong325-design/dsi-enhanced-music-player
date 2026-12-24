//! Line codes of laid out text and the tables in it. The reader draws them,
//! every document format writes them. A code is only valid as the first byte
//! of a line. Raw control bytes of a file never get here.
//!
//! `# text`, `> text`   heading (one to six marks), quotation
//! RULE                 horizontal line
//! CODE text            line of code, kept as it is
//! ITEM level text      list entry with its mark; 'a' and up: without a mark
//! TABLE shape cells    first row (the heading) with the shape of the table
//! ROW cells            further row; CELL is between the cells
use crate::ebook::{Output, Pump};
use core::{slice, str};

pub const TABLE: u8 = 2;
pub const ROW: u8 = 3;
pub const RULE: u8 = 4;
pub const CODE: u8 = 5;
pub const ITEM: u8 = 6;
pub const CELL: u8 = 0x1f;
/// Columns with a known shape. Wider tables are shown row by row.
pub const COLUMNS: usize = 8;
/// Number of columns, then per column: width, longest word, alignment.
const SHAPE: usize = 1 + COLUMNS * 3;

/// Width in halves of a Han character.
pub fn units(c: char) -> u32 {
    match c as u32 {
        0..=0x1f | 0x300..=0x36f | 0x200b..=0x200f | 0xfe00..=0xfe0f => 0,
        0x1100..=0x11ff | 0x2e80..=0xa4cf | 0xac00..=0xd7a3 | 0xf900..=0xfaff => 2,
        0xfe30..=0xfe6f | 0xff01..=0xff60 | 0x2500..=0x27bf | 0x1f000..=0x3ffff => 2,
        _ => 1,
    }
}

/// Width in one byte: exact below 64, then in steps of 8. 95 is "too wide".
fn size(n: u32) -> u8 {
    if n < 64 {
        n as u8
    } else {
        (64 + (n - 64).div_ceil(8)).min(95) as u8
    }
}

#[derive(Clone, Copy, Default)]
struct Column {
    wide: u8,
    word: u8,
    align: u8,
    filled: u16,
    numbers: u16,
}

pub struct Table {
    at: usize,
    cols: usize,
    col: usize,
    row: u32,
    columns: [Column; COLUMNS],
    // The cell being written
    units: u32,
    word: u32,
    longest: u32,
    digits: bool,
    other: bool,
    space: bool,
}

impl Table {
    /// Starts a table. The next cells are its heading, if it has one.
    pub fn new(out: &mut Output<'_>, heading: bool) -> Option<Self> {
        out.line()?;
        let at = out.n;
        out.raw(&[TABLE])?;
        out.raw(&[b' '; SHAPE])?;
        let mut t = Self {
            at,
            cols: 0,
            col: 0,
            row: 0,
            columns: [Column::default(); COLUMNS],
            units: 0,
            word: 0,
            longest: 0,
            digits: false,
            other: false,
            space: false,
        };
        if !heading {
            t.row(out)?;
        }
        Some(t)
    }
    pub fn align(&mut self, col: usize, side: u8) {
        if let Some(c) = self.columns.get_mut(col) {
            c.align = side;
        }
    }
    fn close(&mut self) {
        self.longest = self.longest.max(self.word);
        if let Some(c) = self.columns.get_mut(self.col) {
            c.wide = c.wide.max(size(self.units));
            c.word = c.word.max(size(self.longest));
            if self.row > 0 && self.units > 0 {
                c.filled = c.filled.saturating_add(1);
                c.numbers = c.numbers.saturating_add((self.digits && !self.other) as u16);
            }
        }
        if self.units > 0 {
            self.cols = self.cols.max(self.col + 1);
        }
        (self.units, self.word, self.longest) = (0, 0, 0);
        (self.digits, self.other, self.space) = (false, false, false);
    }
    pub fn put(&mut self, out: &mut Output<'_>, c: char) -> Option<()> {
        if c <= ' ' || c == '\u{a0}' {
            self.space = self.units > 0;
            return Some(());
        }
        if self.space {
            out.raw(b" ")?;
            self.units += 1;
            self.longest = self.longest.max(self.word);
            self.word = 0;
            self.space = false;
        }
        out.raw(c.encode_utf8(&mut [0; 4]).as_bytes())?;
        let w = units(c);
        self.units = self.units.saturating_add(w);
        // Han and kana break anywhere, Hangul rather between the words.
        if w == 2 && !(0xac00..0xd7a4).contains(&(c as u32)) {
            self.longest = self.longest.max(self.word);
            self.word = 2;
        } else {
            self.word = self.word.saturating_add(w);
        }
        match c {
            '0'..='9' => self.digits = true,
            '+' | '-' | '.' | ',' | '%' | '$' | '€' | '£' | '¥' | '₩' | '(' | ')' | '−' | '/'
            | ':' => {}
            _ => self.other = true,
        }
        Some(())
    }
    pub fn cell(&mut self, out: &mut Output<'_>) -> Option<()> {
        self.close();
        self.col += 1;
        out.raw(&[CELL])
    }
    /// Ends a row and starts the next one.
    pub fn row(&mut self, out: &mut Output<'_>) -> Option<()> {
        self.close();
        self.col = 0;
        self.row += 1;
        out.raw(&[b'\n', ROW])
    }
    /// Ends the table after the cells of its last row.
    pub fn end(mut self, out: &mut Output<'_>) -> Option<()> {
        self.close();
        if self.cols == 0 {
            // Nothing but empty cells
            out.cut(self.at);
            return Some(());
        }
        if let Some(s) = out.buf.get_mut(self.at + 1..self.at + 1 + SHAPE) {
            s[0] = b' ' + self.cols.min(95) as u8;
            for (c, s) in self.columns.iter().zip(s[1..].as_chunks_mut::<3>().0) {
                let side = match c.align {
                    0 if c.filled > 0 && c.numbers == c.filled => b'r',
                    0 => b'l',
                    side => side,
                };
                *s = [b' ' + c.wide, b' ' + c.word, side];
            }
        }
        out.raw(b"\n")
    }
}

// Separated values

enum Part {
    Char(char),
    Cell,
    Row,
}

/// Splits one record. Returns the rest of the text.
fn record<'a>(
    mut s: &'a str,
    mark: char,
    call: &mut dyn FnMut(Part) -> Option<()>,
) -> Option<&'a str> {
    loop {
        // A cell. A quote that is never closed nearby is just a character.
        let body = s.trim_start_matches(' ');
        let end = body.strip_prefix('"').and_then(|b| closing(b).map(|n| (b, n)));
        if let Some((b, n)) = end {
            let mut chars = b[..n].chars();
            while let Some(c) = chars.next() {
                if c == '"' {
                    chars.next();
                }
                call(Part::Char(c))?;
            }
            s = &b[n + 1..];
        }
        let mut chars = s.chars();
        loop {
            match chars.next() {
                None => {
                    call(Part::Row)?;
                    return Some("");
                }
                Some('\n') => {
                    call(Part::Row)?;
                    return Some(chars.as_str());
                }
                Some(c) if c == mark => {
                    call(Part::Cell)?;
                    break;
                }
                Some(c) => call(Part::Char(c))?,
            }
        }
        s = chars.as_str();
    }
}

fn closing(s: &str) -> Option<usize> {
    let b = s.as_bytes();
    let mut i = 0;
    while i < b.len().min(8192) {
        if b[i] == b'"' {
            if b.get(i + 1) != Some(&b'"') {
                return Some(i);
            }
            i += 1;
        }
        i += 1;
    }
    None
}

/// The separator that gives the most even rows at the start of the file.
fn separator(s: &str) -> char {
    let mut best = (0, ',');
    for mark in [',', '\t', ';', '|'] {
        let (mut rest, mut first, mut same, mut rows) = (s, 0, 0, 0);
        while !rest.is_empty() && rows < 20 && s.len() - rest.len() < 16384 {
            let (mut cells, mut any) = (1, false);
            let next = record(rest, mark, &mut |p| {
                match p {
                    Part::Cell => cells += 1,
                    Part::Char(_) => any = true,
                    Part::Row => (),
                }
                Some(())
            });
            rest = next.unwrap_or("");
            if !any && cells == 1 {
                continue;
            }
            if first == 0 {
                first = cells;
            }
            rows += 1;
            same += (cells == first) as usize;
        }
        if first > 1 {
            let score = same * 1000 / rows * 16 + first.min(15);
            if score > best.0 {
                best = (score, mark);
            }
        }
    }
    best.1
}

/// One table from separated values. A single column stays plain text.
pub fn values(mut s: &str, tabs: bool, out: &mut Output<'_>, pump: Pump) -> Option<()> {
    let mut mark = None;
    if let Some(rest) = s.strip_prefix("sep=") {
        // Written by spreadsheets for other countries' settings
        mark = rest.chars().next().filter(|c| *c >= ' ' || *c == '\t');
        if let Some(m) = mark {
            s = &rest[m.len_utf8()..];
        }
    }
    let mark = mark.unwrap_or_else(|| if tabs { '\t' } else { separator(s) });
    // Heading: every cell of the first of several rows has a name.
    let (mut empty, mut names, mut letters, mut digits) = (false, 0, false, false);
    let mut first = s.trim_start_matches('\n');
    s = first;
    first = record(first, mark, &mut |p| {
        match p {
            Part::Char(c) if c > ' ' => {
                digits |= c.is_ascii_digit();
                letters |= c.is_alphabetic();
            }
            Part::Char(_) => (),
            _ => {
                empty |= digits && !letters;
                names += letters as usize;
                (letters, digits) = (false, false);
            }
        }
        Some(())
    })?;
    if names < 2 && separated(s, mark) < 2 {
        return s.chars().try_for_each(|c| {
            if c == '\n' {
                out.raw(b"\n")
            } else {
                out.raw(c.max(' ').encode_utf8(&mut [0; 4]).as_bytes())
            }
        });
    }
    let heading = !empty && names > 1 && !first.trim().is_empty();
    let mut table = Table::new(out, heading)?;
    let mut check = s.len();
    let mut new = false;
    let mut rest = s;
    while !rest.is_empty() {
        if check - rest.len() >= 8192 {
            check = rest.len();
            if pump.is_some_and(|f| !f()) {
                return None;
            }
        }
        // Skip lines without anything, also those that only have marks.
        let n = rest.find('\n').unwrap_or(rest.len());
        if rest[..n].chars().all(|c| c <= ' ' || c == mark) {
            rest = rest.get(n + 1..).unwrap_or("");
            continue;
        }
        if new {
            table.row(out)?;
        }
        new = true;
        rest = record(rest, mark, &mut |p| match p {
            Part::Char(c) => table.put(out, c),
            Part::Cell => table.cell(out),
            Part::Row => Some(()),
        })?;
    }
    table.end(out)
}

fn separated(s: &str, mark: char) -> usize {
    let mut most = 0;
    let mut rest = s;
    for _ in 0..20 {
        let mut cells = 1;
        rest = record(rest, mark, &mut |p| {
            cells += matches!(p, Part::Cell) as usize;
            Some(())
        })
        .unwrap_or("");
        most = most.max(cells);
        if rest.is_empty() {
            break;
        }
    }
    most
}

/// Lays out text that was read as UTF-8: kind 0 Markdown, 1 comma and 2 tab
/// separated values. Without a target returns the bytes needed with the
/// final zero, else the length. Negative: keep the text as it is.
/// # Safety
/// Both buffers are valid for their sizes and do not overlap.
#[no_mangle]
pub unsafe extern "C" fn music_layout(
    src: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    kind: u32,
    pump: Pump,
) -> i32 {
    if src.is_null() || n > 1 << 24 || (!dst.is_null() && cap == 0) {
        return -1;
    }
    let Ok(text) = str::from_utf8(unsafe { slice::from_raw_parts(src, n) }) else {
        return -1;
    };
    let buf = if dst.is_null() {
        &mut []
    } else {
        unsafe { slice::from_raw_parts_mut(dst, cap) }
    };
    let mut out = Output::new(buf);
    let done = match kind {
        0 => crate::markdown::lay(text, &mut out, pump),
        _ => values(text, kind == 2, &mut out, pump),
    };
    if done.is_none() || out.n >= 1 << 24 {
        return -1;
    }
    if dst.is_null() {
        return out.n as i32 + 1;
    }
    if out.n >= cap {
        return -1;
    }
    out.buf[out.n] = 0;
    out.n as i32
}

#[cfg(test)]
pub mod tests {
    use super::*;
    use std::{string::String, vec, vec::Vec};

    /// Lays out twice, as the reader does, and makes the codes readable.
    pub fn lay(s: &str, kind: u32) -> String {
        let call = |dst: *mut u8, cap| unsafe {
            music_layout(s.as_ptr(), s.len(), dst, cap, kind, None)
        };
        let need = call(core::ptr::null_mut(), 0);
        assert!(need > 0);
        let mut out = vec![0; need as usize];
        assert_eq!(call(out.as_mut_ptr(), out.len()), need - 1);
        assert_eq!(call(out.as_mut_ptr(), out.len() - 1), -1);
        out.pop();
        show(&out)
    }
    pub fn show(s: &[u8]) -> String {
        let mut r = String::new();
        for line in str::from_utf8(s).unwrap().split('\n') {
            let mut line = line;
            match line.bytes().next() {
                Some(TABLE) => {
                    let n = line.as_bytes()[1] as usize - 32;
                    let shape: Vec<String> = line.as_bytes()[2..2 + 3 * n.min(COLUMNS)]
                        .chunks(3)
                        .map(|c| std::format!("{}{}", c[0] - 32, c[2] as char))
                        .collect();
                    r += &std::format!("<{}>", shape.join(" "));
                    line = &line[1 + SHAPE..];
                }
                Some(ROW) => (r, line) = (r + "<r>", &line[1..]),
                Some(RULE) => (r, line) = (r + "<hr>", &line[1..]),
                Some(CODE) => (r, line) = (r + "<c>", &line[1..]),
                Some(ITEM) => {
                    r += &std::format!("<{}>", line.as_bytes()[1] as char);
                    line = &line[2..];
                }
                _ => (),
            }
            r += &line.replace('\x1f', "|");
            r.push('\n');
        }
        r.pop();
        r
    }

    #[test]
    fn separated_values() {
        assert_eq!(
            lay("이름,나이,점수\n\"김, 하나\",12,3.5\n이둘,7,\"1,200\"\n", 1),
            "<8l 4r 5r>이름|나이|점수\n<r>김, 하나|12|3.5\n<r>이둘|7|1,200\n"
        );
        // Another separator, quotes and lines in a cell, no heading, gaps
        assert_eq!(
            lay("1;\"a \"\"b\"\"\nc\";x\n\n;;\n2;;y", 1),
            "<1r 7l 1l>\n<r>1|a \"b\" c|x\n<r>2||y\n"
        );
        assert_eq!(lay("a\tb\n1\t2", 2), "<1r 1r>a|b\n<r>1|2\n");
        assert_eq!(lay("sep=;\na;b\n1;2", 1), "<1r 1r>a|b\n<r>1|2\n");
        // A quote without an end, a list of words
        assert_eq!(lay("a,b\n\"x,y\nz,w", 1), "<2l 1l>a|b\n<r>\"x|y\n<r>z|w\n");
        assert_eq!(lay("one\ntwo\n", 1), "one\ntwo\n");
        assert_eq!(lay("", 1), "");
        // More columns than have a shape
        let wide = "a,b,c,d,e,f,g,h,i,j\n1,2,3,4,5,6,7,8,9,10\n";
        assert!(lay(wide, 1).ends_with("a|b|c|d|e|f|g|h|i|j\n<r>1|2|3|4|5|6|7|8|9|10\n"));
    }
}
