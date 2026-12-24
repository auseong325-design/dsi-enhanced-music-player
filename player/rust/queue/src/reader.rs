//! Read-only file browser. Keep document and video entries out of music queues.
use crate::tags;
use core::{ffi::CStr, slice, str};

fn kind(path: &[u8]) -> u32 {
    let Some(dot) = path.iter().rposition(|&c| c == b'.') else {
        return 0;
    };
    let ext = &path[dot + 1..];
    let matches = |choices: &[&[u8]]| choices.iter().any(|s| ext.eq_ignore_ascii_case(s));
    if crate::formats::playable(path) {
        return 0;
    }
    if matches(&[
        b"txt", b"text", b"log", b"nfo", b"csv", b"tsv", b"srt", b"vtt", b"ass", b"lrc", b"ini",
        b"json", b"xml", b"yaml", b"yml", b"toml", b"rst",
    ]) {
        1
    } else if matches(&[b"md", b"markdown", b"mdown"]) {
        2
    } else if matches(&[b"dspg"]) {
        3
    } else if matches(&[b"pdf"]) {
        4
    } else if matches(&[
        b"mp4", b"mov", b"m4v", b"3gp", b"3g2", b"f4v", b"xvid", b"divx", b"dpg", b"mkv", b"flv",
        b"mpg", b"mpeg", b"m1v", b"m2v", b"vob", b"ts", b"mts", b"m2ts", b"h264", b"264", b"avc",
        b"webm", b"ivf", b"y4m",
    ]) {
        8
    } else if matches(&[b"avi"]) {
        5
    } else if matches(&[
        b"wmv", b"ogv", b"mxf", b"rm", b"rmvb", b"dv", b"h265", b"hevc", b"av1",
    ]) {
        6
    } else if matches(&[
        b"jpg", b"jpeg", b"jpe", b"jfif", b"mpo", b"png", b"apng", b"gif", b"bmp", b"webp", b"tga",
        b"icb", b"vda", b"vst", b"qoi", b"wbmp", b"ico", b"cur", b"tif", b"tiff", b"pcx", b"psd",
        b"dds", b"ppm", b"pgm", b"pbm", b"pnm", b"xbm", b"xpm", b"sgi", b"rgb", b"rgba", b"bw",
        b"sun", b"ras", b"dib", b"dng", b"arw", b"sr2", b"cr2", b"nef", b"nrw", b"pef", b"srw",
        b"rw2", b"orf", b"raf",
    ]) {
        9
    } else if matches(&[
        b"docx", b"pptx", b"pptm", b"ppsx", b"xlsx", b"xlsm", b"odt", b"fodt", b"hwp", b"hwt", b"hwpx", b"hml", b"epub", b"kepub", b"htm", b"html", b"xhtml",
        b"xht", b"fb2", b"fbz", b"mobi", b"prc", b"azw", b"azw3", b"kf8", b"pdb", b"tcr", b"rtf",
    ]) || (path.len() >= 8 && path[path.len() - 8..].eq_ignore_ascii_case(b".fb2.zip"))
    {
        10
    } else if matches(&[
        b"cbz", b"zip", b"cbt", b"tar", b"cbr", b"rar", b"cb7", b"7z",
    ]) {
        11
    } else if matches(&[
        b"heic", b"heif", b"hif", b"avif", b"jp2", b"j2k", b"j2c", b"jpc", b"jpf", b"jpx", b"icns",
        b"pfm",
    ]) {
        12
    } else {
        0
    }
}

/// # Safety
/// The browser passes a NUL-terminated path or NULL.
#[no_mangle]
pub unsafe extern "C" fn music_view_kind(path: *const u8) -> u32 {
    if path.is_null() {
        return 0;
    }
    kind(unsafe { CStr::from_ptr(path.cast()) }.to_bytes())
}

/// The double-byte tables of the C side. Without the Japanese ones their
/// characters stay unknown.
#[derive(Clone, Copy)]
#[repr(C)]
pub struct Tables {
    korean: *const u16,
    rows: *const u8,
    japanese: *const u16,
}
impl Tables {
    pub fn korean(&self, code: usize) -> u32 {
        if self.korean.is_null() {
            return 0;
        }
        let cp = unsafe { slice::from_raw_parts(self.korean, 126 * 190) };
        tags::valid_pair(cp, (code >> 8) as u8, code as u8).map_or(0, |c| c as u32)
    }
    pub fn shift_jis(&self, code: usize) -> u32 {
        let (a, b) = (code >> 8, code & 255);
        if a == 0 {
            return if (0xa1..0xe0).contains(&b) {
                0xff61 + b as u32 - 0xa1
            } else {
                0
            };
        }
        if a < 0x80 || b < 0x40 || b == 0x7f || b > 0xfc || self.rows.is_null() {
            return 0;
        }
        let rows = unsafe { slice::from_raw_parts(self.rows, 128) };
        let table = unsafe { slice::from_raw_parts(self.japanese, 47 * 188) };
        match rows[a - 0x80] as usize {
            0 => 0,
            row => table[(row - 1) * 188 + b - 0x40 - (b > 0x7f) as usize] as u32,
        }
    }
    /// JIS X 0208 with both high bits set.
    pub fn euc_jp(&self, code: usize) -> u32 {
        let (a, b) = (code >> 8, code & 255);
        if a == 0x8e && b >= 0xa1 {
            return self.shift_jis(b);
        }
        if !(0xa1..0xff).contains(&a) || !(0xa1..0xff).contains(&b) {
            return 0;
        }
        self.jis((a - 0xa1) * 94 + b - 0xa1)
    }
    /// Counted through the rows of 94 characters.
    pub fn jis(&self, n: usize) -> u32 {
        let (row, col) = (n / 188, n % 188);
        let a = row + if row < 31 { 0x81 } else { 0xc1 };
        self.shift_jis(a << 8 | (col + 0x40 + (col >= 0x3f) as usize))
    }
    pub fn ksx(&self, n: usize) -> u32 {
        self.korean((n / 94 + 0xa1) << 8 | (n % 94 + 0xa1))
    }
    /// The Hangul that CP949 adds, counted from 0x8141.
    pub fn uhc(&self, n: usize) -> u32 {
        let (a, t) = if n < 32 * 178 {
            (0x81 + n / 178, n % 178)
        } else {
            let n = n - 32 * 178;
            (0xa1 + n / 84, n % 84)
        };
        let b = match t {
            0..=25 => 0x41 + t,
            26..=51 => 0x61 + t - 26,
            _ => 0x81 + t - 52,
        };
        self.korean(a << 8 | b)
    }
}

const MAX_TEXT: usize = 2 * 1024 * 1024;

#[derive(Clone, Copy, PartialEq, Debug)]
enum Code {
    Utf16,
    Korean,
    ShiftJis,
    EucJp,
}

/// What a text without a mark is written in. Korean is the usual one here:
/// a file that is valid CP949 only becomes Japanese if it would make no
/// sense in Korean. Also returns the number of narrow katakana.
fn detect(src: &[u8], t: &Tables) -> Option<(Code, usize)> {
    let korean = pairs(src, |a, b| {
        t.korean((a as usize) << 8 | b as usize) != 0
    });
    if t.rows.is_null() {
        return korean.then_some((Code::Korean, 0));
    }
    // Shift-JIS: narrow katakana are single bytes, kana have the leads 82, 83.
    let (mut i, mut narrow, mut kana, mut all, mut odd, mut hangul) = (0, 0, 0, 0, 0, 0);
    let mut sound = true;
    while let Some(&a) = src.get(i) {
        i += 1;
        match a {
            0..=0x7f => continue,
            0xa1..=0xdf => {
                narrow += 1;
                continue;
            }
            _ => (),
        }
        let Some(&b) = src.get(i).filter(|b| (0x40..0xfd).contains(*b) && **b != 0x7f) else {
            sound = false;
            break;
        };
        if !matches!(a, 0x81..=0x9f | 0xe0..=0xfc) {
            sound = false;
            break;
        }
        i += 1;
        all += 1;
        odd += (t.shift_jis((a as usize) << 8 | b as usize) == 0) as usize;
        kana += (a == 0x82 && b >= 0x9f || a == 0x83 && b <= 0x96) as usize;
    }
    if sound && kana >= 2 && kana * 5 >= all && narrow <= kana && odd * 200 <= all {
        // The syllables of common words are the ones of KS X 1001.
        let mut i = 0;
        while korean && i < src.len() {
            if src[i] < 128 {
                i += 1;
                continue;
            }
            hangul += ((0xb0..=0xc8).contains(&src[i]) && src[i + 1] >= 0xa1) as usize;
            i += 2;
        }
        if !korean || hangul == 0 {
            return Some((Code::ShiftJis, narrow));
        }
    }
    // EUC-JP: nearly always valid CP949 as well, with the kana as single
    // letters. The second half of them are letters no longer in use.
    let (mut kana, mut old, mut seen, mut all, mut odd, mut narrow) = (0, 0, 0u128, 0, 0, 0);
    let japanese = pairs(src, |a, b| {
        all += 1;
        if a == 0x8e {
            narrow += 1;
            return (0xa1..0xe0).contains(&b);
        }
        odd += (t.euc_jp((a as usize) << 8 | b as usize) == 0) as usize;
        if a == 0xa4 || a == 0xa5 {
            kana += 1;
            old += (a == 0xa4 && b >= 0xd5) as usize;
            seen |= 1 << (b & 127);
        }
        a >= 0xa1 && b >= 0xa1
    });
    if japanese
        && odd * 200 <= all
        && kana * 3 >= all
        && (!korean || old * 8 >= kana && old >= 4 && seen.count_ones() >= 10)
        && kana >= 4
    {
        return Some((Code::EucJp, narrow));
    }
    korean.then_some((Code::Korean, 0))
}

fn pairs(src: &[u8], mut valid: impl FnMut(u8, u8) -> bool) -> bool {
    let mut bytes = src.iter();
    while let Some(&a) = bytes.next() {
        if a >= 128 && !bytes.next().is_some_and(|&b| valid(a, b)) {
            return false;
        }
    }
    true
}

/// Text of a file as UTF-8. Return 0 for an in-place UTF-8 buffer, positive
/// for converted capacity, negative for invalid input. UTF-16 needs a BOM.
/// Never guess binary as text.
/// # Safety
/// Input and output do not overlap. The tables are those of the C side.
/// pump may refill music, but must not mutate any of those buffers.
#[no_mangle]
pub unsafe extern "C" fn music_text(
    src: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    tables: *const Tables,
    pump: Option<extern "C" fn()>,
) -> i32 {
    if src.is_null() || n > MAX_TEXT || tables.is_null() || unsafe { (*tables).korean.is_null() } {
        return -1;
    }
    let src = unsafe { slice::from_raw_parts(src, n) };
    let t = unsafe { *tables };
    let utf16 = src.starts_with(&[0xff, 0xfe]) || src.starts_with(&[0xfe, 0xff]);
    let (code, narrow) = if !utf16 {
        if src.contains(&0) {
            return -1;
        }
        if str::from_utf8(src).is_ok() {
            return 0;
        }
        let Some(found) = detect(src, &t) else {
            return -1;
        };
        found
    } else if n % 2 != 0 {
        return -1;
    } else {
        (Code::Utf16, 0)
    };
    let need = n * 3 / 2 + narrow * 2 + 1;
    if dst.is_null() {
        return need as i32;
    }
    if cap < need || cap > MAX_TEXT * 3 + 1 {
        return -1;
    }
    let out = unsafe { slice::from_raw_parts_mut(dst, cap) };
    let mut used = 0;
    let mut next_pump = 8192;
    let mut put = |c: char| {
        if c == '\0' || used + c.len_utf8() >= out.len() {
            return false;
        }
        used += c.encode_utf8(&mut out[used..]).len();
        if used >= next_pump {
            if let Some(pump) = pump {
                pump();
            }
            next_pump += 8192;
        }
        true
    };
    if utf16 {
        let words = src[2..].as_chunks::<2>().0.iter().map(|b| {
            if src[0] == 0xff {
                u16::from_le_bytes(*b)
            } else {
                u16::from_be_bytes(*b)
            }
        });
        for c in char::decode_utf16(words) {
            if !put(c.unwrap_or(char::REPLACEMENT_CHARACTER)) {
                return -1;
            }
        }
    } else {
        let mut bytes = src.iter().copied();
        while let Some(a) = bytes.next() {
            let single = a < 128 || code == Code::ShiftJis && (0xa1..0xe0).contains(&a);
            let c = match (single, code) {
                (true, _) if a < 128 => a as u32,
                (true, _) => t.shift_jis(a as usize),
                _ => {
                    let Some(b) = bytes.next() else {
                        return -1;
                    };
                    let pair = (a as usize) << 8 | b as usize;
                    match code {
                        Code::ShiftJis => t.shift_jis(pair),
                        Code::EucJp => t.euc_jp(pair),
                        _ => t.korean(pair),
                    }
                }
            };
            if !put(char::from_u32(c).filter(|c| *c != '\0').unwrap_or('〓')) {
                return -1;
            }
        }
    }
    out[used] = 0;
    used as i32
}

/// The same without the Japanese tables.
/// # Safety
/// As music_text(). cp points at the shared 126x190 table.
#[no_mangle]
pub unsafe extern "C" fn music_document(
    src: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    cp: *const u16,
    pump: Option<extern "C" fn()>,
) -> i32 {
    let tables = Tables {
        korean: cp,
        rows: core::ptr::null(),
        japanese: core::ptr::null(),
    };
    unsafe { music_text(src, n, dst, cap, &tables, pump) }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn extensions_and_bounded_text() {
        for (p, k) in [
            ("dir/a.mD", 2),
            ("file.avi", 5),
            ("clip.Mp4", 8),
            ("a.mkv", 8),
            ("old.flv", 8),
            ("clip.webm", 8),
            ("clip.ivf", 8),
            ("raw.y4m", 8),
            ("novel.pdf", 4),
            ("Film.MpG", 8),
            ("clip.m1v", 8),
            ("disc.M2V", 8),
            ("raw.H264", 8),
            ("clip.Ts", 8),
            ("clip.m2ts", 8),
            ("song.mp3", 0),
            ("track.M4A", 0),
            ("file.dspg", 3),
            ("title.txt.mp3", 0),
            ("a.txt", 1),
            ("cover.JpEg", 9),
            ("clip.gif", 9),
            ("book.FB2.ZIP", 10),
            ("one.EpUb", 10),
            ("pocket.mobi", 10),
            ("book.CbZ", 11),
            ("photo.HEIC", 12),
        ] {
            assert_eq!(kind(p.as_bytes()), k);
        }
        let mut cp = [0u16; 126 * 190];
        cp[(0xb0 - 0x81) * 190 + 0xa1 - 0x41] = '가' as u16;
        let mut out = [0; 20];
        let read = |b: &[u8], dst: &mut [u8]| unsafe {
            music_document(
                b.as_ptr(),
                b.len(),
                dst.as_mut_ptr(),
                dst.len(),
                cp.as_ptr(),
                None,
            )
        };
        for bytes in [
            &[0xff, 0xfe, 0, 0xac][..],
            &[0xfe, 0xff, 0xac, 0],
            &[0xb0, 0xa1],
        ] {
            assert_eq!(read(bytes, &mut out), 3);
            assert_eq!(&out[..4], "가\0".as_bytes());
            assert_eq!(read(bytes, &mut out[..2]), -1);
        }
        assert_eq!(read(b"hello", &mut out), 0);
        for broken in [&[0xfe, 0xff, 1][..], b"a\0b", &[0xaa], &[0xff, 0xfe, 0, 0]] {
            assert_eq!(read(broken, &mut out), -1);
        }
    }
}
