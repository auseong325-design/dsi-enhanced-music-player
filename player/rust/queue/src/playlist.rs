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
    name.rsplit_once('.')
        .is_some_and(|(_, ext)| {
            ext.eq_ignore_ascii_case("flac")
                || ext.eq_ignore_ascii_case("mp3")
                || (cfg!(feature = "ntr") && ["wav", "mod", "xm", "s3m", "nsf", "gbs", "vgm"].iter().any(|s| ext.eq_ignore_ascii_case(s)))
        })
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
    if n <= root {
        return false;
    }
    out[n - 1] = 0;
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

impl Line {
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
    let dir = unsafe { CStr::from_ptr(dir.cast()) };
    let Ok(base) = dir.to_str() else { return -1 };
    if utf16 != 0 {
        if !(1..=2).contains(&utf16) || n % 2 != 0 {
            return -2;
        }
        let buf = unsafe { slice::from_raw_parts_mut(scratch, 4097) };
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
        return unsafe { &mut *out }.parse(line, base, format == 2);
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
            let buf = unsafe { slice::from_raw_parts_mut(scratch, 4097) };
            let len = tags::convert(buf, 0, raw, cp);
            let Ok(text) = str::from_utf8(&buf[..len]) else {
                return -1;
            };
            text
        }
        Err(_) => return -1,
    };
    unsafe { &mut *out }.parse(line, base, format == 2)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn wav_only_in_ds_playlists() {
        assert_eq!(media("disc/Track.WaV"), cfg!(feature = "ntr"));
        assert!(!media("disc/cover.jpg"));
    }

    #[test]
    fn local_only() {
        let mut buf = [0; 512];
        for (name, want) in [
            ("..\\노래.mp3", "sd:/음악/노래.mp3"),
            ("FAT:\\A\\B.MP3", "fat:/A/B.MP3"),
            ("/My album/a.flac", "sd:/My album/a.flac"),
            ("./1/../2.mp3", "sd:/음악/목록/2.mp3"),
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
}
