//! A bounded text reader. No DOM, scripts, external resources or DTD expansion.
//! Files and allocations stay on the C side of the storage boundary.
use core::{ffi::c_void, slice, str};

pub(crate) type Pump = Option<extern "C" fn() -> bool>;
pub(crate) type Link = unsafe extern "C" fn(*mut c_void, u32, *const u8, usize, *const u8, usize) -> bool;

fn eq(x: &[u8], y: &[u8]) -> bool {
    x.eq_ignore_ascii_case(y)
}

fn local(x: &[u8]) -> &[u8] {
    x.rsplit(|c| *c == b':').next().unwrap_or(x)
}

fn trim(mut s: &[u8]) -> &[u8] {
    while s.first().is_some_and(u8::is_ascii_whitespace) {
        s = &s[1..];
    }
    s
}
fn token(s: &[u8]) -> (&[u8], &[u8]) {
    let n = s
        .iter()
        .position(|v| v.is_ascii_whitespace() || matches!(*v, b'/' | b'=' | b'>'))
        .unwrap_or(s.len());
    (&s[..n], trim(&s[n..]))
}

pub(crate) struct Tag<'a> {
    pub name: &'a [u8],
    attrs: &'a [u8],
    pub end: bool,
    pub single: bool,
}
impl<'a> Tag<'a> {
    pub fn is(&self, s: &[u8]) -> bool {
        eq(self.name, s)
    }
    pub fn attr(&self, name: &[u8]) -> Option<&'a [u8]> {
        self.find(|key| eq(local(key), name))
    }
    /// An id with a prefix. Office parts have a plain id next to it.
    pub fn relation(&self) -> Option<&'a [u8]> {
        self.find(|key| key.len() > 3 && eq(&key[key.len() - 3..], b":id"))
    }
    fn find(&self, test: impl Fn(&[u8]) -> bool) -> Option<&'a [u8]> {
        let mut s = self.attrs;
        while !s.is_empty() {
            let (key, rest) = token(s);
            if key.is_empty() {
                break;
            }
            s = rest;
            if s.first() != Some(&b'=') {
                if test(key) {
                    return Some(b"");
                }
                continue;
            }
            s = trim(&s[1..]);
            let (&quote, rest) = s.split_first()?;
            let val = if matches!(quote, b'"' | b'\'') {
                let n = rest.iter().position(|c| *c == quote)?;
                s = trim(&rest[n + 1..]);
                &rest[..n]
            } else {
                let n = s
                    .iter()
                    .position(u8::is_ascii_whitespace)
                    .unwrap_or(s.len());
                let t = &s[..n];
                s = trim(&s[n..]);
                t
            };
            if test(key) {
                return Some(val);
            }
        }
        None
    }
}
pub(crate) enum Item<'a> {
    Text(&'a [u8]),
    Tag(Tag<'a>),
    Skip,
}

pub(crate) struct Parser<'a> {
    pub input: &'a [u8],
    check: usize,
    pub pump: Pump,
}

impl<'a> Parser<'a> {
    pub fn new(input: &'a [u8], pump: Pump) -> Self {
        Self {
            input,
            check: input.len(),
            pump,
        }
    }
    fn progress(&mut self) -> Option<()> {
        if self.check.saturating_sub(self.input.len()) >= 8192 {
            self.check = self.input.len();
            if self.pump.is_some_and(|f| !f()) {
                return None;
            }
        }
        Some(())
    }
    pub fn next(&mut self) -> Option<Item<'a>> {
        self.progress()?;
        let s = self.input;
        if !s.starts_with(b"<")
            || s.get(1)
                .is_none_or(|b| !(b.is_ascii_alphabetic() || matches!(b, b'!' | b'/' | b'?')))
        {
            let n = s[1..]
                .iter()
                .position(|c| *c == b'<')
                .map_or(s.len(), |v| v + 1);
            self.input = &s[n..];
            return Some(Item::Text(&s[..n]));
        }
        if s.starts_with(b"<!--") || s.starts_with(b"<![CDATA[") {
            let comment = s.starts_with(b"<!--");
            let body = &s[if comment { 4 } else { 9 }..];
            let marker = if comment { b"-->" } else { b"]]>" };
            let n = body.windows(3).position(|w| w == marker)?;
            self.input = &body[n + 3..];
            return Some(if comment {
                Item::Skip
            } else {
                Item::Text(&body[..n])
            });
        }
        let mut quote = 0;
        let n = s.iter().take(16384).position(|&c| {
            if quote != 0 {
                if c == quote {
                    quote = 0;
                }
            } else if c == b'>' {
                return true;
            } else if c == b'"' || c == b'\'' {
                quote = c;
            }
            false
        })?;
        self.input = &s[n + 1..];
        if matches!(s[1], b'!' | b'?') {
            return Some(Item::Skip);
        }
        let end = s[1] == b'/';
        let (name, attrs) = token(trim(&s[1 + end as usize..n]));
        if name.is_empty() {
            return Some(Item::Skip);
        }
        Some(Item::Tag(Tag {
            name: local(name),
            attrs,
            end,
            single: s[n - 1] == b'/',
        }))
    }

    // Skip raw text including '<' in JavaScript, without interpreting its tags.
    pub fn skip(&mut self, name: &[u8]) -> Option<()> {
        while !self.input.is_empty() {
            let i = self.input.iter().position(|b| *b == b'<')?;
            let s = &self.input[i..];
            self.input = &s[1..];
            self.progress()?;
            if s.starts_with(b"</") {
                let (key, rest) = token(trim(&s[2..]));
                if eq(local(key), name) && rest.starts_with(b">") {
                    self.input = &rest[1..];
                    return Some(());
                }
            }
        }
        None
    }
}

// Attribute slices are borrowed only for the duration of this callback.
// Root, manifest and spine are separate passes so item order is immaterial.
fn titles(data: &[u8], ctx: *mut c_void, call: Link, pump: Pump) -> Option<()> {
    let mut p = Parser::new(data, pump);
    let mut label = [0u8; 160];
    let mut out = Output::new(&mut label);
    let mut to = None;
    let mut text = false;
    let mut toc = false;
    while !p.input.is_empty() {
        let tag = match p.next()? {
            Item::Tag(tag) => tag,
            Item::Text(bytes) if text => {
                if out.n < 100 {
                    let mut cap = bytes.len().min(48);
                    while cap > 0 && cap < bytes.len() && bytes[cap] & 0xc0 == 0x80 {
                        cap -= 1;
                    }
                    out.text(&bytes[..cap], false, pump)?;
                }
                continue;
            }
            _ => continue,
        };
        if tag.is(b"nav") {
            toc = !tag.end
                && tag
                    .attr(b"type")
                    .is_none_or(|x| x.split(u8::is_ascii_whitespace).any(|s| eq(s, b"toc")));
        }
        if (toc && tag.is(b"a")) || tag.is(b"navLabel") {
            text = !tag.end;
            if text {
                out.n = 0;
                out.space = false;
                to = tag.attr(b"href");
                continue;
            }
        }
        if tag.is(b"content") && !tag.end {
            to = tag.attr(b"src");
        }
        if !text && out.n != 0 {
            if let Some(path) = to.take() {
                if path.len() <= 1536
                    && !unsafe { call(ctx, 5, out.buf.as_ptr(), out.n, path.as_ptr(), path.len()) }
                {
                    return None;
                }
                out.n = 0;
            }
        }
    }
    Some(())
}

fn links(data: &[u8], mode: u32, ctx: *mut c_void, call: Link, pump: Pump) -> Option<()> {
    if mode == 5 {
        return titles(data, ctx, call, pump);
    }
    let mut parser = Parser::new(data, pump);
    while !parser.input.is_empty() {
        let Item::Tag(t) = parser.next()? else {
            continue;
        };
        if t.end {
            continue;
        }
        let (key, path) = match mode {
            0 if t.is(b"rootfile") => (&b""[..], t.attr(b"full-path")?),
            1 if t.is(b"item") => {
                let path = t.attr(b"href")?;
                let nav = t
                    .attr(b"properties")
                    .is_some_and(|v| v.split(u8::is_ascii_whitespace).any(|s| eq(s, b"nav")));
                let ncx = t
                    .attr(b"media-type")
                    .is_some_and(|v| eq(v, b"application/x-dtbncx+xml"));
                if (nav || ncx)
                    && path.len() <= 1536
                    && !unsafe {
                        call(
                            ctx,
                            4,
                            path.as_ptr(),
                            nav as usize,
                            path.as_ptr(),
                            path.len(),
                        )
                    }
                {
                    return None;
                }
                (t.attr(b"id")?, path)
            }
            2 if t.is(b"itemref") => {
                if t.attr(b"linear").is_some_and(|x| eq(x, b"no")) {
                    continue;
                }
                (t.attr(b"idref")?, &b""[..])
            }
            3 if t.is(b"img") || t.is(b"image") => {
                let Some(src) = t.attr(b"src").or_else(|| t.attr(b"href")) else {
                    continue;
                };
                (&b""[..], src)
            }
            _ => continue,
        };
        if key.len() > 255 || path.len() > 1536 {
            continue;
        }
        if !unsafe {
            call(
                ctx,
                mode,
                key.as_ptr(),
                key.len(),
                path.as_ptr(),
                path.len(),
            )
        } {
            return None;
        }
        if mode == 0 || mode == 3 {
            break;
        }
    }
    Some(())
}

/// # Safety
/// data is readable for n bytes and callbacks cannot retain any pointer.
#[no_mangle]
pub unsafe extern "C" fn music_ebook_links(
    data: *const u8,
    n: usize,
    mode: u32,
    ctx: *mut c_void,
    call: Link,
    pump: Pump,
) -> bool {
    !data.is_null()
        && links(
            unsafe { slice::from_raw_parts(data, n) },
            mode,
            ctx,
            call,
            pump,
        )
        .is_some()
}

pub(crate) fn entity(b: &[u8]) -> Option<char> {
    Some(match b {
        b"amp" | b"AMP" => '&',
        b"lt" | b"LT" => '<',
        b"gt" | b"GT" => '>',
        b"quot" | b"QUOT" => '"',
        b"apos" => '\'',
        b"nbsp" | b"ensp" | b"emsp" | b"thinsp" => ' ',
        b"copy" => '©',
        b"reg" => '®',
        b"ndash" => '–',
        b"mdash" => '—',
        b"hellip" => '…',
        b"lsquo" => '‘',
        b"rsquo" => '’',
        b"ldquo" => '“',
        b"rdquo" => '”',
        b"laquo" => '«',
        b"raquo" => '»',
        b"bull" => '•',
        b"middot" => '·',
        b"times" => '×',
        b"eacute" => 'é',
        b"uuml" => 'ü',
        b"auml" => 'ä',
        b"ouml" => 'ö',
        b"szlig" => 'ß',
        _ => {
            let x = b.strip_prefix(b"#")?;
            let hex = matches!(x.first(), Some(b'x' | b'X'));
            let s = str::from_utf8(&x[hex as usize..]).ok()?;
            char::from_u32(u32::from_str_radix(s, if hex { 16 } else { 10 }).ok()?)?
        }
    })
}

/// Text written into a buffer of the C side. Without a buffer only the
/// length is counted.
pub(crate) struct Output<'a> {
    pub buf: &'a mut [u8],
    pub n: usize,
    pub space: bool,
    last: u8,
}

impl<'a> Output<'a> {
    pub fn new(buf: &'a mut [u8]) -> Self {
        Self {
            buf,
            n: 0,
            space: false,
            last: b'\n',
        }
    }
    pub fn raw(&mut self, bytes: &[u8]) -> Option<()> {
        if !self.buf.is_empty() {
            self.buf
                .get_mut(self.n..self.n + bytes.len())?
                .copy_from_slice(bytes);
        }
        self.n += bytes.len();
        self.last = *bytes.last().unwrap_or(&self.last);
        Some(())
    }
    /// Takes back everything after the start of a line.
    pub fn cut(&mut self, n: usize) {
        self.n = n;
        self.last = b'\n';
    }
    pub fn start(&self) -> bool {
        self.n == 0 || self.last == b'\n'
    }
    pub fn line(&mut self) -> Option<()> {
        self.space = false;
        if !self.start() {
            self.raw(b"\n")?;
        }
        Some(())
    }
    pub fn put(&mut self, c: char) -> Option<()> {
        if c <= ' ' || c == '\u{a0}' {
            self.space = !self.start();
            return Some(());
        }
        if self.space {
            if self.n != 0 && self.last != b' ' {
                self.raw(b" ")?;
            }
            self.space = false;
        }
        self.raw(c.encode_utf8(&mut [0; 4]).as_bytes())
    }
    pub fn text(&mut self, mut data: &[u8], pre: bool, pump: Pump) -> Option<()> {
        let mut check = data.len();
        while !data.is_empty() {
            if check - data.len() >= 8192 {
                check = data.len();
                if pump.is_some_and(|f| !f()) {
                    return None;
                }
            }
            if data[0] == b'&' {
                if let Some(n) = data.iter().take(14).position(|&c| c == b';') {
                    if let Some(c) = entity(&data[1..n]) {
                        self.put(c)?;
                        data = &data[n + 1..];
                        continue;
                    }
                }
            }
            let n = data
                .iter()
                .take(8192)
                .skip(1)
                .position(|&c| c == b'&')
                .map_or(data.len().min(8192), |i| i + 1);
            let mut k = n;
            while k > 0 && k < data.len() && (data[k] & 0xc0) == 0x80 {
                k -= 1;
            }
            if k == 0 {
                return None;
            }
            for c in str::from_utf8(&data[..k]).ok()?.chars() {
                if pre && c == '\n' {
                    self.line()?;
                } else {
                    self.put(c)?;
                }
            }
            data = &data[k..];
        }
        Some(())
    }
}

fn markup(data: &[u8], output: &mut Output<'_>, kind: u32, pump: Pump) -> Option<()> {
    let mut p = Parser::new(data.strip_prefix(b"\xef\xbb\xbf").unwrap_or(data), pump);
    let (mut pre, mut title, mut quote) = (false, false, false);
    while !p.input.is_empty() {
        let t = match p.next()? {
            Item::Tag(t) => t,
            Item::Skip => continue,
            Item::Text(text) => {
                if output.start() && !text.iter().all(u8::is_ascii_whitespace) {
                    if title {
                        output.raw(b"# ")?;
                    } else if quote {
                        output.raw(b"> ")?;
                    }
                }
                output.text(text, pre, pump)?;
                continue;
            }
        };
        if t.is(b"head")
            || t.is(b"script")
            || t.is(b"style")
            || t.is(b"binary")
            || t.is(b"noscript")
            || t.is(b"template")
            || t.is(b"iframe")
            || t.is(b"delText")
            || (kind == 4
                && (t.is(b"meta")
                    || t.is(b"styles")
                    || t.is(b"automatic-styles")
                    || t.is(b"master-styles")))
            || t.is(b"instrText")
            || (kind == 2 && t.is(b"description"))
            || (!t.single && t.attr(b"hidden").is_some())
        {
            if !t.end && !t.single {
                p.skip(t.name)?;
            }
            continue;
        }
        let heading = t.is(b"h")
            || (t.name.len() == 2
                && t.name[0].eq_ignore_ascii_case(&b'h')
                && matches!(t.name[1], b'1'..=b'6'))
            || (kind == 2 && (t.is(b"title") || t.is(b"subtitle")));
        if heading
            || [
                b"br".as_slice(),
                b"p",
                b"div",
                b"hr",
                b"section",
                b"article",
                b"blockquote",
                b"li",
                b"tr",
                b"pre",
                b"line-break",
                b"lineBreak",
                b"pagebreak",
                b"empty-line",
                b"v",
                b"stanza",
                b"cite",
                b"table-row",
            ]
            .iter()
            .any(|k| t.is(k))
        {
            output.line()?;
        }
        if t.is(b"pre") {
            pre = !t.end && !t.single;
        }
        if t.is(b"blockquote") || t.is(b"cite") {
            quote = !t.end && !t.single;
        }
        if heading {
            title = !t.end && !t.single;
        }
        if t.is(b"pStyle")
            && t.attr(b"val")
                .is_some_and(|s| s.get(..7).is_some_and(|h| eq(h, b"Heading")) || eq(s, b"Title"))
        {
            title = true;
        }
        if kind == 3 && t.is(b"p") && t.end {
            title = false;
        }
        if t.is(b"li") && !t.end {
            output.raw(b"- ")?;
        }
        if t.is(b"tab") || t.is(b"td") || t.is(b"table-cell") || t.is(b"s") {
            output.space = !output.start();
        }
    }
    Some(())
}

fn western(c: u8) -> char {
    const EXTRA: &[u16; 32] = &[
        0x20ac, 0xfffd, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160,
        0x2039, 0x152, 0xfffd, 0x17d, 0xfffd, 0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022,
        0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0xfffd, 0x17e, 0x178,
    ];
    if (128..160).contains(&c) {
        char::from_u32(EXTRA[(c - 128) as usize] as u32).unwrap_or('?')
    } else {
        c as char
    }
}

#[derive(Clone, Copy)]
struct Group {
    hidden: bool,
    uc: u8,
    korean: bool,
}

fn rtf(data: &[u8], out: &mut Output<'_>, cp: &[u16], pump: Pump) -> Option<()> {
    if !data.starts_with(b"{\\rtf") {
        return None;
    }
    let mut groups = [Group {
        hidden: false,
        uc: 1,
        korean: false,
    }; 48];
    let (mut depth, mut skip, mut lead, mut high) = (0usize, 0u8, 0u8, 0u32);
    let mut s = data;
    let mut check = data.len();
    while let Some((&byte, rest)) = s.split_first() {
        let mut c = byte;
        if check - s.len() > 8192 {
            check = s.len();
            if pump.is_some_and(|f| !f()) {
                return None;
            }
        }
        s = rest;
        match c {
            b'{' => {
                depth += 1;
                if depth >= groups.len() {
                    return None;
                }
                groups[depth] = groups[depth - 1];
                continue;
            }
            b'}' => {
                depth = depth.checked_sub(1)?;
                skip = 0;
                lead = 0;
                continue;
            }
            b'\r' | b'\n' => continue,
            b'\\' => {
                c = *s.first()?;
                s = &s[1..];
                match c {
                    b'*' => {
                        groups[depth].hidden = true;
                        continue;
                    }
                    b'\'' => {
                        c = u8::from_str_radix(str::from_utf8(s.get(..2)?).ok()?, 16).ok()?;
                        s = &s[2..];
                    }
                    b'~' => c = b' ',
                    b'{' | b'}' | b'\\' => (),
                    _ if c.is_ascii_alphabetic() => {
                        let n = s.iter().take_while(|b| b.is_ascii_alphabetic()).count();
                        let word = &rest[..1 + n];
                        s = &s[n..];
                        let neg = s.starts_with(b"-");
                        if neg {
                            s = &s[1..];
                        }
                        let k = s.iter().take_while(|b| b.is_ascii_digit()).count();
                        let mut value = 0i32;
                        if k != 0 {
                            value = str::from_utf8(&s[..k]).ok()?.parse().ok()?;
                        }
                        if neg {
                            value = -value;
                        }
                        s = &s[k..];
                        if s.starts_with(b" ") {
                            s = &s[1..];
                        }
                        let group = &mut groups[depth];
                        match word {
                            b"bin" => s = s.get(usize::try_from(value).ok()?..)?,
                            b"fonttbl" | b"colortbl" | b"stylesheet" | b"info" | b"pict"
                            | b"object" | b"fldinst" | b"header" | b"footer" | b"filetbl"
                            | b"listtable" | b"generator" => group.hidden = true,
                            b"uc" => group.uc = value.clamp(0, 32) as u8,
                            b"ansicpg" => group.korean = value == 949,
                            _ if group.hidden => (),
                            b"u" => {
                                let v = value as u16 as u32;
                                if (0xd800..=0xdbff).contains(&v) {
                                    high = v;
                                } else {
                                    let u = if high != 0 && (0xdc00..=0xdfff).contains(&v) {
                                        0x10000 + ((high - 0xd800) << 10) + v - 0xdc00
                                    } else {
                                        v
                                    };
                                    high = 0;
                                    out.put(char::from_u32(u).unwrap_or('�'))?;
                                }
                                skip = group.uc;
                            }
                            b"par" | b"line" | b"page" | b"row" => out.line()?,
                            b"tab" | b"cell" => out.put(' ')?,
                            b"emdash" => out.put('—')?,
                            b"endash" => out.put('–')?,
                            b"bullet" => out.put('•')?,
                            b"fs" if value >= 30 && out.start() => out.raw(b"# ")?,
                            _ => (),
                        }
                        continue;
                    }
                    _ => continue,
                }
            }
            _ => (),
        }
        if groups[depth].hidden || depth == 0 {
            continue;
        }
        if skip != 0 {
            skip -= 1;
            continue;
        }
        if lead != 0 {
            out.put(crate::tags::valid_pair(cp, lead, c).unwrap_or('�'))?;
            lead = 0;
        } else if c >= 128 && groups[depth].korean {
            lead = c;
        } else {
            out.put(western(c))?;
        }
    }
    (depth == 0).then_some(())
}

/// # Safety
/// Input and output are non-overlapping initialized buffers. cp points at
/// the shared 126x190 CP949 table. The caller retains no aliases during use.
#[no_mangle]
pub unsafe extern "C" fn music_ebook_text(
    src: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    kind: u32,
    cp: *const u16,
    pump: Pump,
) -> i32 {
    if src.is_null() || dst.is_null() || cp.is_null() || cap < 1 {
        return -1;
    }
    let data = unsafe { slice::from_raw_parts(src, n) };
    let buf = unsafe { slice::from_raw_parts_mut(dst, cap) };
    let mut w = Output::new(buf);
    let result = if kind == 5 {
        rtf(
            data,
            &mut w,
            unsafe { slice::from_raw_parts(cp, 126 * 190) },
            pump,
        )
    } else if kind == 6 {
        if cap <= n {
            return -1;
        }
        let mut ok = true;
        for (i, &c) in data.iter().enumerate() {
            if i % 8192 == 0 && pump.is_some_and(|f| !f()) {
                return -1;
            }
            if w.raw(western(c).encode_utf8(&mut [0; 4]).as_bytes())
                .is_none()
            {
                ok = false;
                break;
            }
        }
        if !ok {
            return -1;
        }
        // ISO-8859 style inputs have expanded here. Use the markup tokenizer
        // in a separate pass on the C side.
        Some(())
    } else {
        markup(data, &mut w, kind, pump)
    };
    if result.is_none() || w.n >= cap {
        return -1;
    }
    if w.n != 0 && w.buf[w.n - 1] == b'\n' {
        w.n -= 1;
    }
    w.buf[w.n] = 0;
    w.n as i32
}

fn be16(b: &[u8], off: usize) -> Option<usize> {
    Some(u16::from_be_bytes(b.get(off..off + 2)?.try_into().ok()?) as usize)
}
fn be32(b: &[u8], off: usize) -> Option<usize> {
    Some(u32::from_be_bytes(b.get(off..off + 4)?.try_into().ok()?) as usize)
}

fn palm_record(mut s: &[u8], flags: usize) -> Option<&[u8]> {
    // Extra blocks are length-prefixed in reverse at the end of a MOBI record.
    for _ in 0..(flags >> 1).count_ones() {
        let mut size = 0usize;
        let mut found = false;
        for (i, &b) in s.iter().rev().take(4).enumerate() {
            size |= ((b & 127) as usize) << (i * 7);
            if b & 128 != 0 {
                found = true;
                break;
            }
        }
        if !found || size == 0 {
            return None;
        }
        s = &s[..s.len().checked_sub(size)?];
    }
    if flags & 1 != 0 {
        let n = 1 + (*s.last()? as usize & 3);
        s = &s[..s.len().checked_sub(n)?];
    }
    Some(s)
}

fn palm_decode(mut src: &[u8], out: &mut Output<'_>) -> Option<()> {
    let start = out.n;
    while let Some((&c, r)) = src.split_first() {
        src = r;
        match c {
            1..=8 => {
                out.raw(src.get(..c as usize)?)?;
                src = &src[c as usize..];
            }
            0x80..=0xbf => {
                let pair = (((c & 63) as usize) << 8) | *src.first()? as usize;
                src = &src[1..];
                let distance = pair >> 3;
                if distance == 0 || distance > out.n - start {
                    return None;
                }
                for _ in 0..(pair & 7) + 3 {
                    let v = out.buf[out.n - distance];
                    out.raw(&[v])?;
                }
            }
            0xc0..=0xff => out.raw(&[b' ', c ^ 128])?,
            _ => out.raw(&[c])?,
        }
    }
    Some(())
}

// Palm databases often contain photographs much larger than the text.
// Keep the record directory and a single compressed record, then read only
// the text range and (for KF8) the primary markup flow descriptor.
fn palm(
    size: usize,
    mem: &mut [u8],
    out: &mut Output<'_>,
    pump: Pump,
    mut read: impl FnMut(usize, &mut [u8]) -> Option<()>,
) -> Option<u32> {
    let (entries, buf) = mem.split_at_mut(65536);
    read(0, &mut buf[..78])?;
    let mobi = match &buf[60..68] {
        b"BOOKMOBI" => true,
        b"TEXtREAd" => false,
        _ => return None,
    };
    let count = be16(buf, 76)?;
    if !(2..=8192).contains(&count) {
        return None;
    }
    read(78, &mut entries[..8 * count])?;
    let rec = |i: usize| {
        if i == count {
            Some(size)
        } else if i < count {
            be32(entries, i * 8)
        } else {
            None
        }
    };
    let first = rec(0)?;
    let head_len = rec(1)?.checked_sub(first)?;
    if first < 78 + 8 * count || head_len < 16 || rec(1)? > size {
        return None;
    }
    let header = &mut buf[..head_len.min(264)];
    read(first, header)?;
    let compression = be16(header, 0)?;
    let len = be32(header, 4)?;
    let n = be16(header, 8)?;
    if !(1..=2).contains(&compression)
        || len == 0
        || len >= out.buf.len()
        || n == 0
        || n >= count
        || be16(header, 12)? != 0
    {
        return None;
    }
    let mut body = len;
    let mut flags = 0;
    let mut mode = 1;
    if mobi {
        let m = header.get(16..)?;
        let bytes = be32(m, 4)?;
        let version = be32(m, 20)?;
        if bytes > head_len - 16 || bytes < 24 || !m.starts_with(b"MOBI") || version > 8 {
            return None;
        }
        mode = if be32(m, 12)? == 1252 { 3 } else { 2 };
        if bytes >= 228 {
            flags = be16(m, 226)?;
        }
        if version == 8 {
            // The remaining flows are style sheets, SVG and other assets.
            // Preserve source-order text, without recreating a fixed layout.
            let index = be32(m, 176)?;
            let flows = be32(m, 180)?;
            if flows > 1 {
                if index <= n || index >= count || flows > 65536 {
                    return None;
                }
                let fdst = rec(index)?;
                let bytes = rec(index + 1)?.checked_sub(fdst)?;
                if fdst < rec(n + 1)? || bytes < 12 + 8 * flows || rec(index + 1)? > size {
                    return None;
                }
                read(fdst, &mut buf[..20])?;
                if &buf[..4] != b"FDST"
                    || be32(buf, 4)? != 12
                    || be32(buf, 8)? != flows
                    || be32(buf, 12)? != 0
                {
                    return None;
                }
                body = be32(buf, 16)?;
                if body == 0 || body > len {
                    return None;
                }
            }
        }
    }
    for i in 1..=n {
        if pump.is_some_and(|f| !f()) {
            return None;
        }
        let off = rec(i)?;
        let end = rec(i + 1)?;
        if end > size || off >= end {
            return None;
        }
        let page = buf.get_mut(..end - off)?;
        read(off, page)?;
        let page = palm_record(page, flags)?;
        if compression == 1 {
            out.raw(page)?;
        } else {
            palm_decode(page, out)?;
        }
    }
    if out.n < len || out.n > len + 64 {
        return None;
    }
    out.n = body;
    Some(mode)
}

/// # Safety
/// The context and callback must remain live. The caller owns initialized
/// and mutually exclusive memory for 128 KiB of scratch space, cap bytes of
/// output, and a u32 result mode. No callbacks retain any of these slices.
#[no_mangle]
pub unsafe extern "C" fn music_palm_read(
    ctx: *mut c_void,
    read: unsafe extern "C" fn(*mut c_void, u32, *mut u8, usize) -> bool,
    size: u32,
    mem: *mut u8,
    dst: *mut u8,
    cap: usize,
    mode: *mut u32,
    pump: Pump,
) -> usize {
    if ctx.is_null() || mem.is_null() || dst.is_null() || mode.is_null() || size < 78 {
        return 0;
    }
    let memory = unsafe { slice::from_raw_parts_mut(mem, 131072) };
    let mut out = Output::new(unsafe { slice::from_raw_parts_mut(dst, cap) });
    let result = palm(size as usize, memory, &mut out, pump, |at, s| {
        unsafe { read(ctx, at as u32, s.as_mut_ptr(), s.len()) }.then_some(())
    });
    let Some(k) = result else {
        return 0;
    };
    unsafe {
        *mode = k;
    }
    out.buf[out.n] = 0;
    out.n
}

fn tcr(data: &[u8], out: &mut Output<'_>, table: &mut [u32], pump: Pump) -> Option<u32> {
    let mut pos = 9usize;
    for slot in table.iter_mut() {
        let len = *data.get(pos)? as usize;
        *slot = pos as u32;
        pos += len + 1;
    }
    // No stack-resident dictionary on ARM9.
    for (i, &code) in data.get(pos..)?.iter().enumerate() {
        if i % 1024 == 0 && pump.is_some_and(|f| !f()) {
            return None;
        }
        let at = table[code as usize] as usize;
        out.raw(data.get(at + 1..at + 1 + data[at] as usize)?)?;
    }
    Some(1)
}

/// # Safety
/// src and dst are initialized disjoint byte arrays of n and cap bytes.
/// dict points to 256 writable u32 values. The TCR result is plain text.
#[no_mangle]
pub unsafe extern "C" fn music_pocket_text(
    src: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    dict: *mut u32,
    mode: *mut u32,
    pump: Pump,
) -> usize {
    if src.is_null() || dst.is_null() || dict.is_null() || mode.is_null() {
        return 0;
    }
    let data = unsafe { slice::from_raw_parts(src, n) };
    let mut out = Output::new(unsafe { slice::from_raw_parts_mut(dst, cap) });
    let result = if data.starts_with(b"!!8-Bit!!") {
        tcr(
            data,
            &mut out,
            unsafe { slice::from_raw_parts_mut(dict, 256) },
            pump,
        )
    } else {
        None
    };
    let Some(k) = result else {
        return 0;
    };
    if out.n >= cap {
        return 0;
    }
    unsafe {
        *mode = k;
    }
    out.buf[out.n] = 0;
    out.n
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn markup_and_palm() {
        let mut buf = [0u8; 256];
        let mut w = Output::new(&mut buf);
        markup(
            br#"<head><script>if(a < b){}</script></head><h2>Star</h2>
            <!--not--><p> A &amp; &#xD55C; <b>DS</b></p><style>hidden</style>"#,
            &mut w,
            1,
            None,
        )
        .unwrap();
        assert_eq!(&w.buf[..w.n], "# Star\nA & 한 DS\n".as_bytes());
        w.n = 0;
        palm_decode(&[b'a', b'b', 0x80, 0x13, 0xd2], &mut w).unwrap();
        assert_eq!(&w.buf[..w.n], b"abababab R");
        assert!(palm_decode(&[0x80, 0x01], &mut w).is_none());
    }
    #[test]
    fn malformed_input() {
        let mut buf = [0u8; 16];
        let mut w = Output::new(&mut buf);
        for s in [b"abc<!--oops".as_slice(), b"<aa xyz='>", b"<script>"] {
            w.n = 0;
            assert_eq!(markup(s, &mut w, 1, None), None);
        }
        assert_eq!(markup(b"abcdefghijklmnopqrstuvwxyz", &mut w, 1, None), None);
    }
}
