//! Music extensions of each player, in the order of engine/formats.h.
//! A trailing "*7" picks song 7 of a container. '*' cannot occur in a FAT name.
use core::{mem, slice};
use miniz_oxide::inflate::{
    core::{decompress, inflate_flags::*, DecompressorOxide},
    TINFLStatus,
};

const BOTH: &[&str] = &[
    "mp3", "flac", "mp2", "mp1", "mpa", "m2a", "m1a", "wav", "wave", "w64", "aif", "aiff", "aifc", "au",
    "snd", "caf", "voc", "ogg", "oga", "opus", "m4a", "m4b", "alac", "aac", "adts", "tta", "wv", "ape", "mac", "wma",
    "asf", "mid", "midi", "rmi", "kar", "rcp", "r36", "g36", "g18", "mod", "xm", "s3m", "it",
    "mtm", "669", "med", "stm", "amf", "gdm", "ult", "uni", "asy", "imf", "okt", "stx", "far",
    "ptm", "dbm", "mmd", "mmd0", "mmd1", "mmd2", "mmd3", "nst", "wow", "psm", "mdl", "umx", "rtm", "liq", "sfx", "dsm", "nsf",
    "nsfe", "gbs", "spc", "hes", "ay", "sap", "kss", "gym", "sid", "psid", "rsid", "vgm", "vgz", "brstm", "bcstm",
    "bfstm", "brwav", "bcwav", "bfwav", "dsp", "strm", "swav", "adx", "vag", "bwav", "ast",
    "sdat", "sseq", "ncsf", "minincsf", "2sf", "mini2sf", "gsf", "minigsf",
];
const DSI: &[&str] = &["mt2", "psf", "minipsf"];

pub(crate) fn music(ext: &[u8]) -> bool {
    let has = |list: &[&str]| list.iter().any(|s| s.as_bytes().eq_ignore_ascii_case(ext));
    has(BOTH) || (!cfg!(feature = "ntr") && has(DSI))
}

/// The file part of a path and the song number after the mark, or 0.
pub(crate) fn split(path: &[u8]) -> (&[u8], u32) {
    let digits = path.iter().rev().take_while(|c| c.is_ascii_digit()).count();
    let at = path.len() - digits;
    if (1..=4).contains(&digits) && at > 1 && path[at - 1] == b'*' {
        let song = path[at..].iter().fold(0, |n, c| n * 10 + (c - b'0') as u32);
        if song > 0 {
            return (&path[..at - 1], song);
        }
    }
    (path, 0)
}

/// True for a playable name, with or without a song number.
pub(crate) fn playable(path: &[u8]) -> bool {
    let file = split(path).0;
    file.iter()
        .rposition(|&c| c == b'.')
        .is_some_and(|dot| music(&file[dot + 1..]))
}

#[no_mangle]
pub extern "C" fn music_inflate_work() -> usize {
    mem::size_of::<DecompressorOxide>()
}

/// Inflate into a single output buffer that is also the history window.
/// Returns the size written, or 0 for damaged or oversized data.
/// # Safety
/// work is a zeroed, aligned area of music_inflate_work() bytes. src and dst
/// are valid, disjoint buffers. zlib selects the header and Adler check.
#[no_mangle]
pub unsafe extern "C" fn music_inflate(
    work: *mut u8,
    src: *const u8,
    len: usize,
    dst: *mut u8,
    capacity: usize,
    zlib: bool,
) -> usize {
    if work.is_null() || src.is_null() || dst.is_null() || len == 0 || capacity == 0 {
        return 0;
    }
    let state = unsafe { &mut *work.cast::<DecompressorOxide>() };
    let input = unsafe { slice::from_raw_parts(src, len) };
    let output = unsafe { slice::from_raw_parts_mut(dst, capacity) };
    let flags = TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF
        | if zlib { TINFL_FLAG_PARSE_ZLIB_HEADER } else { 0 };
    match decompress(state, input, output, 0, flags) {
        (TINFLStatus::Done, _, n) => n,
        _ => 0,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn songs_and_extensions() {
        assert_eq!(split(b"a/b.nsf*12"), (&b"a/b.nsf"[..], 12));
        assert_eq!(split(b"a/b.nsf*0"), (&b"a/b.nsf*0"[..], 0));
        assert_eq!(split(b"a/b12"), (&b"a/b12"[..], 0));
        assert!(playable(b"x/Song.NSF*3") && playable(b"b.Wv") && playable(b"c.669"));
        assert!(!playable(b"cover.jpg") && !playable(b"none") && !playable(b"x.mp4"));
        assert_eq!(playable(b"a.minipsf"), !cfg!(feature = "ntr"));
        for (i, e) in BOTH.iter().chain(DSI).enumerate() {
            assert!(!BOTH.iter().chain(DSI).skip(i + 1).any(|x| x == e), "{e}");
        }
    }
}
