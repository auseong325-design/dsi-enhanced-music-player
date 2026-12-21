//! Bounded text conversion and numeric metadata. C owns the files and tag records.
use core::{char, slice, str};
const LEN: usize = 96;
const CP_LEN: usize = 126 * 190;
const TRACK: u32 = 1;
const ALBUM: u32 = 2;

#[repr(C)]
#[derive(Default)]
pub struct Normalization {
    pub flags: u32,
    pub track_db100: i32,
    pub album_db100: i32,
    pub track_peak: u32,
    pub album_peak: u32,
}

#[repr(C)]
pub struct Tags {
    pub title: [u8; LEN],
    pub artist: [u8; LEN],
    pub album: [u8; LEN],
    pub genre: [u8; LEN],
    pub track: u16,
    pub disc: u16,
    pub rg: Normalization,
}

pub(crate) fn valid_pair(cp: &[u16], a: u8, b: u8) -> Option<char> {
    if !(0x81..=0xfe).contains(&a) || !(0x41..=0xfe).contains(&b) {
        return None;
    }
    let code = cp[(a as usize - 0x81) * 190 + b as usize - 0x41];
    char::from_u32(code as u32).filter(|&c| c != '\0')
}

fn narrow(raw: &[u8]) -> &[u8] {
    &raw[..raw.iter().position(|&x| x == 0).unwrap_or(raw.len())]
}

pub(crate) fn is_cp949(mut src: &[u8], cp: &[u16]) -> bool {
    while let Some((&x, rest)) = src.split_first() {
        if x < 128 {
            src = rest;
        } else if !rest.is_empty() && valid_pair(cp, x, rest[0]).is_some() {
            src = &rest[1..];
        } else {
            return false;
        }
    }
    true
}

// Return the number of bytes excluding the NUL. Never split a UTF-8 codepoint.
pub(crate) fn convert(out: &mut [u8], enc: u8, src: &[u8], cp: &[u16]) -> usize {
    convert_inner(out, enc, src, cp, false)
}
pub(crate) fn convert_inner(out: &mut [u8], enc: u8, src: &[u8], cp: &[u16], lines: bool) -> usize {
    if out.is_empty() {
        return 0;
    }
    let mut n = 0;
    let mut put = |mut c: char| {
        if c == '\0' {
            return false;
        }
        if c < ' ' && !(lines && matches!(c, '\n' | '\r' | '\t')) {
            c = ' ';
        }
        let len = c.len_utf8();
        if n + len >= out.len() {
            return false;
        }
        c.encode_utf8(&mut out[n..n + len]);
        n += len;
        true
    };
    match enc {
        0 | 3 => {
            let raw = narrow(src);
            if let Ok(text) = str::from_utf8(raw) {
                for c in text.trim_start_matches('\u{feff}').chars() {
                    if !put(c) {
                        break;
                    }
                }
            } else if enc == 0 && is_cp949(raw, cp) {
                let mut it = raw.iter();
                while let Some(&x) = it.next() {
                    let c = if x < 128 {
                        x as char
                    } else {
                        valid_pair(cp, x, *it.next().unwrap_or(&0)).unwrap_or('?')
                    };
                    if !put(c) {
                        break;
                    }
                }
            } else if enc == 0 {
                for &x in raw {
                    if !put(x as char) {
                        break;
                    }
                }
            } else {
                // A bounded frame prefix may end inside a UTF-8 sequence.
                let end = str::from_utf8(raw).unwrap_err().valid_up_to();
                if let Ok(s) = str::from_utf8(&raw[..end]) {
                    for c in s.chars() {
                        if !put(c) {
                            break;
                        }
                    }
                }
            }
        }
        1 | 2 => {
            let (be, data) = match src {
                [0xfe, 0xff, rest @ ..] => (true, rest),
                [0xff, 0xfe, rest @ ..] => (false, rest),
                _ => (enc == 2, src),
            };
            let words = data.as_chunks::<2>().0.iter().map(|v| {
                if be {
                    u16::from_be_bytes([v[0], v[1]])
                } else {
                    u16::from_le_bytes([v[0], v[1]])
                }
            });
            for c in char::decode_utf16(words) {
                if !put(c.unwrap_or(char::REPLACEMENT_CHARACTER)) {
                    break;
                }
            }
        }
        _ => {}
    }
    out[n] = 0;
    n
}

fn unsigned(src: &[u8]) -> Option<u32> {
    if src.is_empty() {
        return None;
    }
    let mut x = 0u32;
    for &b in src {
        if !b.is_ascii_digit() {
            return None;
        }
        x = x.checked_mul(10)?.checked_add((b - b'0') as u32)?;
    }
    Some(x)
}

fn decimal(src: &[u8], precision: usize) -> Option<u32> {
    let mut parts = src.split(|&c| c == b'.');
    let head = parts.next()?;
    let tail = parts.next().unwrap_or_default();
    if parts.next().is_some()
        || (head.is_empty() && tail.is_empty())
        || tail.iter().any(|c| !c.is_ascii_digit())
    {
        return None;
    }
    let mut value = if head.is_empty() { 0 } else { unsigned(head)? };
    for i in 0..precision {
        let digit = tail.get(i).copied().unwrap_or(b'0') - b'0';
        value = value.checked_mul(10)?.checked_add(digit as u32)?;
    }
    Some(value)
}

fn gain(src: &[u8]) -> Option<i32> {
    let raw = src.trim_ascii();
    let raw = if raw.len() >= 2 && raw[raw.len() - 2..].eq_ignore_ascii_case(b"db") {
        raw[..raw.len() - 2].trim_ascii_end()
    } else {
        raw
    };
    let (sign, value) = match raw {
        [b'-', v @ ..] => (-1, v),
        [b'+', v @ ..] => (1, v),
        _ => (1, raw),
    };
    let db = decimal(value, 2)?;
    if db > 6000 {
        return None;
    }
    Some(sign * db as i32)
}

fn assign(tags: &mut Tags, key: &[u8], value: &[u8], enc: u8, cp: &[u16]) {
    let key = key.trim_ascii();
    let is = |name: &[u8]| key.eq_ignore_ascii_case(name);
    let field = if is(b"TITLE") || is(b"TIT2") || is(b"TT2") {
        Some(&mut tags.title)
    } else if is(b"ARTIST") || is(b"TPE1") || is(b"TP1") {
        Some(&mut tags.artist)
    } else if is(b"ALBUM") || is(b"TALB") || is(b"TAL") {
        Some(&mut tags.album)
    } else if is(b"GENRE") || is(b"TCON") || is(b"TCO") {
        Some(&mut tags.genre)
    } else {
        None
    };
    if let Some(dst) = field {
        if dst[0] == 0 {
            convert(dst, enc, value, cp);
        }
        return;
    }
    let mut text = [0u8; 64];
    let n = convert(&mut text, enc, value, cp);
    if n == text.len() - 1 {
        return;
    }
    let v = text[..n].trim_ascii();
    if is(b"TRACKNUMBER")
        || is(b"TRCK")
        || is(b"TRK")
        || is(b"DISCNUMBER")
        || is(b"TPOS")
        || is(b"TPA")
    {
        if let Some(no) = unsigned(v.split(|&x| x == b'/').next().unwrap_or_default())
            .and_then(|x| u16::try_from(x).ok())
        {
            if is(b"TRACKNUMBER") || is(b"TRCK") || is(b"TRK") {
                tags.track = no;
            } else {
                tags.disc = no;
            }
        }
    } else if is(b"REPLAYGAIN_TRACK_GAIN") || is(b"REPLAYGAIN_ALBUM_GAIN") {
        if let Some(db) = gain(v) {
            if is(b"REPLAYGAIN_TRACK_GAIN") {
                tags.rg.track_db100 = db;
                tags.rg.flags |= TRACK;
            } else {
                tags.rg.album_db100 = db;
                tags.rg.flags |= ALBUM;
            }
        }
    } else if is(b"REPLAYGAIN_TRACK_PEAK") || is(b"REPLAYGAIN_ALBUM_PEAK") {
        if let Some(p) = decimal(v, 6).filter(|&p| p > 0 && p <= 16_000_000) {
            if is(b"REPLAYGAIN_TRACK_PEAK") {
                tags.rg.track_peak = p;
            } else {
                tags.rg.album_peak = p;
            }
        }
    }
}

/// # Safety
/// tags is exclusively borrowed, key/data contain the stated byte counts,
/// and cp is the fixed CP949 conversion table. The slices must be disjoint
/// from the destination and valid for this call only.
#[no_mangle]
pub unsafe extern "C" fn music_read_tag(
    tags: *mut Tags,
    key: *const u8,
    key_len: u32,
    data: *const u8,
    len: u32,
    cp: *const u16,
) {
    if tags.is_null()
        || key.is_null()
        || data.is_null()
        || cp.is_null()
        || key_len > 128
        || len == 0
        || len > 4096
    {
        return;
    }
    let tags = &mut *tags;
    let key = slice::from_raw_parts(key, key_len as usize);
    let data = slice::from_raw_parts(data, len as usize);
    let cp = slice::from_raw_parts(cp, CP_LEN);
    // A Vorbis comment has no ID3 ID or encoding marker.
    if key.is_empty() {
        if let Some(i) = data.iter().position(|&x| x == b'=') {
            assign(tags, &data[..i], &data[i + 1..], 3, cp);
        }
        return;
    }
    let enc = data[0];
    let raw = &data[1..];
    if key == b"TXXX" || key == b"TXX" {
        let unit = if enc == 1 || enc == 2 { 2 } else { 1 };
        if let Some(i) = raw
            .chunks_exact(unit)
            .position(|v| v.iter().all(|&c| c == 0))
        {
            let mut name = [0; 64];
            let n = convert(&mut name, enc, &raw[..i * unit], cp);
            let value_enc = if enc == 1 && raw.starts_with(&[0xfe, 0xff]) {
                2
            } else {
                enc
            };
            assign(tags, &name[..n], &raw[(i + 1) * unit..], value_enc, cp);
        }
    } else {
        assign(tags, key, raw, enc, cp);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn truncation_and_numbers() {
        let mut b = [0; 6];
        assert_eq!(convert(&mut b, 3, "한글".as_bytes(), &[]), 3);
        assert_eq!(&b[..4], "한\0".as_bytes());
        assert_eq!(gain(b"-6.259 dB"), Some(-625));
        assert_eq!(gain(b" +2.1db "), Some(210));
        assert_eq!(gain(b"NaN"), None);
        assert_eq!(gain(b"4294967296"), None);
        assert_eq!(gain(b"5dB!"), None);
        assert_eq!(decimal(b".7988123", 6), Some(798812));
        assert_eq!(
            convert(&mut b, 1, &[0xff, 0xfe, 0x00, 0xd8, 0x41, 0], &[]),
            4
        );
        assert_eq!(str::from_utf8(&b[..4]), Ok("�A"));
    }
}
