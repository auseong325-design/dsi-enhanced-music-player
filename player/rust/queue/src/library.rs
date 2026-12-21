//! Index integrity, Hangul initials and case-insensitive substring matches.
//! No allocations. A query is folded once, then reused for every field.
use core::{ffi::CStr, slice, str};

const CHO: [char; 19] = [
    'ㄱ', 'ㄲ', 'ㄴ', 'ㄷ', 'ㄸ', 'ㄹ', 'ㅁ', 'ㅂ', 'ㅃ', 'ㅅ', 'ㅆ', 'ㅇ', 'ㅈ', 'ㅉ', 'ㅊ', 'ㅋ',
    'ㅌ', 'ㅍ', 'ㅎ',
];
const LIMIT: usize = 48;
#[repr(C)]
struct Query {
    folded: [u32; LIMIT],
    prefix: [u8; LIMIT],
    len: u32,
    initial: u32,
}

fn fold(c: char) -> Option<u32> {
    let u = c as u32;
    match c {
        ' ' | '\t' | '-' | '_' | '.' | '/' | '·' | '\u{3000}' => None,
        '\u{1100}'..='\u{1112}' => Some(CHO[(u - 0x1100) as usize] as u32),
        'Ａ'..='Ｚ' | 'ａ'..='ｚ' | '０'..='９' => {
            Some(((u - 0xfee0) as u8).to_ascii_lowercase() as u32)
        }
        _ => Some(c.to_ascii_lowercase() as u32),
    }
}
fn initial(u: u32) -> u32 {
    if (0xac00..=0xd7a3).contains(&u) {
        CHO[((u - 0xac00) / 588) as usize] as u32
    } else {
        u
    }
}

impl Query {
    fn compile(&mut self, s: &str) -> bool {
        self.len = 0;
        self.initial = 0;
        let mut n = 0;
        for u in s.chars().filter_map(fold) {
            if n == LIMIT {
                return false;
            }
            self.folded[n] = u;
            if (0x3131..=0x314e).contains(&u) {
                self.initial = 1;
            }
            n += 1;
        }
        // Prefix table for a linear match. Initial queries also fold any
        // fully written Hangul syllables so a mixed keyboard is usable.
        if self.initial != 0 {
            for v in &mut self.folded[..n] {
                *v = initial(*v);
            }
        }
        self.prefix[0] = 0;
        let mut k = 0;
        for i in 1..n {
            while k > 0 && self.folded[i] != self.folded[k] {
                k = self.prefix[k - 1] as usize;
            }
            if self.folded[i] == self.folded[k] {
                k += 1;
            }
            self.prefix[i] = k as u8;
        }
        self.len = n as u32;
        true
    }
    fn matches(&self, text: &str) -> bool {
        let n = self.len as usize;
        if n == 0 {
            return true;
        }
        if n > LIMIT {
            return false;
        }
        let mut k = 0;
        for mut u in text.chars().filter_map(fold) {
            if self.initial != 0 {
                u = initial(u);
            }
            while k > 0 && self.folded[k] != u {
                k = self.prefix[k - 1] as usize;
            }
            if self.folded[k] == u {
                k += 1;
                if k == n {
                    return true;
                }
            }
        }
        false
    }
}

#[no_mangle]
unsafe extern "C" fn music_query(q: *mut Query, text: *const u8) -> i32 {
    if q.is_null() || text.is_null() {
        return 0;
    }
    let Ok(text) = unsafe { CStr::from_ptr(text.cast()) }.to_str() else {
        return 0;
    };
    i32::from(unsafe { &mut *q }.compile(text))
}

#[no_mangle]
unsafe extern "C" fn music_match(q: *const Query, text: *const u8) -> i32 {
    if q.is_null() || text.is_null() {
        return 0;
    }
    let Ok(text) = unsafe { CStr::from_ptr(text.cast()) }.to_str() else {
        return 0;
    };
    i32::from(unsafe { &*q }.matches(text))
}

pub(crate) fn field(data: &[u8], pos: usize, cap: usize) -> Option<&str> {
    let b = data.get(pos..)?;
    let b = b.get(..b.len().min(cap))?;
    let end = b.iter().position(|&x| x == 0)?;
    str::from_utf8(&b[..end]).ok()
}

// All serialized fields are fixed-width little endian. No transmuted file
// pointers, unbounded C string operations or unchecked table offsets.
fn valid(b: &[u8]) -> bool {
    if b.len() < 17 || !b.starts_with(b"MUS1") {
        return false;
    }
    let read = |at: usize| u32::from_le_bytes([b[at], b[at + 1], b[at + 2], b[at + 3]]) as usize;
    let count = read(4);
    let bytes = read(8);
    if count > 20000 || bytes > 3 * 1024 * 1024 || 16 + count * 24 + bytes != b.len() {
        return false;
    }
    let text = &b[16 + count * 24..];
    if text.first() != Some(&0) || text.last() != Some(&0) {
        return false;
    }
    if field(text, read(12), 512).is_none() {
        return false;
    }
    for i in 0..count {
        let at = 16 + i * 24;
        let Some(path) = field(text, read(at), 512) else {
            return false;
        };
        if !(path.starts_with("sd:/") || path.starts_with("fat:/"))
            || path[4..].split('/').any(|p| p == ".." || p == ".")
            || path.as_bytes().iter().any(|&c| c < 32 || c == b'\\')
            || !path.rsplit_once('.').is_some_and(|(_, e)| {
                e.eq_ignore_ascii_case("flac") || e.eq_ignore_ascii_case("mp3")
            })
        {
            return false;
        }
        for j in 1..=4 {
            if field(text, read(at + j * 4), if j == 1 { 512 } else { 96 }).is_none() {
                return false;
            }
        }
    }
    true
}

#[no_mangle]
unsafe extern "C" fn music_index_valid(data: *const u8, len: usize) -> i32 {
    if data.is_null() || len > 4 << 20 {
        return 0;
    }
    i32::from(valid(unsafe { slice::from_raw_parts(data, len) }))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn korean_and_latin() {
        let mut q = Query {
            folded: [0; LIMIT],
            prefix: [0; LIMIT],
            len: 0,
            initial: 0,
        };
        for (needle, text, expected) in [
            ("ㄷㅅ", "새벽 도시", true),
            ("ㄷㅅ", "따스한", false),
            ("ᄋᄋ", "나의 음악", true),
            ("ㅂㅂ", "봄 바람", true),
            ("바람", "봄 바람", true),
            ("바람", "보람", false),
            ("Dsi21", "DSI - ２１", true),
            ("rAiN", "Rainy Day", true),
            ("ㅁp3", "뮤직 MP3", false),
            ("ㄲㅊ", "꽃처럼", true),
            ("aaab", "aaaaab", true),
            ("", "", true),
        ] {
            assert!(q.compile(needle));
            assert_eq!(q.matches(text), expected, "{needle}, {text}");
        }
        assert!(!q.compile(&"가".repeat(49)));
    }

    #[test]
    fn reject_bad_cache() {
        let mut data = [0u8; 17];
        data[..4].copy_from_slice(b"MUS1");
        data[8] = 1;
        assert!(valid(&data));
        data[4] = 1;
        assert!(!valid(&data));
        data[4] = 0;
        data[12] = 1;
        assert!(!valid(&data));
    }
}
