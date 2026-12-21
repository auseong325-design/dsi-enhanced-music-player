//! LRC parsing over a C-owned, NUL-terminated buffer. Count first so that
//! a three-line song does not permanently reserve 1024 line descriptors.
use crate::tags;
use core::{slice, str};

#[repr(C)]
struct Lyric {
    ms: u32,
    text: *const u8,
}

fn digits(s: &str) -> Option<u32> {
    if s.is_empty() || !s.as_bytes().iter().all(u8::is_ascii_digit) {
        return None;
    }
    s.parse().ok()
}

fn stamp(s: &str) -> Option<(u32, &str)> {
    let (body, tail) = s.strip_prefix('[')?.split_once(']')?;
    let (mm, part) = body.split_once(':')?;
    let (ss, frac) = part.split_once(['.', ':']).unwrap_or((part, ""));
    let sec = digits(ss)?;
    if sec >= 60 || !frac.as_bytes().iter().all(u8::is_ascii_digit) {
        return None;
    }
    let fraction = frac
        .bytes()
        .chain(core::iter::repeat(b'0'))
        .take(3)
        .fold(0u32, |v, c| v * 10 + u32::from(c - b'0'));
    let t = digits(mm)?
        .checked_mul(60_000)?
        .checked_add(sec * 1000 + fraction)?;
    Some((t, tail))
}

#[no_mangle]
unsafe extern "C" fn music_lrc_decode(
    p: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    cp: *const u16,
) -> i32 {
    if p.is_null() || n > 65536 || cp.is_null() {
        return -1;
    }
    let raw = unsafe { slice::from_raw_parts(p, n) };
    let enc = if raw.starts_with(&[0xfe, 0xff]) || raw.starts_with(&[0xff, 0xfe]) {
        if n % 2 != 0 {
            return -1;
        }
        1
    } else if raw.contains(&0) {
        return -1;
    } else if str::from_utf8(raw).is_ok() {
        return 0;
    } else {
        0
    };
    let cp = unsafe { slice::from_raw_parts(cp, 126 * 190) };
    if enc == 0 && !tags::is_cp949(raw, cp) {
        return -1;
    }
    let need = n * 3 / 2 + 1;
    if dst.is_null() {
        return need as i32;
    }
    if cap < need || cap > 131072 {
        return -1;
    }
    let out = unsafe { slice::from_raw_parts_mut(dst, cap) };
    tags::convert_inner(out, enc, raw, cp, true) as i32
}

// The first pass only counts. In the second pass CR/LF bytes are changed
// to NULs after each line has been interpreted. The input has len+1 bytes.
#[no_mangle]
unsafe extern "C" fn music_lrc_parse(
    text: *mut u8,
    len: usize,
    lines: *mut Lyric,
    cap: usize,
) -> usize {
    if text.is_null() || len > 98304 || cap > 1024 {
        return 0;
    }
    let b = unsafe { slice::from_raw_parts_mut(text, len + 1) };
    b[len] = 0;
    let mut count = 0;
    let mut offset = 0i32;
    let mut start = 0;
    while start < len {
        let end = start
            + b[start..len]
                .iter()
                .position(|&v| v == 10 || v == 13)
                .unwrap_or(len - start);
        let Ok(line) = str::from_utf8(&b[start..end]) else {
            return 0;
        };
        let mut rest = line.trim_start_matches('\u{feff}').trim_start();
        if let Some(v) = rest
            .strip_prefix("[offset:")
            .and_then(|s| s.strip_suffix(']'))
        {
            if let Ok(i) = v.trim().parse::<i32>() {
                offset = i;
            }
        }
        let mut times = [0u32; 16];
        let mut n = 0;
        while n < 16 {
            let Some((ms, tail)) = stamp(rest) else {
                break;
            };
            times[n] = ms;
            n += 1;
            rest = tail;
        }
        let ptr = rest.trim_start_matches([' ', '\t']).as_ptr();
        for &ms in &times[..n.min(cap - count)] {
            if !lines.is_null() {
                unsafe {
                    lines.add(count).write(Lyric { ms, text: ptr });
                }
            }
            count += 1;
        }
        if !lines.is_null() {
            b[end] = 0;
        }
        start = end + 1;
    }
    if !lines.is_null() {
        for e in unsafe { slice::from_raw_parts_mut(lines, count) } {
            e.ms = (i64::from(e.ms) - i64::from(offset)).clamp(0, i64::from(u32::MAX)) as u32;
        }
    }
    count
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn times() {
        assert_eq!(stamp("[02:03.4] x"), Some((123400, " x")));
        assert_eq!(stamp("[00:00:0123]t"), Some((12, "t")));
        for bad in [
            "[00:60.00]",
            "[7x:03]",
            "[7000000:33]",
            "[00:58.a]",
            "[01:-5]",
        ] {
            assert_eq!(stamp(bad), None);
        }
    }
}
