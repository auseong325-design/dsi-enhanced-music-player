//! Markdown to laid out text (see table.rs): headings, nested lists, check
//! boxes, tables, code, quotations and rules. Marks for emphasis go, links
//! keep their text. One pass over the lines, with bounded looks ahead.
use crate::ebook::{entity, Output, Pump};
use crate::table::{units, Table, CODE, ITEM, RULE};

const LEVELS: usize = 6;
/// Source lines of at least this width were wrapped by an editor.
const WRAPPED: u32 = 56;
/// How far the end of a mark or link is looked for.
const REACH: usize = 1500;

#[derive(Clone, Copy)]
struct Line<'a> {
    text: &'a str,
    next: usize,
}

fn line_at(s: &str, at: usize) -> Line<'_> {
    let rest = &s[at..];
    match rest.find('\n') {
        Some(n) => Line {
            text: &rest[..n],
            next: at + n + 1,
        },
        None => Line {
            text: rest,
            next: s.len(),
        },
    }
}

/// Columns of white space at the start, and the rest of the line.
fn indent(s: &str) -> (usize, &str) {
    let mut n = 0;
    for (i, c) in s.char_indices() {
        match c {
            ' ' => n += 1,
            '\t' => n += 4 - n % 4,
            _ => return (n, &s[i..]),
        }
    }
    (n, "")
}

fn fence(s: &str) -> Option<(u8, usize)> {
    let c = *s.as_bytes().first()?;
    let n = s.bytes().take_while(|b| *b == c).count();
    (matches!(c, b'`' | b'~') && n >= 3 && !(c == b'`' && s[n..].contains('`'))).then_some((c, n))
}

fn rule(s: &str) -> bool {
    let Some(c) = s.bytes().next().filter(|c| b"-*_".contains(c)) else {
        return false;
    };
    s.bytes().all(|b| b == c || b == b' ') && s.bytes().filter(|b| *b == c).count() >= 3
}

fn heading(s: &str) -> Option<(usize, &str)> {
    let n = s.bytes().take_while(|b| *b == b'#').count();
    let rest = &s[n..];
    if !(1..=6).contains(&n) || !(rest.is_empty() || rest.starts_with([' ', '\t'])) {
        return None;
    }
    let rest = rest.trim();
    let bare = rest.trim_end_matches('#');
    Some((n, if bare.is_empty() || bare.ends_with(' ') { bare.trim() } else { rest }))
}

/// Length of a list mark with its space, and the number of a numbered one.
fn mark(s: &str) -> Option<(usize, usize)> {
    let b = s.as_bytes();
    let digits = b.iter().take(10).take_while(|c| c.is_ascii_digit()).count();
    let n = match b.get(digits)? {
        b'-' | b'*' | b'+' if digits == 0 => 1,
        b'.' | b')' if (1..10).contains(&digits) => digits + 1,
        _ => return None,
    };
    match b.get(n) {
        None => Some((n, digits)),
        Some(b' ' | b'\t') => Some((n + 1, digits)),
        _ => None,
    }
}

/// The line under a table heading: `| --- | :--: |`
fn ruler(s: &str) -> bool {
    let s = s.trim();
    s.contains('-')
        && s.contains(['|', ':'])
        && s.bytes().all(|b| b"-:| \t".contains(&b))
        && cells(s).all(|c| c.trim_matches(':').bytes().all(|b| b == b'-') && c.contains('-'))
}

fn cells(s: &str) -> impl Iterator<Item = &str> {
    let s = s.trim();
    let s = s.strip_prefix('|').unwrap_or(s);
    let mut rest = Some(match s.strip_suffix('|') {
        Some(t) if !t.ends_with('\\') => t,
        _ => s,
    });
    core::iter::from_fn(move || {
        let s = rest?;
        let (mut code, mut escaped) = (false, false);
        for (i, b) in s.bytes().enumerate() {
            match b {
                _ if escaped => escaped = false,
                b'\\' => escaped = true,
                b'`' => code = !code && s[i + 1..].contains('`'),
                b'|' if !code => {
                    rest = Some(&s[i + 1..]);
                    return Some(s[..i].trim());
                }
                _ => (),
            }
        }
        rest = None;
        Some(s.trim())
    })
}

/// Inline text. A put of '\n' asks for a new line.
struct Inline<'p> {
    put: &'p mut dyn FnMut(char) -> Option<()>,
    /// No closing bracket before this address
    open: usize,
    quoted: bool,
}

impl Inline<'_> {
    fn run(&mut self, s: &str, depth: u8) -> Option<()> {
        // Emphasis that waits for its end: mark and length
        let mut stack = [(0u8, 0usize); 8];
        let mut top = 0;
        let mut width = 0;
        let mut last = ' ';
        let mut i = 0;
        let b = s.as_bytes();
        while i < b.len() {
            let rest = &s[i..];
            let c = rest.chars().next()?;
            match c {
                '\\' if b.get(i + 1).is_some_and(u8::is_ascii_punctuation) => {
                    last = b[i + 1] as char;
                    (self.put)(last)?;
                    width += 1;
                    i += 2;
                    continue;
                }
                '`' => {
                    let n = rest.bytes().take_while(|b| *b == b'`').count();
                    if let Some(len) = ticks(&rest[n..], n) {
                        let code = &rest[n..n + len];
                        for c in code.trim().chars() {
                            (self.put)(if c == '\n' { ' ' } else { c })?;
                            width += units(c);
                        }
                        last = '`';
                        i += 2 * n + len;
                    } else {
                        for _ in 0..n {
                            (self.put)('`')?;
                        }
                        i += n;
                    }
                    continue;
                }
                '*' | '_' | '~' => {
                    let n = rest.bytes().take_while(|b| *b == c as u8).count();
                    let next = rest[n..].chars().next().unwrap_or(' ');
                    let (open, close) = (!next.is_whitespace(), !last.is_whitespace());
                    let word = c == '_' && last.is_alphanumeric() && next.is_alphanumeric();
                    if (c != '~' || n == 2) && !word && n <= 8 {
                        // Closing first: `**a**` ends at the second pair.
                        let mut left = n;
                        while close && top > 0 && left > 0 && stack[top - 1].0 == c as u8 {
                            let k = left.min(stack[top - 1].1);
                            stack[top - 1].1 -= k;
                            left -= k;
                            if stack[top - 1].1 == 0 {
                                top -= 1;
                            }
                        }
                        if left > 0 && open && top < stack.len() && ends(&rest[n..], c, left) {
                            stack[top] = (c as u8, left);
                            top += 1;
                            left = 0;
                        }
                        for _ in 0..left {
                            (self.put)(c)?;
                            width += 1;
                            last = c;
                        }
                    } else {
                        for _ in 0..n {
                            (self.put)(c)?;
                        }
                        width += n as u32;
                        last = c;
                    }
                    i += n;
                    continue;
                }
                '!' if b.get(i + 1) == Some(&b'[') && depth < 3 => {
                    if let Some((text, _, n)) = self.link(s, i + 1) {
                        (self.put)('[')?;
                        self.run(text, depth + 1)?;
                        (self.put)(']')?;
                        width += text.len() as u32 / 2;
                        last = ']';
                        i += 1 + n;
                        continue;
                    }
                }
                '[' if depth < 3 => {
                    if let Some((text, target, n)) = self.link(s, i) {
                        if let Some(note) = text.strip_prefix('^') {
                            (self.put)('[')?;
                            note.chars().try_for_each(&mut *self.put)?;
                            (self.put)(']')?;
                        } else if text.trim().is_empty() {
                            target.chars().try_for_each(&mut *self.put)?;
                        } else {
                            self.run(text, depth + 1)?;
                        }
                        width += text.len() as u32 / 2;
                        last = text.chars().next_back().unwrap_or(']');
                        i += n;
                        continue;
                    }
                }
                '<' => {
                    let end = rest.bytes().take(REACH).position(|b| b == b'>');
                    let next = b.get(i + 1).copied().unwrap_or(0);
                    if let Some(n) = end.filter(|_| next.is_ascii_alphabetic() || b"/!".contains(&next))
                    {
                        let tag = &rest[1..n];
                        let name = tag.bytes().take_while(u8::is_ascii_alphanumeric).count();
                        if tag[..name].eq_ignore_ascii_case("br") {
                            (self.put)('\n')?;
                            width = 0;
                            last = ' ';
                        } else if !tag.contains(' ') && (tag.contains("://") || tag.contains('@')) {
                            tag.chars().try_for_each(&mut *self.put)?;
                            width += n as u32;
                            last = 'a';
                        }
                        i += n + 1;
                        continue;
                    }
                }
                '&' => {
                    let end = rest.bytes().take(14).position(|b| b == b';');
                    if let Some((n, c)) = end.and_then(|n| Some((n, entity(&b[i + 1..i + n])?))) {
                        (self.put)(if c < ' ' { ' ' } else { c })?;
                        width += 1;
                        last = c;
                        i += n + 1;
                        continue;
                    }
                }
                '\n' => {
                    // The next line of a paragraph
                    let hard = s[..i].ends_with("  ") || last == '\\';
                    let mut next = rest[1..].trim_start_matches([' ', '\t']);
                    while let Some(t) = next.strip_prefix('>').filter(|_| self.quoted) {
                        next = t.trim_start_matches([' ', '\t']);
                    }
                    let first = next.chars().next().unwrap_or(' ');
                    if hard || width < WRAPPED {
                        (self.put)('\n')?;
                    } else if !(han(last) && han(first)) {
                        (self.put)(' ')?;
                    }
                    width = 0;
                    last = ' ';
                    i = b.len() - next.len();
                    continue;
                }
                '\\' if b.get(i + 1) == Some(&b'\n') => {
                    last = '\\';
                    i += 1;
                    continue;
                }
                _ => (),
            }
            (self.put)(c)?;
            width += units(c);
            last = c;
            i += c.len_utf8();
        }
        Some(())
    }

    /// Text and target of `[text](target)`, `[text][name]` or `[text]`
    /// at the bracket, and the length of it all.
    fn link<'s>(&mut self, s: &'s str, at: usize) -> Option<(&'s str, &'s str, usize)> {
        let b = &s.as_bytes()[at..];
        let place = b.as_ptr() as usize;
        if place < self.open {
            return None;
        }
        let mut level = 0;
        let mut end = 0;
        for (i, c) in b.iter().enumerate().take(REACH) {
            match c {
                b'[' => level += 1,
                b']' => {
                    level -= 1;
                    if level == 0 {
                        end = i;
                        break;
                    }
                }
                _ => (),
            }
        }
        if end == 0 {
            // Too many open brackets: do not look at all this again.
            self.open = place + b.len().min(REACH) / 2;
            return None;
        }
        let text = &s[at + 1..at + end];
        let note = text.starts_with('^') && text.len() > 1;
        match b.get(end + 1) {
            _ if note => Some((text, "", end + 1)),
            Some(b'(') => {
                let mut level = 0;
                let n = b[end + 1..].iter().take(REACH).position(|c| {
                    level += (*c == b'(') as i32 - (*c == b')') as i32;
                    level == 0
                })?;
                let target = s[at + end + 2..at + end + 1 + n].trim();
                let target = target.split([' ', '\n']).next().unwrap_or("");
                Some((text, target.trim_matches(['<', '>']), end + 2 + n))
            }
            Some(b'[') => {
                let n = b[end + 1..].iter().take(REACH).position(|c| *c == b']')?;
                Some((text, "", end + 2 + n))
            }
            _ => None,
        }
    }
}

fn han(c: char) -> bool {
    units(c) == 2 && !(0xac00..0xd7a4).contains(&(c as u32))
}

fn ticks(s: &str, n: usize) -> Option<usize> {
    let b = s.as_bytes();
    let mut i = 0;
    while i < b.len().min(REACH) {
        let k = b[i..].iter().take_while(|c| **c == b'`').count();
        if k == n {
            return Some(i);
        }
        i += k.max(1);
    }
    None
}

/// Is there an end for this emphasis?
fn ends(s: &str, mark: char, n: usize) -> bool {
    let b = s.as_bytes();
    let mark = mark as u8;
    let mut i = 1;
    let mut need = n;
    while i < b.len().min(REACH) {
        if b[i] == b'\\' {
            i += 2;
            continue;
        }
        if b[i] != mark {
            i += 1;
            continue;
        }
        let k = b[i..].iter().take_while(|c| **c == mark).count();
        let word = mark == b'_' && b.get(i + k).is_some_and(|c| c.is_ascii_alphanumeric() || *c >= 128);
        if !b[i - 1].is_ascii_whitespace() && !word {
            need = need.saturating_sub(k);
            if need == 0 {
                return true;
            }
        }
        i += k;
    }
    false
}

#[derive(Clone, Copy, PartialEq)]
enum Lead {
    Plain,
    Heading(usize),
    /// Level, and the mark still to be written: 0 none, 1 dot, 2 and 3 boxes
    Item(usize, u8),
}

struct Writer<'o, 'b> {
    out: &'o mut Output<'b>,
    quote: bool,
    lead: Lead,
    number: [u8; 10],
    /// An empty line belongs before the next block.
    gap: bool,
}

impl Writer<'_, '_> {
    fn open(&mut self) -> Option<()> {
        self.out.line()?;
        if self.gap && self.out.n != 0 {
            self.out.raw(b"\n")?;
        }
        self.gap = false;
        if self.quote {
            self.out.raw(b"> ")?;
        }
        Some(())
    }
    /// What stands at the start of a line of text
    fn begin(&mut self) -> Option<()> {
        self.open()?;
        match self.lead {
            Lead::Plain => Some(()),
            Lead::Heading(n) => {
                self.out.raw(&b"######"[..n])?;
                self.out.raw(b" ")
            }
            Lead::Item(level, mark) => {
                let digits = self.number.iter().take_while(|c| **c != 0).count();
                let first = if mark == 0 { b'a' } else { b'0' };
                self.out.raw(&[ITEM, first + level as u8])?;
                self.out.raw(match mark {
                    0 => &[],
                    2 => "□ ".as_bytes(),
                    3 => "▣ ".as_bytes(),
                    _ if digits > 0 => &self.number[..digits],
                    _ if level == 0 => "• ".as_bytes(),
                    _ => "◦ ".as_bytes(),
                })?;
                if mark == 1 && digits > 0 {
                    self.out.raw(b" ")?;
                }
                // Following lines of the entry stand below its text.
                self.lead = Lead::Item(level, 0);
                Some(())
            }
        }
    }
    fn put(&mut self, new: &mut bool, c: char) -> Option<()> {
        if c == '\n' {
            *new = true;
            self.out.space = false;
            return Some(());
        }
        if *new {
            if c.is_whitespace() {
                return Some(());
            }
            self.begin()?;
            *new = false;
        }
        self.out.put(c)
    }
    fn text(&mut self, s: &str) -> Option<()> {
        let mut new = true;
        let quoted = self.quote;
        let bare = matches!(self.lead, Lead::Item(_, m) if m != 0);
        Inline {
            put: &mut |c| self.put(&mut new, c),
            open: 0,
            quoted,
        }
        .run(s, 0)?;
        if new && bare && s.trim().is_empty() {
            self.begin()?;
        }
        Some(())
    }
}

/// Would this line end a paragraph?
fn breaks(s: &str, next: &str, quoted: bool, listed: bool) -> bool {
    let (n, t) = indent(s);
    t.is_empty()
        || (n < 4 && (fence(t).is_some() || heading(t).is_some() || rule(t)))
        || mark(t).is_some_and(|(len, digits)| {
            len < t.len() && (digits == 0 || listed || t.starts_with("1.") || t.starts_with("1)"))
        })
        || (t.starts_with('>') && !quoted)
        || t.starts_with("<!--")
        || (t.contains('|') && ruler(next))
}

fn unquote(s: &str) -> (bool, &str) {
    let (mut quoted, mut s) = (false, s);
    loop {
        let (n, t) = indent(s);
        match t.strip_prefix('>') {
            Some(t) if n < 4 => {
                quoted = true;
                s = t.strip_prefix(' ').unwrap_or(t);
            }
            _ => return (quoted, s),
        }
    }
}

pub fn lay(s: &str, out: &mut Output<'_>, pump: Pump) -> Option<()> {
    let mut w = Writer {
        out,
        quote: false,
        lead: Lead::Plain,
        number: [0; 10],
        gap: false,
    };
    // Where the text of the open list entries starts
    let mut lists = [0usize; LEVELS];
    let mut depth = 0;
    let mut code: Option<(u8, usize, usize)> = None;
    let (mut at, mut check) = (0, 0);
    // Settings at the head of the file
    let mut front = s.starts_with("---\n") && s[4..].find("\n---\n").is_some_and(|n| n < 4096);
    if front {
        at = 4;
    }
    while at < s.len() {
        if at - check >= 4096 {
            check = at;
            if pump.is_some_and(|f| !f()) {
                return None;
            }
        }
        let line = line_at(s, at);
        let (quoted, text) = if code.is_some() && !w.quote {
            (false, line.text)
        } else {
            unquote(line.text)
        };
        let (deep, body) = indent(text);
        if front {
            at = line.next;
            if text == "---" {
                front = false;
                w.gap = true;
            } else {
                w.open()?;
                w.out.raw(&[CODE])?;
                w.out.raw(text.as_bytes())?;
                w.out.raw(b"\n")?;
            }
            continue;
        }
        if let Some((c, n, column)) = code {
            if quoted || !w.quote {
                at = line.next;
                let end = body.trim_end();
                if deep < 4 + column && end.len() >= n && end.bytes().all(|b| b == c) {
                    code = None;
                    w.gap = false;
                    continue;
                }
                let mut cut = 0;
                while cut < column && text.as_bytes().get(cut) == Some(&b' ') {
                    cut += 1;
                }
                code_line(&mut w, &text[cut..])?;
                continue;
            }
            code = None;
        }
        if quoted != w.quote {
            depth = 0;
        }
        if body.trim_end().is_empty() {
            w.gap = true;
            at = line.next;
            continue;
        }
        let blank = w.gap;
        w.quote = quoted;
        while depth > 0 && deep < lists[depth - 1] && (blank || mark(body).is_some() || deep == 0) {
            depth -= 1;
        }
        let inside = if depth > 0 { lists[depth - 1] } else { 0 };
        let deep = deep.saturating_sub(inside);
        w.lead = match depth {
            0 => Lead::Plain,
            n => Lead::Item(n - 1, 0),
        };
        if body.starts_with("<!--") {
            // Nothing of a comment is shown.
            let from = s.len() - s[at..].len() + (line.text.len() - body.len());
            at = match s[from..].find("-->") {
                Some(n) => from + n + 3,
                None => line.next,
            };
            if s[at..].starts_with('\n') {
                at += 1;
            }
            continue;
        }
        if deep >= 4 {
            code_line(&mut w, &text[text.len() - body.len()..])?;
            at = line.next;
            continue;
        }
        if let Some((c, n)) = fence(body) {
            code = Some((c, n, deep + inside));
            at = line.next;
            continue;
        }
        if let Some((n, title)) = heading(body) {
            w.lead = Lead::Heading(n);
            if w.out.n != 0 && !w.gap {
                w.gap = !w.out.start() || w.gap;
            }
            w.text(title)?;
            at = line.next;
            continue;
        }
        if rule(body) {
            w.gap = false;
            w.open()?;
            w.out.raw(&[RULE, b'\n'])?;
            at = line.next;
            continue;
        }
        let next = line_at(s, line.next);
        if body.contains('|') && ruler(unquote(next.text).1) {
            at = table(&mut w, s, at, pump)?;
            continue;
        }
        if let Some((len, digits)) = mark(body) {
            let mut item = &body[len..];
            let level = depth.min(LEVELS - 1);
            // The text may be indented further, but five are code.
            let more = item.len() - item.trim_start_matches(' ').len();
            let more = if more < 4 { more } else { 0 };
            item = &item[more..];
            lists[level] = inside + deep + len + more;
            depth = level + 1;
            w.number = [0; 10];
            w.number[..digits].copy_from_slice(&body.as_bytes()[..digits]);
            if digits > 0 && digits < 10 {
                w.number[digits] = b'.';
            }
            let mut sign = 1;
            if let Some(rest) = item.strip_prefix('[') {
                let done = rest.starts_with(['x', 'X']);
                if (done || rest.starts_with(' ')) && rest[1..].starts_with("] ") {
                    sign = 2 + done as u8;
                    item = &rest[3..];
                }
            }
            w.lead = Lead::Item(level, sign);
            let start = at + line.text.len() - item.len();
            if fence(item).is_some() || heading(item).is_some() || mark(item).is_some_and(|m| m.0 < item.len()) {
                // Another block in the same line: the mark alone, then that.
                w.begin()?;
                let title = heading(item).map_or(item, |h| h.1);
                if let Some((c, n)) = fence(item) {
                    code = Some((c, n, lists[level]));
                } else {
                    title.chars().try_for_each(|c| w.out.put(c))?;
                }
                at = line.next;
                continue;
            }
            at = paragraph(&mut w, s, start, line.next)?;
            continue;
        }
        // Definitions of links are not text.
        if body.starts_with('[') && depth == 0 {
            if let Some((name, rest)) = body[1..].split_once("]:") {
                if let Some(note) = name.strip_prefix('^') {
                    w.open()?;
                    w.out.raw(b"[")?;
                    w.out.raw(note.as_bytes())?;
                    w.out.raw(b"] ")?;
                    let mut last = false;
                    Inline {
                        put: &mut |c| {
                            last = c == '\n';
                            w.out.put(c)
                        },
                        open: 0,
                        quoted: false,
                    }
                    .run(rest.trim(), 0)?;
                    at = line.next;
                    continue;
                }
                if !name.contains(']') {
                    at = line.next;
                    continue;
                }
            }
        }
        // A title underlined with = or -
        let under = unquote(next.text).1.trim();
        if !under.is_empty() && (under.bytes().all(|b| b == b'=') || under.bytes().all(|b| b == b'-'))
        {
            w.lead = Lead::Heading(if under.starts_with('=') { 1 } else { 2 });
            w.gap |= !w.out.start();
            w.text(body.trim())?;
            at = next.next;
            continue;
        }
        let start = at + line.text.len() - body.len();
        at = paragraph(&mut w, s, start, line.next)?;
    }
    w.out.line()
}

fn code_line(w: &mut Writer<'_, '_>, text: &str) -> Option<()> {
    w.open()?;
    w.out.raw(&[CODE])?;
    let mut n = 0;
    for part in text.trim_end().split_inclusive('\t') {
        let bare = part.strip_suffix('\t').unwrap_or(part);
        w.out.raw(bare.as_bytes())?;
        n += bare.len();
        if bare.len() < part.len() {
            w.out.raw(&b"    "[n % 4..])?;
            n = 0;
        }
    }
    w.out.raw(b"\n")
}

/// Text up to the next block. Returns where that starts.
fn paragraph(w: &mut Writer<'_, '_>, s: &str, start: usize, mut next: usize) -> Option<usize> {
    let mut end = next;
    let listed = matches!(w.lead, Lead::Item(..));
    while next < s.len() && next - start < 1 << 16 {
        let line = line_at(s, next);
        let (quoted, text) = unquote(line.text);
        let after = line_at(s, line.next).text;
        if breaks(if w.quote { text } else { line.text }, unquote(after).1, w.quote, listed)
            || (quoted && !w.quote)
        {
            break;
        }
        next = line.next;
        end = next;
    }
    let text = s[start..end].trim_end_matches('\n');
    w.text(text)?;
    Some(end)
}

fn table(w: &mut Writer<'_, '_>, s: &str, mut at: usize, pump: Pump) -> Option<usize> {
    w.out.line()?;
    if w.gap && w.out.n != 0 {
        w.out.raw(b"\n")?;
    }
    w.gap = false;
    let mut t = Table::new(w.out, true)?;
    let mut row = 0;
    let mut check = at;
    while at < s.len() {
        let line = line_at(s, at);
        let text = unquote(line.text).1;
        if row > 1 && !text.contains('|') {
            break;
        }
        if at - check >= 4096 {
            check = at;
            if pump.is_some_and(|f| !f()) {
                return None;
            }
        }
        at = line.next;
        row += 1;
        if row == 2 {
            for (i, c) in cells(text).enumerate() {
                let side = match (c.starts_with(':'), c.ends_with(':')) {
                    (true, true) => b'c',
                    (false, true) => b'r',
                    (true, false) => b'l',
                    _ => 0,
                };
                t.align(i, side);
            }
            continue;
        }
        if row > 1 {
            t.row(w.out)?;
        }
        for (i, c) in cells(text).enumerate() {
            if i > 0 {
                t.cell(w.out)?;
            }
            Inline {
                put: &mut |c| t.put(w.out, c),
                open: 0,
                quoted: false,
            }
            .run(c, 1)?;
        }
    }
    t.end(w.out)?;
    Some(at)
}

#[cfg(test)]
mod tests {
    use crate::table::tests::lay;

    fn md(s: &str) -> std::string::String {
        lay(s, 0)
    }

    #[test]
    fn blocks() {
        assert_eq!(
            md("# Title #\n\nText **bold** and *slanted* `co*de*`.\n## Next\ntext\n"),
            "# Title\n\nText bold and slanted co*de*.\n\n## Next\ntext\n"
        );
        assert_eq!(md("Title\n===\nSub\n---\n***\n"), "# Title\n\n## Sub\n<hr>\n");
        assert_eq!(
            md("- one\n- two\n  - deep\n    1. more\n- [ ] open\n- [x] done\n\nend"),
            "<0>• one\n<0>• two\n<1>◦ deep\n<2>1. more\n<0>□ open\n<0>▣ done\n\nend\n"
        );
        assert_eq!(
            md("1. one\n\n   again\n2. two\n10. ten"),
            "<0>1. one\n\n<a>again\n<0>2. two\n<0>10. ten\n"
        );
        assert_eq!(
            md("```c\nint a;\n\n  b *c*;\n```\n    indented\n"),
            "<c>int a;\n<c>\n<c>  b *c*;\n<c>indented\n"
        );
// A line without its mark still belongs to the quotation.
        assert_eq!(
            md("> a\n> b\n>\n> - c\nd\n\ne\n"),
            "> a\n> b\n\n> \x060• c\n> \x06ad\n\ne\n"
        );
        assert_eq!(md("<!-- no\nshow -->\na<br>b &amp; c<b>d</b>\n"), "a\nb & cd\n");
    }

    #[test]
    fn inline() {
        assert_eq!(md("a * b * c, 2*3*4, snake_case_name, __init__\n"), "a * b * c, 234, snake_case_name, init\n");
        assert_eq!(md("[text](http://a.b/c_(d) \"t\") ![pic](x.png) <http://q.r> [n][1] [^2]\n"), "text [pic] http://q.r n [2]\n");
        assert_eq!(md("\\*no\\* ***both*** ~~old~~ [ ] [x\n"), "*no* both old [ ] [x\n");
        assert_eq!(md("[1]: http://x.y\n[^2]: a *note*\n"), "[2] a note\n");
        // Lines wrapped by an editor are joined, short ones are kept.
        let long = "word ".repeat(13);
        assert_eq!(md(&std::format!("{}\nend\nshort\nlines\n", long.trim())), std::format!("{}end\nshort\nlines\n", long));
    }

    #[test]
    fn tables() {
        assert_eq!(
            md("a\n\n| 이름 | *No* |\n|---|:-:|\n| 가 | 1 \\| 2 |\n| `x|y` | |\n\nb"),
            "a\n\n<4l 5c>이름|No\n<r>가|1 || 2\n<r>x||y|\n\nb\n".replace("1 || 2", "1 | 2").replace("x||y", "x|y")
        );
        assert_eq!(md("a|b\n-|-\n1|2\nend"), "<1r 1r>a|b\n<r>1|2\nend\n");
        assert_eq!(md("no | table\nhere\n"), "no | table\nhere\n");
    }

    #[test]
    fn noise() {
        // No input may panic, hang or give raw codes at the wrong place.
        let words = ["# ", "- ", "> ", "|", "---", "```", "\n", "\n\n", "[", "](", ")", "*", "**", "_", "`", "<", ">", "&", ";", "가", " ", "    ", "1. ", "a", "\\", "!", ":", "<!--", "=", "[x] "];
        let mut seed = 1u32;
        for _ in 0..4000 {
            let mut s = std::string::String::new();
            for _ in 0..40 {
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                s += words[(seed >> 16) as usize % words.len()];
            }
            md(&s);
            lay(&s, 1);
        }
        for w in words {
            md(&w.repeat(20000));
        }
    }
}
