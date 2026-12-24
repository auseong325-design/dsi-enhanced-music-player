//! Reuse a saved queue allocation after checking every offset, string,
//! range and both directions of the permutation. No pointers go to disk.
use crate::library::field;
use core::slice;

fn local(s: &str) -> Option<&str> {
    s.strip_prefix("sd:/").or_else(|| s.strip_prefix("fat:/"))
}

fn parts(s: &str) -> bool {
    s.split('/').all(|v| {
        !v.is_empty()
            && v.len() <= 255
            && !v.ends_with(['.', ' '])
            && !v
                .chars()
                .any(|c| c.is_control() || "\\:<>?*\"|".contains(c))
    })
}

fn valid(b: &[u8], shuffle: bool) -> bool {
    if b.len() < 16 || !b.starts_with(b"DSQ2") {
        return false;
    }
    let word = |i: usize| u32::from_le_bytes([b[i], b[i + 1], b[i + 2], b[i + 3]]) as usize;
    let half = |i: usize| u16::from_le_bytes([b[i], b[i + 1]]) as usize;
    let n = word(4);
    let size = word(8);
    let flags = word(12);
    if !(1..=65535).contains(&n) || size > 4 * 1024 * 1024 || b.len() != size + 16 || flags > 1 {
        return false;
    }
    let clips = 16 + n * 8;
    let Some(text) = b.get(clips + n * flags * 24..) else {
        return false;
    };
    let Some(prefix) = field(text, 0, 512) else {
        return false;
    };
    if text.last() != Some(&0) {
        return false;
    }
    if !prefix.is_empty() {
        let Some(dir) = local(prefix) else {
            return false;
        };
        if !dir.is_empty() && !dir.strip_suffix('/').is_some_and(parts) {
            return false;
        }
        if flags != 0 {
            return false;
        }
    }
    for i in 0..n {
        let at = 16 + 8 * i;
        let order = half(at + 4);
        if order >= n || half(16 + 8 * order + 6) != i || (!shuffle && order != i) {
            return false;
        }
        let Some(name) = field(text, word(at), 512) else {
            return false;
        };
        if prefix.len() + name.len() >= 512
            || !crate::formats::playable(name.as_bytes())
        {
            return false;
        }
        // The song number of a container ("a.nsf*3") is not part of the file name.
        let name = &name[..crate::formats::split(name.as_bytes()).0.len()];
        if prefix.is_empty() {
            if !local(name).is_some_and(parts) {
                return false;
            }
        } else if name.contains('/') || !parts(name) {
            return false;
        }
        if flags == 1 {
            let c = clips + i * 24;
            if word(c + 4) != 0 && word(c + 4) <= word(c) || word(c + 20) > 65535 {
                return false;
            }
            for offset in [8, 12, 16] {
                let Some(label) = field(text, word(c + offset), 96) else {
                    return false;
                };
                if label.chars().any(char::is_control) {
                    return false;
                }
            }
        }
    }
    true
}

#[no_mangle]
unsafe extern "C" fn music_snapshot_valid(data: *const u8, len: usize, shuffle: i32) -> i32 {
    if data.is_null() || len > 4 * 1024 * 1024 + 16 {
        return 0;
    }
    i32::from(valid(
        unsafe { slice::from_raw_parts(data, len) },
        shuffle != 0,
    ))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn queue_boundaries() {
        let mut b = [0u8; 64];
        b[..4].copy_from_slice(b"DSQ2");
        b[4] = 2;
        b[8] = 48;
        b[16] = 1;
        b[20] = 1;
        b[22] = 1;
        b[24] = 11;
        b[33..43].copy_from_slice(b"sd:/a.mp3\0");
        b[43..53].copy_from_slice(b"sd:/b.mp3\0");
        assert!(valid(&b, true));
        assert!(!valid(&b, false));
        for n in 0..b.len() {
            assert!(!valid(&b[..n], true));
        }
        let mut song = b;
        song[33..43].copy_from_slice(b"sd:/a.ay*\0");
        assert!(!valid(&song, true));
        song[33..43].copy_from_slice(b"sd:/.ay*7\0");
        assert!(valid(&song, true));
        song[33..43].copy_from_slice(b"sd:/*.ay7\0");
        assert!(!valid(&song, true));
        for i in [
            0, 4, 7, 8, 12, 16, 19, 20, 21, 22, 24, 28, 30, 33, 38, 42, 63,
        ] {
            let mut t = b;
            t[i] = 0xff;
            assert!(!valid(&t, true), "byte {i}");
        }
    }
}
