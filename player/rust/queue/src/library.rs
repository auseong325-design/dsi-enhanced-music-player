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
    // Nonzero: the last unit is the syllable still being typed.
    open: u32,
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
// A syllable still being typed on a two-set keyboard can grow: a vowel
// takes a second vowel and a final can take a second consonant, or move
// to the next syllable as its initial once a vowel follows.
fn parts(u: u32) -> Option<(u32, u32, u32)> {
    (0xac00..=0xd7a3).contains(&u).then(|| {
        (
            (u - 0xac00) / 588,
            (u - 0xac00) % 588 / 28,
            (u - 0xac00) % 28,
        )
    })
}
fn vowel_grows(a: u32, b: u32) -> bool {
    a == b || matches!((a, b), (8, 9..=11) | (13, 14..=16) | (18, 19))
}
fn final_grows(a: u32, b: u32) -> bool {
    a == b || matches!((a, b), (1, 3) | (4, 5..=6) | (8, 9..=15) | (17, 18))
}
// Final consonant: (the final that stays, the initial that moves).
const SPLIT: [(u8, u8); 28] = [
    (0, 0),
    (0, 0),
    (0, 1),
    (1, 9),
    (0, 2),
    (4, 12),
    (4, 18),
    (0, 3),
    (0, 5),
    (8, 0),
    (8, 6),
    (8, 7),
    (8, 9),
    (8, 16),
    (8, 17),
    (8, 18),
    (0, 6),
    (0, 7),
    (17, 9),
    (0, 9),
    (0, 10),
    (0, 11),
    (0, 12),
    (0, 14),
    (0, 15),
    (0, 16),
    (0, 17),
    (0, 18),
];
fn lead(u: u32) -> Option<u32> {
    parts(u)
        .map(|p| p.0)
        .or_else(|| CHO.iter().position(|&c| c as u32 == u).map(|i| i as u32))
}
enum Open {
    No,
    Yes,
    // Matches if the next unit starts with this initial.
    Before(u32),
}
fn open_match(typed: u32, u: u32) -> Open {
    let (Some((l, v, t)), Some((tl, tv, tt))) = (parts(typed), parts(u)) else {
        return if typed == u { Open::Yes } else { Open::No };
    };
    if l != tl {
        return Open::No;
    }
    if t == 0 {
        return if vowel_grows(v, tv) {
            Open::Yes
        } else {
            Open::No
        };
    }
    let (stay, moves) = SPLIT[t as usize];
    if v != tv {
        Open::No
    } else if final_grows(t, tt) {
        Open::Yes
    } else if tt == stay as u32 {
        Open::Before(moves as u32)
    } else {
        Open::No
    }
}
enum Step {
    Found,
    Wait(u32),
    At(usize),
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
        self.open = 0;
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
    // One KMP transition. The open unit is last, so it is never part of a
    // border and is only compared when everything before it matched.
    fn step(&self, mut k: usize, u: u32, open: bool) -> Step {
        let n = self.len as usize;
        loop {
            if open && k == n - 1 {
                match open_match(self.folded[k], u) {
                    Open::Yes => return Step::Found,
                    Open::Before(next) => return Step::Wait(next),
                    Open::No => {}
                }
            } else if self.folded[k] == u {
                return if k + 1 == n {
                    Step::Found
                } else {
                    Step::At(k + 1)
                };
            }
            if k == 0 {
                return Step::At(0);
            }
            k = self.prefix[k - 1] as usize;
        }
    }
    fn matches(&self, text: &str) -> bool {
        let n = self.len as usize;
        if n == 0 {
            return true;
        }
        if n > LIMIT {
            return false;
        }
        let open = self.open != 0 && self.initial == 0;
        let mut k = 0;
        let mut wait: Option<(u32, u32)> = None;
        for mut u in text.chars().filter_map(fold) {
            if self.initial != 0 {
                u = initial(u);
            }
            if let Some((held, next)) = wait.take() {
                if lead(u) == Some(next) {
                    return true;
                }
                // The held unit did not match the open position after all.
                // n > 1 here keeps the restart strictly before it.
                if n > 1 {
                    k = match self.step(self.prefix[n - 2] as usize, held, false) {
                        Step::At(k) => k,
                        _ => 0,
                    };
                } else {
                    k = 0;
                }
            }
            match self.step(k, u, open) {
                Step::Found => return true,
                Step::Wait(next) => wait = Some((u, next)),
                Step::At(next) => k = next,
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

// Like music_query, but the last syllable is still being composed and may
// still gain a vowel or final, or hand its final to the next syllable.
#[no_mangle]
unsafe extern "C" fn music_query_live(q: *mut Query, text: *const u8) -> i32 {
    if unsafe { music_query(q, text) } == 0 {
        return 0;
    }
    let q = unsafe { &mut *q };
    let Ok(text) = unsafe { CStr::from_ptr(text.cast()) }.to_str() else {
        return 0;
    };
    q.open = u32::from(
        text.chars()
            .next_back()
            .and_then(|c| parts(c as u32))
            .is_some(),
    );
    1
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
            open: 0,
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
    fn composing_syllable() {
        let mut q = Query {
            folded: [0; LIMIT],
            prefix: [0; LIMIT],
            len: 0,
            initial: 0,
            open: 0,
        };
        for (needle, text, expected) in [
            ("바", "봄 바람", true),
            ("바", "박수", true),
            ("보", "봐요", true),
            ("보", "바다", false),
            ("발", "바람", true),
            ("발", "발라드", true),
            ("발", "바다", false),
            ("발", "바", false),
            ("닭", "닭", true),
            ("닭", "달걀", true),
            ("닭", "달밤", false),
            ("닥", "닭", false),
            ("달", "닭", true),
            ("갑", "값", true),
            ("바라", "봄 바람", true),
            ("바람", "바라다", false),
            ("바람", "바람", true),
            ("바라", "바바라", true),
            ("abab", "ababab", true),
            ("가가갑", "가가가가방", true),
            ("가가갑", "가가가가바", true),
            ("가가갑", "가가가가다", false),
            ("ㅂ람", "봄 바람", true),
            ("rAi", "Rainy", true),
        ] {
            assert!(q.compile(needle));
            q.open = u32::from(
                needle
                    .chars()
                    .next_back()
                    .and_then(|c| parts(c as u32))
                    .is_some(),
            );
            assert_eq!(q.matches(text), expected, "{needle}, {text}");
        }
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
