//! One line at a time, no allocation or recursion into other playlists.
use crate::tags;
use core::{ffi::CStr, slice, str};

#[repr(C)]
struct Line {
    text: [u8; 512],
    a: u32,
    b: u32,
}

fn media(name: &str) -> bool {
    crate::formats::playable(name.as_bytes())
}

// Canonicalize in the output buffer. Only local FAT / SD drives are valid.
// Reject a path that would escape a volume, alias a URI or get truncated.
fn path(out: &mut [u8], dir: &str, name: &str) -> bool {
    let slash = |c| c == '/' || c == '\\';
    let (base, tail) = if let Some((drive, part)) = name.split_once(':') {
        if !part.starts_with(slash) {
            return false;
        }
        if drive.eq_ignore_ascii_case("sd") {
            ("sd:/", part)
        } else if drive.eq_ignore_ascii_case("fat") {
            ("fat:/", part)
        } else {
            return false;
        }
    } else if name.starts_with(slash) {
        let Some(i) = dir.find('/') else {
            return false;
        };
        (&dir[..=i], name)
    } else {
        (dir, name)
    };
    if !base.ends_with('/') || base.len() >= out.len() || tail.ends_with(slash) || !media(tail) {
        return false;
    }
    // Song numbers of containers are written by our own lists ("a.nsf*3").
    let song = crate::formats::split(tail.as_bytes()).0.len();
    let (tail, song) = tail.split_at(song);
    let root = base.find('/').unwrap_or(0) + 1;
    let mut n = base.len();
    out[..n].copy_from_slice(base.as_bytes());
    for part in tail.split(slash) {
        if part.is_empty() || part == "." {
            continue;
        }
        if part == ".." {
            if n <= root {
                return false;
            }
            n = out[..n - 1]
                .iter()
                .rposition(|b| *b == b'/')
                .map_or(0, |i| i + 1);
            if n < root {
                return false;
            }
            continue;
        }
        if part.len() > 255
            || part.ends_with([' ', '.'])
            || part
                .chars()
                .any(|c| c.is_control() || ":?*\"<>|".contains(c))
            || n + part.len() >= out.len()
        {
            return false;
        }
        out[n..n + part.len()].copy_from_slice(part.as_bytes());
        n += part.len();
        out[n] = b'/';
        n += 1;
    }
    if n <= root || n + song.len() > out.len() {
        return false;
    }
    out[n - 1..n - 1 + song.len()].copy_from_slice(song.as_bytes());
    out[n - 1 + song.len()] = 0;
    true
}

fn word(s: &str) -> (&str, &str) {
    s.split_once([' ', '\t'])
        .map_or((s, ""), |(a, b)| (a, b.trim_start()))
}

fn unquote(s: &str) -> Option<&str> {
    if let Some(tail) = s.strip_prefix('"') {
        tail.split_once('"').map(|(name, _)| name)
    } else {
        Some(s)
    }
}

fn cue_time(s: &str) -> Option<u32> {
    let mut it = s.split(':');
    let m = it.next()?.parse::<u32>().ok()?;
    let s = it.next()?.parse::<u32>().ok()?;
    let f = it.next()?.parse::<u32>().ok()?;
    if s >= 60 || f >= 75 || it.next().is_some() {
        return None;
    }
    m.checked_mul(4500)?.checked_add(s * 75 + f)
}

// The value of an attribute, still with its character references.
fn attribute<'a>(tag: &'a str, key: &str) -> Option<&'a str> {
    let mut rest = tag.split_once(char::is_whitespace)?.1;
    loop {
        let (name, tail) = rest.split_once('=')?;
        let tail = tail.trim_start();
        let (value, next) = match tail.chars().next()? {
            q @ ('"' | '\'') => tail[1..].split_once(q)?,
            _ => tail.split_once(char::is_whitespace).unwrap_or((tail, "")),
        };
        if name.trim().eq_ignore_ascii_case(key) {
            return Some(value);
        }
        rest = next;
    }
}

fn unescape<'a>(s: &str, out: &'a mut [u8]) -> Option<&'a str> {
    let mut n = 0;
    let mut rest = s;
    while let Some(c) = rest.chars().next() {
        let known = rest.split_once(';').filter(|v| c == '&' && v.0.len() < 10);
        let known = known.and_then(|(name, tail)| {
            let c = match &name[1..] {
                "amp" => '&',
                "lt" => '<',
                "gt" => '>',
                "quot" => '"',
                "apos" => '\'',
                name => {
                    let v = name.strip_prefix('#')?;
                    let v = match v.strip_prefix(['x', 'X']) {
                        Some(hex) => u32::from_str_radix(hex, 16),
                        None => v.parse(),
                    };
                    char::from_u32(v.ok()?).filter(|&c| c != '\0')?
                }
            };
            Some((c, tail))
        });
        let (c, tail) = known.unwrap_or((c, &rest[c.len_utf8()..]));
        if n + c.len_utf8() > out.len() {
            return None;
        }
        n += c.encode_utf8(&mut out[n..]).len();
        rest = tail;
    }
    str::from_utf8(&out[..n]).ok()
}

impl Line {
    // s is what lies between two '>': "title</title" or " <media src=...".
    fn markup(&mut self, s: &str, dir: &str, format: i32, spare: &mut [u8]) -> i32 {
        let Some((text, tag)) = s.rsplit_once('<') else {
            return 11;
        };
        let name = tag.split([' ', '\t', '\r', '\n']).next().unwrap_or("");
        let is = |key: &str| name.eq_ignore_ascii_case(key);
        let (value, kind) = if format & 15 == 3 {
            if !is("media") {
                return 11;
            }
            let (key, kind) = match format >> 4 {
                3 => ("trackTitle", 2),
                2 => ("trackArtist", 3),
                1 => ("albumTitle", 4),
                _ => ("src", 1),
            };
            (attribute(tag, key), kind)
        } else if is("entry") {
            return 10;
        } else if is("/title") {
            (Some(text), 2)
        } else if is("/author") {
            (Some(text), 3)
        } else if is("ref") {
            (attribute(tag, "href"), 1)
        } else {
            return 0;
        };
        let value = value.and_then(|v| unescape(v.trim(), spare));
        match value {
            Some(v) if kind != 1 => self.label(v, kind),
            Some(v) if path(&mut self.text, dir, v) => 1,
            _ if kind != 1 => 0,
            _ => -1,
        }
    }

    // File1=a.mp3, then Title1=Name. a is the number.
    fn entry(&mut self, s: &str, dir: &str) -> i32 {
        let Some((key, value)) = s.trim_start_matches('\u{feff}').split_once('=') else {
            return 0;
        };
        let (key, value) = (key.trim(), value.trim());
        let name = key.trim_end_matches(|c: char| c.is_ascii_digit());
        self.a = key[name.len()..].parse().unwrap_or(0);
        if name.eq_ignore_ascii_case("File") {
            if path(&mut self.text, dir, value) {
                1
            } else {
                -1
            }
        } else if name.eq_ignore_ascii_case("Title") {
            self.label(value, 9)
        } else {
            0
        }
    }

    fn read(&mut self, s: &str, dir: &str, format: i32, spare: &mut [u8]) -> i32 {
        self.a = 0;
        self.b = 0;
        self.text[0] = 0;
        match format & 15 {
            3 | 4 => self.markup(s, dir, format, spare),
            5 => self.entry(s, dir),
            _ => self.parse(s, dir, format == 2),
        }
    }

    fn label(&mut self, value: &str, kind: i32) -> i32 {
        let value = value.as_bytes();
        let mut n = value.len().min(95);
        while n > 0 && n < value.len() && value[n] & 0xc0 == 0x80 {
            n -= 1;
        }
        if value[..n].iter().any(|b| *b < 32) {
            return 0;
        }
        self.text[..n].copy_from_slice(&value[..n]);
        self.text[n] = 0;
        kind
    }
    fn parse(&mut self, s: &str, dir: &str, cue: bool) -> i32 {
        self.a = 0;
        self.b = 0;
        self.text[0] = 0;
        let s = s
            .trim_start_matches('\u{feff}')
            .trim_matches([' ', '\t', '\r']);
        if s.is_empty() {
            return 0;
        }
        if !cue {
            if let Some(v) = s.strip_prefix("#EXTINF:") {
                return v
                    .split_once(',')
                    .map_or(0, |(_, title)| self.label(title.trim(), 2));
            }
            if let Some(v) = s.strip_prefix("#EXTART:") {
                return self.label(v.trim(), 3);
            }
            if let Some(v) = s.strip_prefix("#EXTALB:") {
                return self.label(v.trim(), 4);
            }
            if let Some(v) = s.strip_prefix("#DSI-CUE:") {
                if let Some((a, b)) = v.split_once(',') {
                    if let (Ok(x), Ok(y)) = (a.parse(), b.parse()) {
                        if y == 0 || y > x {
                            self.a = x;
                            self.b = y;
                            return 7;
                        }
                    }
                }
                return -2;
            }
            if let Some(v) = s.strip_prefix("#DSI-TRACK:") {
                if let Ok(n) = v.parse::<u32>() {
                    if (1..=65535).contains(&n) {
                        self.a = n;
                        return 8;
                    }
                }
                return -2;
            }
            if s.starts_with('#') {
                return 0;
            }
            return if path(&mut self.text, dir, s) { 1 } else { -1 };
        }
        let (cmd, arg) = word(s);
        if cmd.eq_ignore_ascii_case("FILE") {
            let base = if arg.starts_with('"') {
                unquote(arg)
            } else {
                arg.rsplit_once([' ', '\t']).map(|(p, _)| p.trim_end())
            };
            return if base.is_some_and(|p| path(&mut self.text, dir, p)) {
                1
            } else {
                -1
            };
        }
        if cmd.eq_ignore_ascii_case("TRACK") {
            let (id, mode) = word(arg);
            if let Ok(num) = id.parse::<u32>() {
                if (1..=999).contains(&num) && mode.eq_ignore_ascii_case("AUDIO") {
                    self.a = num;
                    return 5;
                }
            }
            return -2;
        }
        if cmd.eq_ignore_ascii_case("INDEX") {
            let (idx, ts) = word(arg);
            if idx != "01" && idx != "1" {
                return 0;
            }
            if let Some(t) = cue_time(ts) {
                self.a = t;
                return 6;
            }
            return -2;
        }
        if cmd.eq_ignore_ascii_case("TITLE") {
            return self.label(unquote(arg).unwrap_or(""), 2);
        }
        if cmd.eq_ignore_ascii_case("PERFORMER") {
            return self.label(unquote(arg).unwrap_or(""), 3);
        }
        0
    }
}

// format is 0 M3U, 1 M3U8, 2 CUE, 3 WPL, 4 ASX or 5 PLS. A media element of a
// WPL list is read in parts: format | 16 * (3 title, 2 artist, 1 album, 0 path).
// scratch is disjoint from all inputs and is supplied by the caller to keep
// the CP949 expansion and the 512-byte path off the ARM9 stack.
#[no_mangle]
unsafe extern "C" fn music_playlist_line(
    out: *mut Line,
    src: *const u8,
    n: usize,
    dir: *const u8,
    format: i32,
    utf16: i32,
    cp: *const u16,
    scratch: *mut u8,
) -> i32 {
    if out.is_null()
        || src.is_null()
        || dir.is_null()
        || cp.is_null()
        || scratch.is_null()
        || n > 2048
    {
        return -1;
    }
    let raw = unsafe { slice::from_raw_parts(src, n) };
    // A converted line takes at most 3/2 of 2048 bytes.
    let (buf, spare) = unsafe { slice::from_raw_parts_mut(scratch, 4097) }.split_at_mut(3585);
    let dir = unsafe { CStr::from_ptr(dir.cast()) };
    let Ok(base) = dir.to_str() else { return -1 };
    if utf16 != 0 {
        if !(1..=2).contains(&utf16) || n % 2 != 0 {
            return -2;
        }
        let words = raw.as_chunks::<2>().0.iter().map(|s| {
            if utf16 == 1 {
                u16::from_le_bytes([s[0], s[1]])
            } else {
                u16::from_be_bytes([s[0], s[1]])
            }
        });
        let mut end = 0;
        for ch in char::decode_utf16(words) {
            let Ok(c) = ch else {
                return -2;
            };
            if c == '\0' {
                return -2;
            }
            end += c.encode_utf8(&mut buf[end..end + 4]).len();
        }
        let Ok(line) = str::from_utf8(&buf[..end]) else {
            return -2;
        };
        return unsafe { &mut *out }.read(line, base, format, spare);
    }
    if raw.contains(&0) {
        return -2;
    }
    let line = match str::from_utf8(raw) {
        Ok(v) => v,
        Err(_) if format != 1 => {
            let cp = unsafe { slice::from_raw_parts(cp, 126 * 190) };
            if !tags::is_cp949(raw, cp) {
                return -1;
            }
            let len = tags::convert(buf, 0, raw, cp);
            let Ok(text) = str::from_utf8(&buf[..len]) else {
                return -1;
            };
            text
        }
        Err(_) => return -1,
    };
    unsafe { &mut *out }.read(line, base, format, spare)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn playlist_formats() {
        assert!(media("disc/Track.WaV") && media("music/D/test.M4A") && media("a.nsf*3"));
        assert!(!media("disc/cover.jpg"));
        assert_eq!(media("test.minipsf"), !cfg!(feature = "ntr"));
    }

    #[test]
    fn local_only() {
        let mut buf = [0; 512];
        for (name, want) in [
            ("..\\노래.mp3", "sd:/음악/노래.mp3"),
            ("FAT:\\A\\B.MP3", "fat:/A/B.MP3"),
            ("/My album/a.flac", "sd:/My album/a.flac"),
            ("./1/../2.mp3", "sd:/음악/목록/2.mp3"),
            ("game.nsf*12", "sd:/음악/목록/game.nsf*12"),
        ] {
            assert!(path(&mut buf, "sd:/음악/목록/", name));
            assert_eq!(
                CStr::from_bytes_until_nul(&buf).unwrap().to_str().unwrap(),
                want
            );
        }
        for bad in [
            "../../../x.mp3",
            "https://a.mp3",
            "../.. /x.flac",
            "x.mp3/",
            "../../../../x.flac",
            "x.m3u",
            "sd:x.mp3",
            "C:/a.mp3",
        ] {
            assert!(!path(&mut buf, "sd:/music/list/", bad), "{bad}");
        }
    }
    #[test]
    fn lists() {
        let mut l = Line {
            text: [0; 512],
            a: 0,
            b: 0,
        };
        assert_eq!(l.parse(" FILE \"한 곡.flac\" WAVE", "fat:/", true), 1);
        assert_eq!(l.parse("Track 01 AUDIO", "fat:/", true), 5);
        assert_eq!(l.parse("INDEX 01 02:03:74", "fat:/", true), 6);
        assert_eq!(l.a, 9299);
        assert_eq!(l.parse("INDEX 01 1:60:75", "fat:/", true), -2);
        assert_eq!(l.parse("#DSI-CUE:100,200", "sd:/", false), 7);
        assert_eq!((l.a, l.b), (100, 200));
        assert_eq!(l.parse("#DSI-CUE:101,101", "sd:/", false), -2);
        assert_eq!(l.parse("#DSI-TRACK:19", "sd:/", false), 8);
        assert_eq!(l.a, 19);
        assert_eq!(l.parse("#DSI-TRACK:0", "sd:/", false), -2);
        assert_eq!(l.parse("#EXTINF:-1,긴 제목", "sd:/", false), 2);
        assert_eq!(l.parse("\u{feff}가.mp3", "sd:/", false), 1);
    }
    #[test]
    fn other_players() {
        let mut l = Line { text: [0; 512], a: 0, b: 0 };
        let mut spare = [0; 512];
        let mut read = |s: &str, format| {
            let kind = l.read(s, "sd:/음악/", format, &mut spare);
            let text = CStr::from_bytes_until_nul(&l.text).unwrap();
            (kind, text.to_str().unwrap().to_owned(), l.a)
        };
        let media = "\r\n <Media albumTitle=\"A = B\" SRC = '..\\R&amp;B\\&#xAC00;&#97;&apos;s.mp3' trackTitle=\"x &lt; y\"\n/";
        assert_eq!(read(media, 3).1, "sd:/R&B/가a's.mp3");
        assert_eq!(read(media, 3 | 1 << 4), (4, "A = B".into(), 0));
        assert_eq!(read(media, 3 | 2 << 4).0, 0);
        assert_eq!(read(media, 3 | 3 << 4), (2, "x < y".into(), 0));
        for bad in [
            "<media src=\"C:\\Music\\a.mp3\"/",
            "<media src=\"a.mp3",
            "<media tid=\"1\"",
            "<media src=\"http://x/a.mp3\"",
            "<media",
        ] {
            assert_eq!(read(bad, 3).0, -1, "{bad}");
        }
        assert_eq!(read("<meta name=\"x\" src=\"a.mp3\"", 3).0, 11);
        assert_eq!(read(" 제목 &amp; 둘 </TITLE", 4), (2, "제목 & 둘".into(), 0));
        assert_eq!(read("<Entry ClientSkip=\"no\"", 4).0, 10);
        assert_eq!(read("<REF HREF=a.flac /", 4), (1, "sd:/음악/a.flac".into(), 0));
        assert_eq!(read("File12=\\a b.mp3", 5), (1, "sd:/a b.mp3".into(), 12));
        assert_eq!(read("title12 = 곡 = 1", 5), (9, "곡 = 1".into(), 12));
        assert_eq!(read("NumberOfEntries=3", 5).0, 0);
        assert_eq!(read("File3=http://x/a.mp3", 5).0, -1);
        assert_eq!(unescape("&bogus; &#0; &", &mut [0; 32]), Some("&bogus; &#0; &"));
        assert_eq!(unescape("12345", &mut [0; 4]), None);
    }
}
