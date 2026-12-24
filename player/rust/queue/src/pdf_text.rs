//! From placed glyphs to text for a small screen: pieces on one baseline
//! become lines, lines become paragraphs again, larger type becomes a
//! heading ("# "). Coordinates are 1/64 point along (u) and across (v) the
//! writing direction, so rotated and vertical text needs no extra rules.
use super::lex::order;
use super::names;

const RUNS: usize = 6144;
const LINES: usize = 3072;
const CHARS: usize = 128 * 1024;
const OUT: usize = 192 * 1024;
const SHY: char = '\u{ad}';

#[derive(Clone, Copy)]
struct Run {
    u: i32,
    end: i32,
    v: i32,
    size: i32,
    from: u32,
    to: u32,
    dir: u8,
    bold: bool,
    fixed: bool,
    // A space glyph at the end: the line may break between words here.
    trail: bool,
}
#[derive(Clone, Copy)]
struct Line {
    first: u16,
    count: u16,
    u: i32,
    end: i32,
    v: i32,
    size: i32,
    chars: u32,
}
/// Where a show operator starts.
#[derive(Clone, Copy)]
pub struct Spot {
    pub u: i32,
    pub v: i32,
    pub size: i32,
    pub dir: u8,
    pub bold: bool,
    pub fixed: bool,
}
pub struct Text {
    runs: [Run; RUNS],
    count: usize,
    lines: [Line; LINES],
    used: usize,
    open: bool,
    gap: bool,
    typed: bool,
    last: u32,
    /// Visible characters, and codes without a known character.
    pub known: usize,
    pub unknown: usize,
    chars: [u8; CHARS],
    out: [u8; OUT],
    n: usize,
}

fn cjk(c: char) -> bool {
    matches!(c as u32, 0x2e80..=0x312f | 0x3190..=0x9fff | 0xf900..=0xfaff | 0xff00..=0xffef | 0x20000..=0x3ffff)
}
fn hangul(c: char) -> bool {
    matches!(c as u32, 0xac00..=0xd7a3 | 0x3130..=0x318f)
}
/// The nearest characters the fonts have. Zero drops the character.
fn fold(c: u32) -> [u32; 3] {
    let one = |c| [c, 0, 0];
    match c {
        0..=31 | 127..=159 => one(0),
        32..=126 | 0xad => one(c),
        0xa0 | 0x2000..=0x200a | 0x2028 | 0x2029 | 0x202f | 0x205f => one(32),
        0x200b..=0x200f | 0x202a..=0x202e | 0x2060..=0x2064 | 0xfeff | 0x300..=0x36f => one(0),
        0xfb00 => [0x66, 0x66, 0],
        0xfb01 => [0x66, 0x69, 0],
        0xfb02 => [0x66, 0x6c, 0],
        0xfb03 => [0x66, 0x66, 0x69],
        0xfb04 => [0x66, 0x66, 0x6c],
        0xfb05 | 0xfb06 => [0x73, 0x74, 0],
        0x2f00..=0x2fd5 => one(names::RADICAL[c as usize - 0x2f00] as u32),
        // Mathematical alphabets
        0x1d400..=0x1d6a3 => {
            let n = (c - 0x1d400) % 52;
            one(if n < 26 { 65 + n } else { 71 + n })
        }
        0x1d6a8..=0x1d7c9 => {
            let n = (c - 0x1d6a8) % 58;
            one(match n {
                0..=24 => 0x391 + n,
                25 => 0x2207,
                26..=50 => 0x3b1 + n - 26,
                51 => 0x2202,
                52 => 0x3b5,
                53 => 0x3b8,
                54 => 0x3ba,
                55 => 0x3c6,
                56 => 0x3c1,
                _ => 0x3c0,
            })
        }
        0x1d7ce..=0x1d7ff => one(48 + (c - 0x1d7ce) % 10),
        // An old spelling of Hancom's private area, the name of its editor.
        0xf53a => one(0xd55c),
        0xe000..=0xf8ff | 0xfff0..=0xffff | 0xd800..=0xdfff => one(0),
        0x100..=0x3000 | 0xfe30..=0xfe6f => {
            let list = names::FOLD.as_chunks::<2>().0;
            match list.binary_search_by_key(&(c as u16), |v| v[0]) {
                Ok(i) => one(list[i][1] as u32),
                Err(_) => one(c),
            }
        }
        _ => one(c),
    }
}

// Endings that are never words of their own: the line was broken inside of
// a word.
static PARTICLES: [&str; 44] = [
    "은", "는", "을", "를", "의", "에", "에서", "에게", "으로", "으로써", "으로서", "까지", "부터",
    "에는", "에도", "했다", "였다", "된다", "입니다", "습니다", "하였다", "하는", "한다", "이다",
    "가", "와", "과", "도", "로", "며", "고", "지만", "면서", "므로", "이며", "들은", "들이", "들을",
    "들의", "적인", "적으로", "니다", "어요", "아요",
];
// The letters of a list
const ORDER: &str = "가나다라마바사아자차카타파하";
fn first_word(s: &str) -> &str {
    s.split(|c: char| !hangul(c)).next().unwrap_or("")
}

impl Text {
    pub fn start(&mut self) {
        self.count = 0;
        self.used = 0;
        self.open = false;
        self.gap = false;
        self.last = 0;
        self.known = 0;
        self.unknown = 0;
        self.n = 0;
    }

    /// A visible glyph starts here: go on with the last piece or start one.
    pub fn place(&mut self, s: &Spot) {
        self.unite();
        if self.open {
            let r = &self.runs[self.count - 1];
            let (big, small) = (r.size.max(s.size), r.size.min(s.size));
            let dv = (r.v - s.v).abs();
            let g = s.u - r.end;
            // Notes and exponents stay with their line.
            let near = dv < big / 5 || dv < big * 3 / 5 && small * 20 < big * 17 && g < big / 3;
            let back = if dv < big / 5 { big * 2 / 5 } else { big / 2 };
            if r.dir == s.dir && near && g > -back && g < big * 5 / 4 {
                if self.gap || g * 100 > big * 17 {
                    self.space();
                }
                let r = &mut self.runs[self.count - 1];
                if s.size > r.size {
                    r.v = s.v;
                    r.size = s.size;
                }
                r.bold &= s.bold;
                r.fixed &= s.fixed;
                self.gap = false;
                return;
            }
            self.close();
        }
        self.gap = false;
        if self.count < RUNS {
            let at = self.used as u32;
            self.runs[self.count] = Run {
                u: s.u,
                end: s.u,
                v: s.v,
                size: s.size.max(1),
                from: at,
                to: at,
                dir: s.dir,
                bold: s.bold,
                fixed: s.fixed,
                trail: false,
            };
            self.count += 1;
            self.open = true;
            self.last = 0;
        }
    }
    // Poor man's bold is the same text once more, moved a little: go on with
    // the first of the two.
    fn unite(&mut self) {
        if !self.open {
            return;
        }
        let i = self.count - 1;
        let r = self.runs[i];
        let text = &self.chars[r.from as usize..r.to as usize];
        let twice = self.runs[i.saturating_sub(4)..i].iter().any(|p| {
            p.dir == r.dir
                && (p.v - r.v).abs() * 6 < r.size
                && (p.end - r.end).abs() * 6 < r.size
                && self.chars[p.from as usize..p.to as usize].ends_with(text)
        });
        if twice || text.is_empty() {
            self.used = r.from as usize;
            self.count -= 1;
            self.open = i > 0 && self.runs[i - 1].to == r.from;
            self.last = 1;
        }
    }
    fn close(&mut self) {
        self.unite();
        if self.open {
            self.runs[self.count - 1].trail = self.gap;
            self.open = false;
        }
    }
    fn space(&mut self) {
        if self.open && self.last != 32 && self.last != 0 {
            self.push(32);
        }
    }
    /// A space glyph or a gap: written when something follows.
    pub fn blank(&mut self) {
        self.gap = true;
    }
    fn push(&mut self, c: u32) {
        let Some(c) = char::from_u32(c).filter(|_| self.open && self.used + 4 <= CHARS) else {
            return;
        };
        self.used += c.encode_utf8(&mut self.chars[self.used..]).len();
        self.runs[self.count - 1].to = self.used as u32;
        self.last = c as u32;
    }
    /// One character at the place given before.
    pub fn glyph(&mut self, c: u32) {
        for c in fold(c) {
            if c == 0 {
                break;
            }
            if c == 32 {
                self.gap = true;
                continue;
            }
            if self.gap {
                self.space();
                self.gap = false;
            }
            self.known += 1;
            // Decomposed Hangul
            let v = self.last;
            let whole = match c {
                0x1161..=0x1175 if (0x1100..0x1113).contains(&v) => {
                    0xac00 + ((v - 0x1100) * 21 + c - 0x1161) * 28
                }
                0x11a8..=0x11c2 if (0xac00..0xd7a4).contains(&v) && (v - 0xac00) % 28 == 0 => {
                    v + c - 0x11a7
                }
                _ => 0,
            };
            if whole != 0 {
                self.used -= 3;
                self.push(whole);
            } else {
                self.push(c);
            }
        }
    }
    /// The pen moved back: an accent was put on the next letter. The plain
    /// letter reads better than both.
    pub fn back(&mut self) {
        if matches!(self.last, 0x60 | 0xa8 | 0xaf | 0xb4 | 0xb8 | 0x2c6 | 0x2c7 | 0x2d8..=0x2dd) {
            self.used -= char::from_u32(self.last).map_or(0, |c| c.len_utf8());
            self.runs[self.count - 1].to = self.used as u32;
            self.last = 0;
        }
    }
    pub fn advance(&mut self, u: i32) {
        if self.open {
            self.runs[self.count - 1].end = u;
        }
    }

    fn run(&self, i: usize) -> &str {
        let r = &self.runs[i];
        core::str::from_utf8(&self.chars[r.from as usize..r.to as usize]).unwrap_or("")
    }

    // Consecutive pieces on one baseline.
    fn gather(&mut self, sorted: bool) {
        self.used = 0;
        let mut i = 0;
        while i < self.count && self.used < LINES {
            let r = self.runs[i];
            let mut line = Line {
                first: i as u16,
                count: 0,
                u: r.u,
                end: r.end,
                v: r.v,
                size: r.size,
                chars: 0,
            };
            let mut most = 0;
            while let Some(&r) = self.runs[..self.count].get(i) {
                let big = line.size.max(r.size);
                let step = if sorted { big * 2 / 5 } else { big / 4 };
                if line.count > 0
                    && (r.dir != self.runs[line.first as usize].dir
                        || (r.v - line.v).abs() > step
                        || r.u < line.end - big / 3)
                {
                    break;
                }
                let n = self.run(i).chars().count() as u32;
                line.chars += n;
                if n > most {
                    most = n;
                    line.size = r.size;
                    line.v = r.v;
                }
                line.end = line.end.max(r.end);
                line.count += 1;
                i += 1;
            }
            self.lines[self.used] = line;
            self.used += 1;
        }
    }
    // Some programs write all bold text first, or go by font.
    fn jumbled(&self) -> bool {
        let mut up = 0;
        for w in self.lines[..self.used].windows(2) {
            let same = self.runs[w[0].first as usize].dir == self.runs[w[1].first as usize].dir;
            up += (same && w[1].v > w[0].v + w[0].size / 2 && w[1].u < w[0].end) as usize;
        }
        up > 4 && up * 5 > self.used
    }
    fn sort(&mut self) {
        let runs = &mut self.runs[..self.count];
        order(runs, |r| (r.dir, core::cmp::Reverse(r.v), r.u, r.from));
        let mut i = 0;
        while i < runs.len() {
            let r = runs[i];
            let mut n = i + 1;
            while n < runs.len() && runs[n].dir == r.dir && r.v - runs[n].v < r.size * 2 / 5 {
                n += 1;
            }
            order(&mut runs[i..n], |r| (r.u, r.from));
            i = n;
        }
    }
    // The most common type size of the page.
    fn body(&self) -> i32 {
        let mut sizes = [(0i32, 0u32); 32];
        let mut some = 0;
        for l in &self.lines[..self.used] {
            match sizes[..some].iter_mut().find(|v| (v.0 - l.size).abs() < 24) {
                Some(v) => v.1 += l.chars,
                None if some < 32 => {
                    sizes[some] = (l.size, l.chars);
                    some += 1;
                }
                None => {}
            }
        }
        sizes[..some].iter().max_by_key(|v| v.1).map_or(0, |v| v.0)
    }

    fn put(&mut self, c: char) {
        if self.n + 8 < OUT {
            self.n += c.encode_utf8(&mut self.out[self.n..]).len();
        }
    }
    fn tail(&self) -> Option<char> {
        let from = self.n.saturating_sub(4);
        let mut at = from;
        while at < self.n && self.out[at] & 0xc0 == 0x80 {
            at += 1;
        }
        core::str::from_utf8(&self.out[at..self.n]).ok()?.chars().last()
    }
    fn write(&mut self, line: Line) {
        for i in 0..line.count as usize {
            let r = self.runs[line.first as usize + i];
            if i > 0 {
                let gap = r.u - self.runs[line.first as usize + i - 1].end;
                if gap * 100 > r.size * 17 {
                    self.put(' ');
                }
                if gap > r.size {
                    self.put(' ');
                }
            }
            let mut dots = 0;
            let mut at = r.from as usize;
            while at < r.to as usize {
                let rest = &self.chars[at..r.to as usize];
                let n = match rest[0] {
                    0..=0x7f => 1,
                    0x80..=0xdf => 2,
                    0xe0..=0xef => 3,
                    _ => 4,
                };
                let c = core::str::from_utf8(&rest[..n.min(rest.len())])
                    .ok()
                    .and_then(|s| s.chars().next())
                    .unwrap_or(' ');
                at += n;
                // Leaders of a table of contents
                if matches!(c, '.' | '·' | '…' | '․') || c == ' ' && dots > 0 {
                    dots += (c != ' ') as usize;
                    if dots > 3 {
                        while matches!(self.tail(), Some('.' | '·' | '…' | ' ' | '․')) {
                            self.n -= self.tail().map_or(1, |c| c.len_utf8());
                        }
                        self.put(' ');
                        self.put('…');
                        self.put(' ');
                        continue;
                    }
                } else {
                    dots = 0;
                }
                if c == SHY && at < r.to as usize || c == ' ' && self.tail() == Some(' ') {
                    continue;
                }
                self.put(c);
            }
        }
    }
    fn start_of(&self, line: &Line) -> &str {
        self.run(line.first as usize)
    }
    // Items of a list start a paragraph.
    fn item(&self, line: &Line) -> bool {
        let s = self.start_of(line);
        let mut chars = s.chars();
        let Some(c) = chars.next() else {
            return false;
        };
        let next = chars.next();
        if matches!(c, '•' | '◦' | '▪' | '■' | '□' | '●' | '○' | '◆' | '◇' | '▶' | '※' | '√' | '·')
            || matches!(c, '①'..='⑳')
        {
            return true;
        }
        if matches!(c, '-' | '–' | '—' | '*') {
            return next.is_none_or(|c| c == ' ');
        }
        // "3.2.1."
        let n = s
            .bytes()
            .take_while(|c| c.is_ascii_digit() || *c == b'.')
            .count();
        if c.is_ascii_digit() && s[..n].bytes().filter(|&c| c == b'.').count() > 1 {
            return !s[n..].starts_with(|c| c != ' ');
        }
        // "1." "12)" "(3)" "가." "a)"
        let s = s.strip_prefix('(').unwrap_or(s);
        let digits = s.bytes().take_while(|c| c.is_ascii_digit()).count();
        let rest = if (1..=3).contains(&digits) {
            &s[digits..]
        } else if digits == 0 && s.len() > 3 {
            let mut chars = s.chars();
            match chars.next() {
                Some(c) if c.is_ascii_alphabetic() || ORDER.contains(c) || ('ㄱ'..='ㅎ').contains(&c) => {
                    chars.as_str()
                }
                _ => return false,
            }
        } else {
            return false;
        };
        let mut chars = rest.chars();
        matches!(chars.next(), Some('.' | ')')) && chars.next().is_none_or(|c| c == ' ')
    }

    // "다." at the start of a line is mostly the end of a sentence. It is an
    // item of a list if "나." is there above.
    fn ending(&self, i: usize) -> bool {
        let letter = |i: usize| {
            let mut c = self.start_of(&self.lines[i]).chars();
            let first = c.next()?;
            let at = ORDER.chars().position(|v| v == first)?;
            (c.next() == Some('.')).then_some(at)
        };
        let a = &self.lines[i - 1];
        let end = self.run((a.first + a.count - 1) as usize);
        match letter(i) {
            Some(n) if n > 0 && end.ends_with(hangul) => {
                !(i.saturating_sub(40)..i).any(|k| letter(k) == Some(n - 1))
            }
            _ => false,
        }
    }

    // Does line i go on with the paragraph of the line before?
    fn joined(&self, i: usize, left: i32, right: i32, body: i32) -> bool {
        let (a, b) = (&self.lines[i - 1], &self.lines[i]);
        let em = a.size.max(b.size);
        if self.code(b) && self.code(a) && !self.typed {
            return false;
        }
        if a.count > 1 && self.wide(a) || b.count > 1 && self.wide(b) || self.item(b) && !self.ending(i) {
            return false;
        }
        let first = self.start_of(b);
        let word = first.chars().take_while(|&c| c != ' ').count() as i32;
        let word = match first.chars().next() {
            Some(c) if cjk(c) => 1,
            _ => word.min(24),
        };
        let glyph = (b.end - b.u) / (b.chars as i32).max(1);
        if self.bold(a) != self.bold(b) || self.leader(a) {
            return false;
        }
        if a.size * 100 >= body * 118 {
            // A heading of some lines
            return true;
        }
        // A word divided at the end of a line, however short that is
        let end = self.run((a.first + a.count - 1) as usize).trim_end();
        let mut tail = end.chars().rev();
        let cut = matches!(tail.next(), Some('-' | SHY)) && tail.next().is_some_and(char::is_lowercase);
        if cut && first.starts_with(char::is_lowercase) && (b.u - a.u).abs() < em * 3 {
            return true;
        }
        if right - left < em * 9 || a.end + em / 4 + word * glyph < right - em {
            return false;
        }
        let shift = b.u - a.u;
        // An indented line starts a paragraph, except below of a list item
        // or in a hanging paragraph.
        shift < em * 4 / 5 || self.item(a)
    }
    fn pieces(&self, l: &Line) -> &[Run] {
        &self.runs[l.first as usize..(l.first + l.count) as usize]
    }
    fn code(&self, l: &Line) -> bool {
        self.pieces(l).iter().all(|r| r.fixed)
    }
    fn bold(&self, l: &Line) -> bool {
        self.pieces(l).iter().all(|r| r.bold)
    }
    // A line of a table of contents
    fn leader(&self, l: &Line) -> bool {
        (l.first..l.first + l.count).any(|i| {
            let s = self.run(i as usize);
            ["....", ". . .", "····", "……", "⋯⋯"].iter().any(|v| s.contains(v))
        })
    }
    fn trail(&self, l: &Line) -> bool {
        self.runs[(l.first + l.count - 1) as usize].trail
    }
    fn wide(&self, l: &Line) -> bool {
        self.pieces(l)
            .windows(2).any(|w| w[1].u - w[0].end > l.size * 2)
    }

    /// The text of the page. "# " marks headings, every paragraph ends with
    /// a line feed.
    pub fn finish(&mut self) -> &[u8] {
        self.close();
        self.gather(false);
        if self.jumbled() {
            self.sort();
            self.gather(true);
        }
        let body = self.body();
        // Program text keeps its lines, a typewritten page does not.
        let lines = &self.lines[..self.used];
        let fixed: u32 = lines.iter().filter(|l| self.code(l)).map(|l| l.chars).sum();
        self.typed = fixed * 5 > lines.iter().map(|l| l.chars).sum::<u32>() * 4;
        self.n = 0;
        let heavy: u32 = lines.iter().filter(|l| self.bold(l)).map(|l| l.chars).sum();
        let heavy = heavy * 3 > lines.iter().map(|l| l.chars).sum::<u32>();
        let trails = self.lines[..self.used]
            .iter()
            .filter(|l| self.trail(l))
            .count();
        // Hangul breaks anywhere. Many programs leave the space between two
        // words at the end of the line, then a line without one is cut inside
        // of a word.
        let exact = trails * 6 > self.used;
        let mut from = 0;
        while from < self.used {
            // Lines below each other with the same size and distance
            let a = self.lines[from];
            let (mut left, mut right) = (a.u, a.end);
            let mut to = from + 1;
            let mut step = 0;
            while to < self.used {
                let (p, l) = (self.lines[to - 1], self.lines[to]);
                let em = p.size.max(l.size);
                let down = p.v - l.v;
                if self.runs[p.first as usize].dir != self.runs[l.first as usize].dir
                    || (p.size - l.size).abs() * 8 > em
                    || down < em / 2
                    || down > em * 5 / 2
                    || down * 4 > step * 5 && step != 0
                    || l.u >= right
                    || l.end <= left
                {
                    break;
                }
                if down * 5 < step * 4 {
                    // Closer lines: the last one is the first of them.
                    to -= 1;
                    break;
                }
                step = if step == 0 { down } else { step };
                left = left.min(l.u);
                right = right.max(l.end);
                to += 1;
            }
            let large = a.size * 100 >= body * 118;
            // Bold lines on their own in a text that is not bold
            let strong = !heavy && a.size * 20 >= body * 19 && !self.wide(&a) && !self.leader(&a);
            let title = large
                && to - from <= 4
                && self.lines[from..to].iter().map(|l| l.chars).sum::<u32>() <= 160;
            for i in from..to {
                let l = self.lines[i];
                let title = title
                    || strong
                        && self.bold(&l)
                        && l.chars > 1
                        && l.chars < 60
                        && (i + 1 == to || !self.bold(&self.lines[i + 1]))
                        && (i == from || !self.bold(&self.lines[i - 1]));
                if i == from || !self.joined(i, left, right, body) {
                    while self.tail() == Some(' ') {
                        self.n -= 1;
                    }
                    if self.n > 0 && self.tail() != Some('\n') {
                        self.put('\n');
                    }
                    if title {
                        self.put('#');
                        self.put(' ');
                    }
                } else {
                    self.seam(&l, exact && !self.trail(&self.lines[i - 1]));
                }
                self.write(l);
            }
            from = to;
        }
        while matches!(self.tail(), Some(' ' | '\n')) {
            self.n -= 1;
        }
        self.put('\n');
        &self.out[..self.n]
    }
    // Between two lines of a paragraph.
    fn seam(&mut self, next: &Line, inside: bool) {
        let first = self.start_of(next).chars().next().unwrap_or(' ');
        while self.tail() == Some(' ') {
            self.n -= 1;
        }
        let last = self.tail().unwrap_or(' ');
        if last == SHY {
            self.n -= last.len_utf8();
            return;
        }
        if last == '-' && first.is_lowercase() {
            let at = self.n - 1;
            self.n = at;
            // "- " between words is not a hyphen.
            if self.tail().is_some_and(|c| c.is_lowercase()) {
                return;
            }
            self.n = at + 1;
        }
        if cjk(last) && cjk(first) || inside && hangul(last) && hangul(first) {
            return;
        }
        let start = self.start_of(next);
        let word = first_word(start);
        // One syllable and the end of the sentence
        let end = word.len() == 3 && start[3..].starts_with(['.', '?', '!', ',']);
        if hangul(last) && (end || PARTICLES.contains(&word)) {
            return;
        }
        self.put(' ');
    }
}

#[cfg(test)]
pub mod tests {
    use super::*;

    pub fn page(lines: &[(i32, i32, i32, &str)]) -> String {
        let mut t = unsafe { Box::<Text>::new_zeroed().assume_init() };
        t.start();
        for &(u, v, size, s) in lines {
            t.place(&Spot {
                u: u * 64,
                v: v * 64,
                size: size * 64,
                dir: 0,
                bold: false,
                fixed: false,
            });
            let mut x = u * 64;
            for c in s.chars() {
                x += size * if (c as u32) < 0x1000 { 32 } else { 64 };
                t.glyph(c as u32);
            }
            t.advance(x);
        }
        String::from_utf8(t.finish().to_vec()).unwrap()
    }

    #[test]
    fn paragraphs_words_and_headings() {
        // 10 point type, 5 points for a Latin letter.
        let text = page(&[
            (70, 700, 20, "Title here"),
            (70, 660, 10, "The first line of a para-"),
            (70, 648, 10, "graph is full, it goes on"),
            (70, 636, 10, "to the end."),
            (80, 624, 10, "The next one is in-"),
            (70, 612, 10, "dented and ends here."),
            (70, 590, 10, "• One"),
            (70, 578, 10, "• Two words"),
        ]);
        assert_eq!(
            text,
            "# Title here\nThe first line of a paragraph is full, it goes on to the end.\n\
             The next one is indented and ends here.\n• One\n• Two words\n"
        );
        // Pieces, fake bold, an exponent and a column.
        let text = page(&[
            (70, 700, 10, "ab"),
            (80, 700, 10, "cd"),
            (93, 700, 10, "ef"),
            (93, 700, 10, "ef"),
            (103, 704, 6, "2"),
            (200, 700, 10, "x"),
        ]);
        assert_eq!(text, "abcd ef2  x\n");
        let text = page(&[
            (70, 700, 10, "한글은 낱말이나 글자에서 줄을 바"),
            (70, 685, 10, "꾼다."),
            (70, 640, 10, "漢字文章在行末不加空格而繼續下"),
            (70, 625, 10, "去"),
            (70, 600, 10, "\u{1112}\u{1161}\u{11ab}\u{1100}\u{1173}\u{11af} \u{1d44e}\u{fb01}\u{2011}\u{f0b7}"),
        ]);
        assert_eq!(
            text,
            "한글은 낱말이나 글자에서 줄을 바 꾼다.\n漢字文章在行末不加空格而繼續下去\n한글 afi-\n"
        );
        // The end of a sentence is not an item of a list.
        let text = page(&[
            (70, 700, 10, "문장의 끝이 다음 줄로 넘어가 있"),
            (70, 685, 10, "다. 다음 문장이 또 이어지면 좋"),
            (70, 670, 10, "아요."),
            (70, 640, 10, "가. 처음 항목은 이 줄을 채우고"),
            (70, 625, 10, "나. 다음 항목도 이 줄을 채우고"),
            (70, 610, 10, "다. 셋째 항목"),
        ]);
        assert_eq!(
            text,
            "문장의 끝이 다음 줄로 넘어가 있다. 다음 문장이 또 이어지면 좋아요.\n\
             가. 처음 항목은 이 줄을 채우고\n나. 다음 항목도 이 줄을 채우고\n다. 셋째 항목\n"
        );
    }
}
