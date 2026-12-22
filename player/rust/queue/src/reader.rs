//! Read-only file browser. Keep document and video entries out of music queues.
use crate::tags;
use core::{ffi::CStr, slice, str};

fn kind(path: &[u8]) -> u32 {
    let Some(dot) = path.iter().rposition(|&c| c == b'.') else {
        return 0;
    };
    let ext = &path[dot + 1..];
    let matches = |choices: &[&[u8]]| choices.iter().any(|s| ext.eq_ignore_ascii_case(s));
    if matches(&[b"mp3", b"flac"]) || (cfg!(feature = "ntr") && matches(&[b"wav", b"mod", b"xm", b"s3m", b"nsf", b"gbs", b"vgm"])) {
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
        b"wmv", b"ogv", b"asf", b"mxf", b"ogg", b"rm", b"rmvb", b"dv", b"h265", b"hevc", b"av1",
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
        b"docx", b"odt", b"fodt", b"hwpx", b"hml", b"epub", b"kepub", b"htm", b"html", b"xhtml",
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

const MAX_TEXT: usize = 2 * 1024 * 1024;

/// Return 0 for an in-place UTF-8 buffer, positive for converted capacity,
/// negative for invalid input. UTF-16 needs a BOM. Never guess binary as text.
/// # Safety
/// Input and output do not overlap. cp points at the shared 126x190 table.
/// pump may refill music, but must not mutate any of those buffers.
#[no_mangle]
pub unsafe extern "C" fn music_document(
    src: *const u8,
    n: usize,
    dst: *mut u8,
    cap: usize,
    cp: *const u16,
    pump: Option<extern "C" fn()>,
) -> i32 {
    if src.is_null() || n > MAX_TEXT || cp.is_null() {
        return -1;
    }
    let src = unsafe { slice::from_raw_parts(src, n) };
    let cp = unsafe { slice::from_raw_parts(cp, 126 * 190) };
    let utf16 = src.starts_with(&[0xff, 0xfe]) || src.starts_with(&[0xfe, 0xff]);
    if !utf16 {
        if src.contains(&0) {
            return -1;
        }
        if str::from_utf8(src).is_ok() {
            return 0;
        }
    } else if n % 2 != 0 {
        return -1;
    }
    let need = n * 3 / 2 + 1;
    if dst.is_null() {
        return need as i32;
    }
    if cap < need || cap > MAX_TEXT * 3 / 2 + 1 {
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
            let c = if a < 128 {
                a as char
            } else {
                let Some(c) = bytes.next().and_then(|b| tags::valid_pair(cp, a, b)) else {
                    return -1;
                };
                c
            };
            if !put(c) {
                return -1;
            }
        }
    }
    out[used] = 0;
    used as i32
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
