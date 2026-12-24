//! Film subtitles: SAMI, SubRip, SubStation Alpha and WebVTT.
//! One pass over the file fills one block of the caller: text grows up from
//! its start, cue records grow down from its end. When the pass is over the
//! cues are sorted, given their ends and moved next to the text.
use crate::tags;
use core::{char, slice};

const MAX_FILE: usize = 2 * 1024 * 1024;
const MAX_CUES: usize = (1 << 17) - 1;
const LANGS: usize = 8;
const NAME: usize = 24;
const CLASS: usize = 16;
const CUE_TEXT: usize = 480;
const BLANK: u32 = 0x00ff_ffff; // The text of a cue that only ends the last one
const LATEST: u32 = 360_000_000; // 100 hours
const RECORD: usize = size_of::<Cue>();

const SAMI: i32 = 0;
const SUBRIP: i32 = 1;
const ASS: i32 = 2;
const WEBVTT: i32 = 3;

type Pump = Option<extern "C" fn()>;

#[repr(C)]
#[derive(Clone, Copy)]
struct Cue {
    start: u32,
    end: u32,
    text: u32, // language << 24 | offset
}

impl Cue {
    fn key(&self) -> u64 {
        u64::from(self.text >> 24) << 56
            | u64::from(self.start) << 24
            | u64::from(self.text & BLANK)
    }
}

#[repr(C)]
struct Info {
    cues: u32,  // Number of cues in all languages
    table: u32, // Byte offset of the first one
    count: u32, // Languages with at least one cue
    first: [u32; LANGS + 1],
    name: [[u8; NAME]; LANGS],
    code: [u8; LANGS], // 1 Korean, 2 English, 0 others
}

#[derive(Clone, Copy)]
struct Language {
    class: [u8; CLASS],
    name: [u8; NAME],
    code: u8,
}

#[derive(Clone, Copy, PartialEq, Debug)]
enum Encoding {
    Utf8,
    Cp949,
    Latin,
    Utf16Le,
    Utf16Be,
}

// Bytes 0x80 to 0x9f of Windows-1252. The other bytes equal Unicode.
const LATIN: [u16; 32] = [
    0x20ac, 0x3f, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039,
    0x152, 0x3f, 0x17d, 0x3f, 0x3f, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc,
    0x2122, 0x161, 0x203a, 0x153, 0x3f, 0x17e, 0x178,
];

fn utf8(raw: &[u8]) -> Option<(char, usize)> {
    let n = match raw.first()? {
        0xc2..=0xdf => 2,
        0xe0..=0xef => 3,
        0xf0..=0xf4 => 4,
        _ => return None,
    };
    let s = core::str::from_utf8(raw.get(..n)?).ok()?;
    Some((s.chars().next()?, n))
}

struct Source<'a> {
    raw: &'a [u8],
    at: usize,
    encoding: Encoding,
    cp: &'a [u16],
}

impl Source<'_> {
    // Every line end reads as '\n', every damaged character as '?'.
    fn next(&mut self) -> Option<char> {
        if matches!(self.encoding, Encoding::Utf16Le | Encoding::Utf16Be) {
            return self.utf16();
        }
        let a = *self.raw.get(self.at)?;
        self.at += 1;
        if a < 0x80 {
            if a == b'\r' {
                if self.raw.get(self.at) == Some(&b'\n') {
                    self.at += 1;
                }
                return Some('\n');
            }
            return Some(a as char);
        }
        let rest = &self.raw[self.at - 1..];
        match self.encoding {
            Encoding::Utf8 => {
                if let Some((c, n)) = utf8(rest) {
                    self.at += n - 1;
                    return Some(c);
                }
            }
            Encoding::Cp949 => {
                if let Some(c) = rest.get(1).and_then(|&b| tags::valid_pair(self.cp, a, b)) {
                    self.at += 1;
                    return Some(c);
                }
            }
            _ if a < 0xa0 => return char::from_u32(u32::from(LATIN[a as usize - 0x80])),
            _ => return Some(a as char),
        }
        Some('?')
    }

    fn unit(&self, at: usize) -> Option<u32> {
        let pair = [*self.raw.get(at)?, *self.raw.get(at + 1)?];
        Some(u32::from(if self.encoding == Encoding::Utf16Le {
            u16::from_le_bytes(pair)
        } else {
            u16::from_be_bytes(pair)
        }))
    }

    fn utf16(&mut self) -> Option<char> {
        let a = self.unit(self.at)?;
        self.at += 2;
        if a == 13 {
            if self.unit(self.at) == Some(10) {
                self.at += 2;
            }
            return Some('\n');
        }
        if (0xd800..0xdc00).contains(&a) {
            if let Some(b) = self.unit(self.at).filter(|b| (0xdc00..0xe000).contains(b)) {
                self.at += 2;
                return char::from_u32(0x10000 + ((a - 0xd800) << 10) + (b - 0xdc00));
            }
        }
        Some(char::from_u32(a).unwrap_or('?'))
    }

    // Judge by the first 2048 characters above ASCII. A few damaged ones must
    // not turn a whole file into the wrong script. Other text rarely passes
    // for UTF-8, so that takes fewer good ones.
    fn detect(&mut self, pump: Pump) {
        let raw = self.raw;
        (self.encoding, self.at) = match raw {
            [0xef, 0xbb, 0xbf, ..] => (Encoding::Utf8, 3),
            [0xff, 0xfe, ..] => (Encoding::Utf16Le, 2),
            [0xfe, 0xff, ..] => (Encoding::Utf16Be, 2),
            _ => {
                let head = &raw[..raw.len().min(256)];
                let zeros = |side: usize| {
                    let hits = head.iter().skip(side).step_by(2).filter(|b| **b == 0);
                    head.len() >= 8 && hits.count() * 4 > head.len()
                };
                if zeros(1) {
                    (Encoding::Utf16Le, 0)
                } else if zeros(0) {
                    (Encoding::Utf16Be, 0)
                } else if self.plausible(2, pump, |s| utf8(s).map(|v| v.1)) {
                    (Encoding::Utf8, 0)
                } else if self.plausible(8, pump, |s| {
                    s.get(1)
                        .and_then(|&b| tags::valid_pair(self.cp, s[0], b))
                        .map(|_| 2)
                }) {
                    (Encoding::Cp949, 0)
                } else {
                    (Encoding::Latin, 0)
                }
            }
        };
    }

    fn plausible(&self, odds: u32, pump: Pump, decode: impl Fn(&[u8]) -> Option<usize>) -> bool {
        let (mut at, mut good, mut bad) = (0, 0u32, 0u32);
        while good + bad < 2048 && at < self.raw.len() {
            let end = self.raw.len().min(at + 16384);
            let Some(n) = self.raw[at..end].iter().position(|&b| b >= 0x80) else {
                at = end;
                if let Some(pump) = pump {
                    pump();
                }
                continue;
            };
            at += n;
            if let Some(n) = decode(&self.raw[at..]) {
                good += 1;
                at += n;
            } else {
                bad += 1;
                at += 1;
            }
        }
        bad == 0 || good > bad * odds
    }
}

#[derive(Default)]
struct Tag {
    name: [u8; 8],
    close: bool,
    start: Option<u32>,
    end: Option<u32>,
    class: [u8; CLASS],
}

impl Tag {
    fn is(&self, name: &[u8]) -> bool {
        self.name.starts_with(name) && self.name.get(name.len()).is_none_or(|&b| b == 0)
    }
}

struct Parser<'a> {
    src: Source<'a>,
    kind: i32,
    out: &'a mut [u8],
    used: usize, // Text bytes. Still counted when the block is full
    begin: usize,
    cues: usize,
    full: bool,
    space: bool,
    line: bool,
    comments: bool,
    langs: [Language; LANGS],
    count: usize,
    pump: Pump,
    pumped: usize,
}

fn before(c: Option<char>, stop: &str) -> bool {
    c.is_some_and(|c| c != '\n' && !stop.contains(c))
}

fn language_code(s: &[u8]) -> u8 {
    match s.get(..2) {
        Some(b"ko" | b"kr") => 1,
        Some(b"en" | b"eg" | b"us" | b"uk") => 2,
        _ => 0,
    }
}

impl Parser<'_> {
    fn tick(&mut self) {
        if self.src.at.wrapping_sub(self.pumped) >= 2048 {
            self.pumped = self.src.at;
            if let Some(pump) = self.pump {
                pump();
            }
        }
    }

    fn peek(&mut self) -> Option<char> {
        let at = self.src.at;
        let c = self.src.next();
        self.src.at = at;
        c
    }

    fn push(&mut self, c: char) {
        let n = c.len_utf8();
        let end = self.used + n;
        if !self.full && end + self.cues * RECORD <= self.out.len() {
            c.encode_utf8(&mut self.out[self.used..end]);
        } else {
            self.full = true;
        }
        self.used = end;
    }

    // Text of the open cue: single spaces, no empty lines, no blank ends and
    // none of the invisible marks that a bitmap font would show as a box.
    fn put(&mut self, c: char) {
        match c as u32 {
            10 => self.line = true,
            0..=32 | 0xa0 | 0x3000 => self.space = true,
            0x7f..=0x9f | 0x200b..=0x200f | 0x2028..=0x202e | 0x2060..=0x206f | 0xfe00..=0xfe0f
            | 0xfeff => {}
            _ => {
                let len = self.used - self.begin;
                if len + 8 > CUE_TEXT {
                    return;
                }
                if len > 0 && self.line {
                    self.push('\n');
                } else if len > 0 && self.space {
                    self.push(' ');
                }
                self.line = false;
                self.space = false;
                self.push(c);
            }
        }
    }

    fn drop_text(&mut self) {
        self.used = self.begin;
        self.line = false;
        self.space = false;
    }

    // Close the open cue. An empty one is kept only to end the one before it.
    fn cue(&mut self, start: u32, end: u32, lang: usize) {
        let offset = if self.used == self.begin {
            BLANK
        } else {
            self.push('\0');
            self.begin as u32
        };
        self.begin = self.used;
        self.drop_text();
        if self.cues == MAX_CUES {
            return;
        }
        self.cues += 1;
        let size = self.cues * RECORD;
        if self.full || self.used + size > self.out.len() {
            self.full = true;
            return;
        }
        let at = self.out.len() - size;
        for (i, v) in [start, end, (lang as u32) << 24 | offset]
            .into_iter()
            .enumerate()
        {
            self.out[at + 4 * i..at + 4 * i + 4].copy_from_slice(&v.to_ne_bytes());
        }
    }

    fn skip_line(&mut self) {
        while before(self.src.next(), "") {}
    }

    fn skip_spaces(&mut self) {
        while matches!(self.peek(), Some(' ' | '\t')) {
            self.src.next();
        }
    }

    // An ASCII name in lower case. The rest of a longer one is dropped.
    fn word(&mut self, out: &mut [u8]) -> usize {
        let mut n = 0;
        loop {
            let at = self.src.at;
            match self.src.next() {
                Some(c) if c.is_ascii_alphanumeric() || c == '_' || c == '-' => {
                    if n < out.len() {
                        out[n] = c.to_ascii_lowercase() as u8;
                        n += 1;
                    }
                }
                _ => {
                    self.src.at = at;
                    return n;
                }
            }
        }
    }

    fn number(&mut self) -> Option<(u32, u32)> {
        let (mut value, mut digits) = (0u32, 0);
        loop {
            let at = self.src.at;
            let Some(d) = self.src.next().and_then(|c| c.to_digit(10)) else {
                self.src.at = at;
                return (digits > 0).then_some((value, digits));
            };
            value = value.saturating_mul(10).saturating_add(d);
            digits += 1;
        }
    }

    // What follows a '<'. None: it was ordinary text.
    fn tag(&mut self) -> Option<Tag> {
        self.tick();
        let mut tag = Tag::default();
        let start = self.src.at;
        match self.peek() {
            Some('!') => {
                self.src.next();
                self.comment();
                return Some(tag);
            }
            Some('?') => {}
            Some('0'..='9') if self.kind == WEBVTT => {}
            Some('/') => {
                self.src.next();
                tag.close = true;
            }
            _ => {}
        }
        if !self.peek().is_some_and(|c| {
            c.is_ascii_alphabetic() || c == '?' || (self.kind == WEBVTT && c.is_ascii_digit())
        }) {
            self.src.at = start;
            return None;
        }
        self.word(&mut tag.name);
        // Text of the next line belongs to the film when '>' was forgotten.
        let mut line = None;
        loop {
            let at = self.src.at;
            match self.src.next() {
                Some('>') => return Some(tag),
                Some('<') | None => {
                    self.src.at = line.unwrap_or(at);
                    return Some(tag);
                }
                Some('\n') => line = line.or(Some(at)),
                Some(c) if c.is_ascii_alphabetic() => {
                    self.src.at = at;
                    self.attribute(&mut tag);
                }
                _ => {}
            }
        }
    }

    fn attribute(&mut self, tag: &mut Tag) {
        let mut key = [0; 6];
        let n = self.word(&mut key);
        self.skip_spaces();
        if self.peek() != Some('=') {
            return;
        }
        self.src.next();
        while matches!(self.peek(), Some(' ' | '"' | '\'')) {
            self.src.next();
        }
        match &key[..n] {
            b"start" => tag.start = self.number().map(|v| v.0),
            b"end" => tag.end = self.number().map(|v| v.0),
            b"class" => {
                self.word(&mut tag.class);
            }
            _ => while self.peek().is_some_and(|c| !" \t\n\"'<>".contains(c)) {
                self.src.next();
            },
        }
    }

    // After "<!". A comment without an end is skipped like any other tag.
    fn comment(&mut self) {
        let start = self.src.at;
        if self.comments && self.src.next() == Some('-') && self.src.next() == Some('-') {
            let mut dashes = 0;
            while let Some(c) = self.src.next() {
                if c == '>' && dashes >= 2 {
                    return;
                }
                dashes = if c == '-' { dashes + 1 } else { 0 };
                if c == '\n' {
                    self.tick();
                }
            }
            self.comments = false; // Do not search the rest again and again
        }
        self.src.at = start;
        loop {
            let at = self.src.at;
            match self.src.next() {
                Some('>') | None => return,
                Some('<' | '\n') => {
                    self.src.at = at;
                    return;
                }
                _ => {}
            }
        }
    }

    // After '&'. The semicolon is often missing behind nbsp.
    fn entity(&mut self) {
        const NAMES: [(&[u8], char); 16] = [
            (b"nbsp", ' '),
            (b"amp", '&'),
            (b"lt", '<'),
            (b"gt", '>'),
            (b"quot", '"'),
            (b"apos", '\''),
            (b"hellip", '…'),
            (b"middot", '·'),
            (b"ldquo", '“'),
            (b"rdquo", '”'),
            (b"lsquo", '‘'),
            (b"rsquo", '’'),
            (b"ndash", '–'),
            (b"mdash", '—'),
            (b"lrm", '\u{200e}'),
            (b"rlm", '\u{200f}'),
        ];
        let start = self.src.at;
        if self.peek() == Some('#') {
            self.src.next();
            let mut value = 0u32;
            let hex = matches!(self.peek(), Some('x' | 'X'));
            if hex {
                self.src.next();
            }
            let mut digits = 0;
            loop {
                let at = self.src.at;
                match self.src.next().and_then(|c| c.to_digit(if hex { 16 } else { 10 })) {
                    Some(d) if digits < 7 => {
                        value = value * if hex { 16 } else { 10 } + d;
                        digits += 1;
                    }
                    _ => {
                        self.src.at = at;
                        break;
                    }
                }
            }
            if digits > 0 {
                if self.peek() == Some(';') {
                    self.src.next();
                }
                self.put(char::from_u32(value).filter(|&c| c != '\0').unwrap_or(' '));
                return;
            }
        } else {
            let mut name = [0; 8];
            let n = self.word(&mut name);
            let ended = self.peek() == Some(';');
            for (key, c) in NAMES {
                if if ended { name[..n] == *key } else { key == b"nbsp" && name.starts_with(key) } {
                    self.src.at = start;
                    for _ in 0..key.len() + usize::from(ended) {
                        self.src.next();
                    }
                    self.put(c);
                    return;
                }
            }
        }
        self.src.at = start;
        self.put('&');
    }

    fn language(&mut self, class: &[u8; CLASS]) -> usize {
        if let Some(i) = self.langs[..self.count].iter().position(|l| l.class == *class) {
            return i;
        }
        if self.count == LANGS {
            return LANGS - 1;
        }
        let mut name = [0; NAME];
        for (a, b) in name.iter_mut().zip(class) {
            *a = b.to_ascii_uppercase();
        }
        self.langs[self.count] = Language {
            class: *class,
            name,
            code: language_code(class),
        };
        self.count += 1;
        self.count - 1
    }

    // .KRCC { Name: Korean; lang: ko-KR; SAMIType: CC; }
    fn style(&mut self) {
        let mut class = [0; CLASS];
        let mut block = false;
        loop {
            let at = self.src.at;
            let Some(c) = self.src.next() else { return };
            match c {
                '<' if self.peek() != Some('!') => {
                    self.src.at = at;
                    return;
                }
                '{' => block = true,
                '}' => {
                    block = false;
                    class = [0; CLASS];
                }
                '.' if !block => {
                    class = [0; CLASS];
                    self.word(&mut class);
                }
                c if block && class[0] != 0 && c.is_ascii_alphabetic() => {
                    self.src.at = at;
                    let mut key = [0; 6];
                    let n = self.word(&mut key);
                    self.skip_spaces();
                    if self.peek() == Some(':') {
                        self.src.next();
                        self.property(&key[..n], &class);
                    }
                }
                _ => {}
            }
        }
    }

    fn property(&mut self, key: &[u8], class: &[u8; CLASS]) {
        let mut value = [0; NAME];
        let mut n = 0;
        while self.peek().is_some_and(|c| !";}<\n".contains(c)) {
            let Some(c) = self.src.next() else { break };
            let blank = c <= ' ' || c == '"' || c == '\'';
            if blank && n == 0 {
                continue;
            }
            let c = if blank { ' ' } else { c };
            if n + c.len_utf8() < NAME {
                n += c.encode_utf8(&mut value[n..]).len();
            }
        }
        while n > 0 && value[n - 1] == b' ' {
            n -= 1;
            value[n] = 0;
        }
        if n == 0 {
            return;
        }
        if key == b"name" {
            let i = self.language(class);
            self.langs[i].name = value;
        } else if key == b"lang" {
            value.make_ascii_lowercase();
            let i = self.language(class);
            self.langs[i].code = language_code(&value);
        }
    }

    fn sami(&mut self) {
        let mut time = None; // Start and end of the open SYNC
        let mut lang = None; // The open paragraph: language, class was given
        let mut last = 0;
        while let Some(c) = self.src.next() {
            match c {
                '<' => {
                    let Some(tag) = self.tag() else {
                        if time.is_some() {
                            self.put('<');
                        }
                        continue;
                    };
                    if tag.is(b"br") {
                        self.put('\n');
                    } else if tag.is(b"sync") && !tag.close {
                        self.paragraph(time, lang, last);
                        time = tag
                            .start
                            .filter(|&v| v < LATEST)
                            .map(|v| (v, tag.end.unwrap_or(0).min(LATEST)));
                        lang = None;
                    } else if tag.is(b"p") && !tag.close {
                        let named = tag.class[0] != 0;
                        let id = if named { self.language(&tag.class) } else { last };
                        if lang.is_some_and(|l: (usize, bool)| l.0 == id) {
                            self.put('\n'); // Another speaker
                        } else if lang.is_some() || self.used > self.begin {
                            self.paragraph(time, lang, last);
                        }
                        lang = Some((id, named));
                        last = id;
                    } else if tag.is(b"style") && !tag.close {
                        self.style();
                    } else if (tag.is(b"body") || tag.is(b"sami")) && tag.close {
                        self.paragraph(time, lang, last);
                        time = None;
                        lang = None;
                    }
                }
                '\n' => {
                    self.tick();
                    self.put(' ');
                }
                _ if time.is_none() => {}
                '&' => self.entity(),
                c => self.put(c),
            }
        }
        self.paragraph(time, lang, last);
    }

    fn paragraph(&mut self, time: Option<(u32, u32)>, lang: Option<(usize, bool)>, last: usize) {
        let Some((start, end)) = time else {
            self.drop_text();
            return;
        };
        match lang {
            Some((id, true)) => self.cue(start, end, id),
            _ if self.used > self.begin => self.cue(start, end, lang.map_or(last, |l| l.0)),
            _ => (0..self.count.max(1)).for_each(|id| self.cue(start, 0, id)),
        }
    }

    // [hours:]minutes:seconds[.fraction]
    fn stamp(&mut self) -> Option<u32> {
        self.skip_spaces();
        let early = self.peek() == Some('-');
        if early {
            self.src.next();
        }
        let mut total = self.number()?.0;
        let mut groups = 1;
        while self.peek() == Some(':') && groups < 3 {
            self.src.next();
            total = total.checked_mul(60)?.checked_add(self.number()?.0)?;
            groups += 1;
        }
        let mut ms = 0;
        if self.peek().is_some_and(|c| c == '.' || c == ':' || (c == ',' && self.kind != ASS)) {
            let at = self.src.at;
            self.src.next();
            if let Some((v, digits)) = self.number() {
                ms = match digits {
                    1 => v * 100,
                    2 => v * 10,
                    3 => v,
                    _ => 0,
                };
            } else {
                self.src.at = at; // The comma between two fields
            }
        }
        let ms = total.checked_mul(1000)?.checked_add(ms)?;
        (groups > 1 && ms < LATEST).then_some(if early { 0 } else { ms })
    }

    // 00:01:02,345 --> 00:01:04,000. The rest of the line is layout.
    fn timing(&mut self) -> Option<(u32, u32)> {
        let at = self.src.at;
        let mut both = || {
            let start = self.stamp()?;
            self.skip_spaces();
            let mut arrow = false;
            while let Some(c @ ('-' | '>' | '=' | ' ')) = self.peek() {
                arrow |= c == '>';
                self.src.next();
            }
            let end = if arrow { self.stamp()? } else { return None };
            Some((start, if end > start { end } else { start + 3000 }))
        };
        let found = both();
        if found.is_some() {
            self.skip_line();
        } else {
            self.src.at = at;
        }
        found
    }

    // A counter is a line of digits above a time.
    fn counter(&mut self) -> bool {
        let at = self.src.at;
        self.skip_spaces();
        let mut found = self.number().is_some();
        self.skip_spaces();
        found = found && matches!(self.src.next(), Some('\n') | None);
        while found && self.peek() == Some('\n') {
            self.src.next();
        }
        let next = self.src.at;
        found = found && (self.timing().is_some() || self.peek().is_none());
        self.src.at = if found { next } else { at };
        found
    }

    fn timed(&mut self) {
        let mut open = None;
        while self.peek().is_some() {
            self.tick();
            if let Some(time) = self.timing() {
                self.close(&mut open);
                open = Some(time);
            } else if open.is_none() {
                self.skip_line();
            } else if self.kind == WEBVTT && self.peek() == Some('\n') {
                self.src.next();
                self.close(&mut open);
            } else if self.kind == WEBVTT || !self.counter() {
                self.text_line();
                self.skip_line();
                self.put('\n');
            }
        }
        self.close(&mut open);
    }

    fn close(&mut self, open: &mut Option<(u32, u32)>) {
        if let Some((start, end)) = open.take() {
            if self.used > self.begin {
                self.cue(start, end, 0);
            }
        }
        self.drop_text();
    }

    // {\an8} and the like. Drawings between {\p1} and {\p0} are not text.
    fn braces(&mut self, hidden: &mut bool) -> bool {
        let start = self.src.at;
        if self.kind != ASS && self.peek() != Some('\\') {
            return false;
        }
        let mut draw = *hidden;
        while let Some(c) = self.src.next() {
            match c {
                '}' => {
                    *hidden = draw;
                    return true;
                }
                '\n' => break,
                '\\' if self.kind == ASS && self.peek() == Some('p') => {
                    self.src.next();
                    if let Some((scale, _)) = self.number() {
                        draw = scale > 0;
                    }
                }
                _ => {}
            }
        }
        self.src.at = start;
        false
    }

    // The text of a line without its markup. Stops in front of the line end.
    fn text_line(&mut self) {
        const TAGS: [&[u8]; 12] = [
            b"i", b"b", b"u", b"s", b"c", b"v", b"font", b"ruby", b"rt", b"span", b"em", b"strong",
        ];
        let ass = self.kind == ASS;
        let mut hidden = false;
        loop {
            let line_end = self.src.at;
            let Some(c) = self.src.next() else { return };
            let at = self.src.at;
            match c {
                '\n' => {
                    self.src.at = line_end;
                    return;
                }
                '{' if self.braces(&mut hidden) => {}
                _ if hidden => {}
                '<' if !ass => match self.tag() {
                    Some(tag) if tag.is(b"br") => self.put('\n'),
                    Some(tag) if self.kind == WEBVTT || TAGS.iter().any(|t| tag.is(t)) => {}
                    _ => {
                        self.src.at = at;
                        self.put('<');
                    }
                },
                '&' if !ass => self.entity(),
                '\\' if ass => match self.src.next() {
                    Some('N') => self.put('\n'),
                    Some('n' | 'h') => self.put(' '),
                    _ => {
                        self.src.at = at;
                        self.put('\\');
                    }
                },
                c => self.put(c),
            }
        }
    }

    fn next_field(&mut self) -> bool {
        loop {
            let at = self.src.at;
            match self.src.next() {
                Some(',') => return true,
                Some('\n') | None => {
                    self.src.at = at;
                    return false;
                }
                _ => {}
            }
        }
    }

    fn script(&mut self) {
        let mut order = [1, 2, 9]; // Start, End, Text
        while self.peek().is_some() {
            self.tick();
            let mut key = [0; 9];
            let n = self.word(&mut key);
            if self.peek() == Some(':') {
                self.src.next();
                match &key[..n] {
                    b"format" => order = self.fields().unwrap_or(order),
                    b"dialogue" => self.dialogue(&order),
                    _ => {}
                }
            }
            self.skip_line();
        }
    }

    fn fields(&mut self) -> Option<[usize; 3]> {
        let mut order = [usize::MAX; 3];
        for i in 0..32 {
            self.skip_spaces();
            let mut name = [0; 6];
            let n = self.word(&mut name);
            match &name[..n] {
                b"start" => order[0] = i,
                b"end" => order[1] = i,
                b"text" => order[2] = i,
                _ => {}
            }
            if !self.next_field() {
                break;
            }
        }
        (order[0] < order[2] && order[1] < order[2] && order[2] < 32).then_some(order)
    }

    fn dialogue(&mut self, order: &[usize; 3]) {
        let mut time = [None; 2];
        for i in 0..order[2] {
            if i == order[0] || i == order[1] {
                time[usize::from(i == order[1])] = self.stamp();
            }
            if !self.next_field() {
                return;
            }
        }
        let [Some(start), Some(end)] = time else { return };
        self.text_line();
        self.close(&mut (end > start).then_some((start, end)));
    }

    fn finish(&mut self, info: &mut Info) -> i32 {
        self.drop_text();
        let table = self.used.next_multiple_of(4);
        let total = table + self.cues * RECORD;
        if self.full || total > self.out.len() {
            return -(total as i32) - 8;
        }
        let at = self.out.len() - self.cues * RECORD;
        // The caller's block is 4-byte aligned and its size a multiple of 4.
        let cues = unsafe {
            slice::from_raw_parts_mut(self.out[at..].as_mut_ptr().cast::<Cue>(), self.cues)
        };
        cues.reverse();
        sort(cues, self.pump);
        if let Some(pump) = self.pump {
            pump();
        }
        close_ends(cues);
        let mut counts = [0u32; LANGS];
        let mut kept = 0;
        for i in 0..cues.len() {
            let c = cues[i];
            if c.text & BLANK != BLANK && c.end > c.start {
                counts[(c.text >> 24) as usize] += 1;
                cues[kept] = c;
                kept += 1;
            }
        }
        self.out.copy_within(at..at + kept * RECORD, table);
        info.cues = kept as u32;
        info.table = table as u32;
        info.count = 0;
        info.first = [0; LANGS + 1];
        let mut sum = 0;
        for (lang, &n) in self.langs.iter().zip(&counts).filter(|(_, n)| **n > 0) {
            let i = info.count as usize;
            sum += n;
            info.name[i] = lang.name;
            info.code[i] = lang.code;
            info.first[i + 1] = sum;
            info.count += 1;
        }
        (table + kept * RECORD) as i32
    }
}

fn sift(cues: &mut [Cue], mut root: usize) {
    while root < cues.len() / 2 {
        let mut child = root * 2 + 1;
        if child + 1 < cues.len() && cues[child].key() < cues[child + 1].key() {
            child += 1;
        }
        if cues[root].key() >= cues[child].key() {
            break;
        }
        cues.swap(root, child);
        root = child;
    }
}

// Most files are in order already. Heapsort needs no stack for the others.
fn sort(cues: &mut [Cue], pump: Pump) {
    if cues.is_sorted_by_key(Cue::key) {
        return;
    }
    let tick = |i: usize| {
        if i % 256 == 0 {
            if let Some(pump) = pump {
                pump();
            }
        }
    };
    for i in (0..cues.len() / 2).rev() {
        sift(cues, i);
        tick(i);
    }
    for end in (1..cues.len()).rev() {
        cues.swap(0, end);
        sift(&mut cues[..end], 0);
        tick(end);
    }
}

// A SAMI cue lasts until the next one of its language. A short overlap of
// two others is careless timing. It would only make the lines jump.
fn close_ends(cues: &mut [Cue]) {
    let mut group = (u32::MAX, 0);
    let mut next = None;
    for c in cues.iter_mut().rev() {
        let this = (c.text >> 24, c.start);
        if this != group {
            next = (this.0 == group.0).then_some(group.1);
            group = this;
        }
        if c.end == 0 {
            c.end = next.unwrap_or(c.start + 10_000);
        } else if let Some(next) = next.filter(|&n| c.end > n && c.end - n < 300) {
            c.end = next;
        }
    }
}

/// Returns the bytes used in the block, 0 when there is nothing to show, or
/// minus the size that a second try needs.
/// # Safety
/// src holds n bytes. out is an aligned block of cap bytes apart from src, or
/// NULL with cap 0. cp points at the shared 126x190 table, info is writable.
/// The optional pump may refill music and must not touch any of them.
#[no_mangle]
unsafe extern "C" fn music_subtitle(
    src: *const u8,
    n: usize,
    kind: i32,
    out: *mut u8,
    cap: usize,
    cp: *const u16,
    info: *mut Info,
    pump: Pump,
) -> i32 {
    if src.is_null()
        || cp.is_null()
        || info.is_null()
        || n == 0
        || n > MAX_FILE
        || !(SAMI..=WEBVTT).contains(&kind)
        || (out.is_null() && cap != 0)
        || out as usize % 4 != 0
        || cap > 4 * MAX_FILE
    {
        return 0;
    }
    let raw = unsafe { slice::from_raw_parts(src, n) };
    let block: &mut [u8] = if out.is_null() {
        &mut []
    } else {
        unsafe { slice::from_raw_parts_mut(out, cap & !3) }
    };
    let mut p = Parser {
        src: Source {
            raw,
            at: 0,
            encoding: Encoding::Utf8,
            cp: unsafe { slice::from_raw_parts(cp, 126 * 190) },
        },
        kind,
        out: block,
        used: 0,
        begin: 0,
        cues: 0,
        full: false,
        space: false,
        line: false,
        comments: true,
        langs: [Language {
            class: [0; CLASS],
            name: [0; NAME],
            code: 0,
        }; LANGS],
        count: 0,
        pump,
        pumped: 0,
    };
    p.src.detect(pump);
    // The first characters say more than the extension.
    while p.peek().is_some_and(|c| c <= ' ' || c == '\u{feff}') {
        p.src.next();
    }
    let at = p.src.at;
    let mut head = [0; 6];
    let first = p.peek();
    let word = p.word(&mut head);
    p.src.at = at;
    p.kind = match first {
        Some('<') => SAMI,
        Some('[') if kind != SAMI => ASS,
        Some('0'..='9') if kind != WEBVTT => SUBRIP,
        _ if head[..word] == b"webvtt"[..] => WEBVTT,
        _ => kind,
    };
    match p.kind {
        SAMI => p.sami(),
        ASS => p.script(),
        _ => p.timed(),
    }
    p.finish(unsafe { &mut *info })
}
