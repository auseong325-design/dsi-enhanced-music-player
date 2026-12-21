//! In-place directory order. Compare digit runs without parsing an integer.
//! Iterative heapsort bounds stack usage even on reverse-sorted SD cards.
use crate::Entry;
use core::{cmp::Ordering, ffi::CStr, slice};

fn digits(s: &[u8]) -> (&[u8], &[u8]) {
    let end = s
        .iter()
        .position(|c| !c.is_ascii_digit())
        .unwrap_or(s.len());
    let start = s[..end].iter().position(|&c| c != b'0').unwrap_or(end);
    (&s[start..end], &s[end..])
}

fn natural(left: &[u8], right: &[u8]) -> Ordering {
    let (mut a, mut b) = (left, right);
    while let (Some(&x), Some(&y)) = (a.first(), b.first()) {
        if x.is_ascii_digit() && y.is_ascii_digit() {
            let (u, ra) = digits(a);
            let (v, rb) = digits(b);
            let cmp = u.len().cmp(&v.len()).then_with(|| u.cmp(v));
            if cmp != Ordering::Equal {
                return cmp;
            }
            a = ra;
            b = rb;
        } else {
            let cmp = x.to_ascii_lowercase().cmp(&y.to_ascii_lowercase());
            if cmp != Ordering::Equal {
                return cmp;
            }
            a = &a[1..];
            b = &b[1..];
        }
    }
    a.len().cmp(&b.len()).then_with(|| left.cmp(right))
}

fn less(a: &Entry, b: &Entry) -> bool {
    if a.dir != b.dir {
        return a.dir > b.dir;
    }
    // Keep songs and playlists ahead of documents, including matching .lrc files.
    let files = a.dir == 0;
    // Only called with validated, stable names owned by the browser.
    let a = unsafe { CStr::from_ptr(a.name.cast()) }.to_bytes();
    let b = unsafe { CStr::from_ptr(b.name.cast()) }.to_bytes();
    if files {
        let music = |name: &[u8]| {
            let ext = name.rsplit(|&b| b == b'.').next().unwrap_or_default();
            [b"mp3" as &[u8], b"flac", b"m3u", b"m3u8", b"cue"]
                .iter()
                .any(|s| ext.eq_ignore_ascii_case(s))
        };
        match music(a).cmp(&music(b)) {
            Ordering::Equal => {}
            order => return order == Ordering::Greater,
        }
    }
    natural(a, b) == Ordering::Less
}

fn sift(s: &mut [Entry], mut root: usize) {
    while root < s.len() / 2 {
        let mut child = root * 2 + 1;
        if child + 1 < s.len() && less(&s[child], &s[child + 1]) {
            child += 1;
        }
        if !less(&s[root], &s[child]) {
            break;
        }
        s.swap(root, child);
        root = child;
    }
}

// The array and C strings must remain live throughout. The optional pump
// only services playback. It cannot touch this pending browser or its names.
#[no_mangle]
unsafe extern "C" fn music_sort_entries(
    entries: *mut Entry,
    n: usize,
    pump: Option<extern "C" fn()>,
) -> i32 {
    if n == 0 {
        return 1;
    }
    if entries.is_null() || n > 65535 {
        return 0;
    }
    let s = unsafe { slice::from_raw_parts_mut(entries, n) };
    if s.iter().any(|e| e.name.is_null()) {
        return 0;
    }
    for i in (0..n / 2).rev() {
        sift(s, i);
        if i & 511 == 0 {
            if let Some(f) = pump {
                f();
            }
        }
    }
    for end in (1..n).rev() {
        s.swap(0, end);
        sift(&mut s[..end], 0);
        if end & 127 == 0 {
            if let Some(f) = pump {
                f();
            }
        }
    }
    1
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn numerical_names() {
        let ordered = [
            "0.mp3",
            "000.mp3",
            "2.mp3",
            "10.mp3",
            "A2_9",
            "a02_10",
            "a2_10",
            "a11",
            "a9999999999999999999999",
            "가2",
            "가21",
        ];
        for (i, a) in ordered.iter().enumerate() {
            for (j, b) in ordered.iter().enumerate() {
                assert_eq!(natural(a.as_bytes(), b.as_bytes()), i.cmp(&j), "{a} {b}");
            }
        }
    }
}
