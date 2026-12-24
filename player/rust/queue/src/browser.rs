//! In-place directory order. Compare digit runs without parsing an integer.
//! Iterative heapsort bounds stack usage even on reverse-sorted SD cards.
use crate::Entry;
use core::{cmp::Ordering, ffi::CStr, slice};

// Name bytes compared between two pump calls. An album folder repeats one
// long title in every name, so counting entries alone cannot bound the time.
const SLICE: usize = 1 << 14;

struct Feed {
    pump: Option<extern "C" fn()>,
    work: usize,
}

impl Feed {
    fn run(&mut self) {
        self.work = 0;
        if let Some(f) = self.pump {
            f();
        }
    }

    fn spend(&mut self, bytes: usize) {
        self.work += bytes;
        if self.work >= SLICE {
            self.run();
        }
    }
}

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

// Identical leading bytes cannot order two names. Resume where a digit run
// reaching the first difference begins, so numbers still compare whole.
fn compare(left: &[u8], right: &[u8]) -> Ordering {
    let mut same = left.iter().zip(right).take_while(|(x, y)| x == y).count();
    while same > 0 && left[same - 1].is_ascii_digit() {
        same -= 1;
    }
    natural(&left[same..], &right[same..])
}

fn less(a: &Entry, b: &Entry, feed: &mut Feed) -> bool {
    if a.dir != b.dir {
        return a.dir > b.dir;
    }
    // Keep songs and playlists ahead of documents, including matching .lrc files.
    let files = a.dir == 0;
    // Only called with validated, stable names owned by the browser.
    let a = unsafe { CStr::from_ptr(a.name.cast()) }.to_bytes();
    let b = unsafe { CStr::from_ptr(b.name.cast()) }.to_bytes();
    feed.spend(a.len() + b.len() + 32);
    if files {
        let music = |name: &[u8]| {
            let ext = name.rsplit(|&b| b == b'.').next().unwrap_or_default();
            crate::formats::music(ext) || [b"m3u" as &[u8], b"m3u8", b"cue", b"wpl", b"asx", b"pls"]
                .iter()
                .any(|s| ext.eq_ignore_ascii_case(s))
        };
        match music(a).cmp(&music(b)) {
            Ordering::Equal => {}
            order => return order == Ordering::Greater,
        }
    }
    compare(a, b) == Ordering::Less
}

fn sift(s: &mut [Entry], mut root: usize, feed: &mut Feed) {
    while root < s.len() / 2 {
        let mut child = root * 2 + 1;
        if child + 1 < s.len() && less(&s[child], &s[child + 1], feed) {
            child += 1;
        }
        if !less(&s[root], &s[child], feed) {
            break;
        }
        s.swap(root, child);
        root = child;
    }
}

// The array and C strings must remain live throughout. The optional pump
// only services playback. It cannot touch this pending browser or its names.
// It runs at the entry counts below and after every SLICE of compared bytes.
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
    let mut feed = Feed { pump, work: 0 };
    for i in (0..n / 2).rev() {
        sift(s, i, &mut feed);
        if i & 511 == 0 {
            feed.run();
        }
    }
    for end in (1..n).rev() {
        s.swap(0, end);
        sift(&mut s[..end], 0, &mut feed);
        if end & 127 == 0 {
            feed.run();
        }
    }
    1
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CString;
    use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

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
                assert_eq!(compare(a.as_bytes(), b.as_bytes()), i.cmp(&j), "{a} {b}");
            }
        }
    }

    // Skipping shared bytes must never change the result of the full walk.
    #[test]
    fn shared_bytes_keep_order() {
        let title = "Disc - Radio Archives - Cloudy nights on the avenue - ".repeat(3);
        let mut names: Vec<String> = [
            "", "0", "00", "007", "07", "7", "70", "x007", "x07", "x7", "x7a", "x70", "X7", "a12",
            "a123", "a0123", "a1234b", "a1235b", "a12x", "a12y", "a12", "abc", "abcd", "ABC",
            "abC1", "abc01", "abc1", "1.mp3", "1.mp4", "01.mp3", "가2", "가02", "가21", "가 2",
            "가",
        ]
        .iter()
        .map(|s| s.to_string())
        .collect();
        for tail in [
            "9", "09", "10", "010", "0010", "999", "1000", "0999", "1000a", "1000A", "9.mp3",
            "10.mp3", "10.flac", "9 b", "9 B", "",
        ] {
            names.push(format!("{title} Archive {tail}"));
            names.push(format!("{}{tail}", title.to_uppercase()));
            names.push(format!("{title}1{tail}"));
        }
        for a in &names {
            for b in &names {
                let (x, y) = (a.as_bytes(), b.as_bytes());
                assert_eq!(compare(x, y), natural(x, y), "{a} {b}");
            }
        }
    }

    static PUMPS: AtomicUsize = AtomicUsize::new(0);
    extern "C" fn pump() {
        PUMPS.fetch_add(1, Relaxed);
    }

    #[test]
    fn slice_budget() {
        static RUNS: AtomicUsize = AtomicUsize::new(0);
        extern "C" fn run() {
            RUNS.fetch_add(1, Relaxed);
        }
        let mut feed = Feed {
            pump: Some(run),
            work: 0,
        };
        feed.spend(SLICE - 1);
        assert_eq!((RUNS.load(Relaxed), feed.work), (0, SLICE - 1));
        feed.spend(1);
        assert_eq!((RUNS.load(Relaxed), feed.work), (1, 0));
        feed.spend(3 * SLICE);
        feed.spend(1);
        assert_eq!((RUNS.load(Relaxed), feed.work), (2, 1));
        let mut quiet = Feed {
            pump: None,
            work: 0,
        };
        quiet.spend(SLICE);
        assert_eq!(quiet.work, 0);
    }

    // 4137 names share 146 bytes and differ in a trailing number. Folders,
    // music and documents keep their groups, and numbers their value order.
    #[test]
    fn long_shared_titles() {
        const N: usize = 4137;
        let title = format!(
            "Disc - Radio Archives - {} Archive ",
            "Cloudy nights on the avenue - ".repeat(4)
        );
        assert_eq!(title.len(), 153);
        let mut expected = Vec::new();
        for (dir, ext) in [(1, ""), (0, ".mp3"), (0, ".txt")] {
            let count = if ext == ".mp3" { N } else { 40 };
            for i in 1..=count {
                // Unpadded numbers: byte order would put 10 ahead of 9.
                expected.push((CString::new(format!("{title}{i}{ext}")).unwrap(), dir));
            }
        }
        let mut mixed: Vec<usize> = (0..expected.len()).collect();
        let mut seed = 0x2545_f491u32;
        for i in (1..mixed.len()).rev() {
            seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
            mixed.swap(i, (seed >> 8) as usize % (i + 1));
        }
        let mut entries: Vec<Entry> = mixed
            .iter()
            .map(|&i| Entry {
                name: expected[i].0.as_ptr().cast(),
                dir: expected[i].1,
            })
            .collect();
        assert!(entries
            .iter()
            .zip(&expected)
            .any(|(e, x)| e.name != x.0.as_ptr().cast()));
        PUMPS.store(0, Relaxed);
        assert_eq!(
            unsafe { music_sort_entries(entries.as_mut_ptr(), entries.len(), Some(pump)) },
            1
        );
        for (e, x) in entries.iter().zip(&expected) {
            assert!(e.name == x.0.as_ptr().cast() && e.dir == x.1, "{:?}", x.0);
        }
        // Each removal from the heap compares at least one pair of names, and
        // no pump may wait for more than one slice plus the pair that fills it.
        let (short, long) = (title.len() + 1, title.len() + 8);
        let least = (N - 2) * (2 * short + 32) / (SLICE + 2 * long + 32);
        assert!(least > 2 * (N / 128 + N / 1024 + 2));
        assert!(
            PUMPS.load(Relaxed) >= least,
            "{} {least}",
            PUMPS.load(Relaxed)
        );
    }

    #[test]
    fn rejected_arrays() {
        let mut one = [Entry {
            name: core::ptr::null(),
            dir: 0,
        }];
        unsafe {
            assert_eq!(music_sort_entries(core::ptr::null_mut(), 0, None), 1);
            assert_eq!(music_sort_entries(core::ptr::null_mut(), 1, None), 0);
            assert_eq!(music_sort_entries(one.as_mut_ptr(), 1, None), 0);
            assert_eq!(music_sort_entries(one.as_mut_ptr(), 65536, None), 0);
        }
    }
}
