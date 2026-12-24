//! Inflate one ZIP member at a time. The caller owns both allocations.
//! Use the actual output as the history buffer, so a chunk boundary can
//! never discard the previous 32 KiB needed by DEFLATE.
use core::{ffi::c_void, mem, slice};
use miniz_oxide::inflate::{
    core::{decompress, inflate_flags::*, DecompressorOxide},
    TINFLStatus,
};
type Read = unsafe extern "C" fn(*mut c_void, u32, *mut u8, usize) -> bool;
const CHUNK: usize = 4096;
#[repr(C)]
struct Work {
    state: DecompressorOxide,
    input: [u8; CHUNK],
}
const _: DecompressorOxide = unsafe { mem::zeroed() };
const _: () = assert!(mem::align_of::<Work>() <= mem::align_of::<u64>());
const _: () = assert!(!mem::needs_drop::<Work>());

#[no_mangle]
pub extern "C" fn music_zip_work() -> usize {
    mem::size_of::<Work>()
}

/// # Safety
/// mem is a fresh, zeroed, aligned work area of music_zip_work() bytes.
/// out is an exclusive initialized allocation of size bytes. The read
/// callback fills only its provided slice, pumps music and can cancel.
#[no_mangle]
pub unsafe extern "C" fn music_zip_read(
    src: *mut c_void,
    read: Read,
    mem: *mut u8,
    at: u32,
    compressed: u32,
    out: *mut u8,
    size: usize,
    expected: u32,
    deflate: bool,
) -> bool {
    unsafe { unzip(src, read, mem, at, compressed, out, size, Some(expected), deflate) }
}

/// The first bytes of a member that is longer than the buffer. Without the
/// rest there is no checksum to compare.
/// # Safety
/// As music_zip_read().
#[no_mangle]
pub unsafe extern "C" fn music_zip_start(
    src: *mut c_void,
    read: Read,
    mem: *mut u8,
    at: u32,
    compressed: u32,
    out: *mut u8,
    size: usize,
    deflate: bool,
) -> bool {
    unsafe { unzip(src, read, mem, at, compressed, out, size, None, deflate) }
}

#[allow(clippy::too_many_arguments)]
unsafe fn unzip(
    src: *mut c_void,
    read: Read,
    mem: *mut u8,
    mut at: u32,
    compressed: u32,
    out: *mut u8,
    size: usize,
    expected: Option<u32>,
    deflate: bool,
) -> bool {
    if size == 0
        || size > 32 * 1024 * 1024
        || compressed == 0
        || out.is_null()
        || at.checked_add(compressed).is_none()
        || (deflate && mem.is_null())
    {
        return false;
    }
    let dst = unsafe { slice::from_raw_parts_mut(out, size) };
    let mut crc = !0u32;
    if !deflate {
        if (compressed as usize) < size || (expected.is_some() && compressed as usize != size) {
            return false;
        }
        for piece in dst.chunks_mut(16384) {
            if !unsafe { read(src, at, piece.as_mut_ptr(), piece.len()) } {
                return false;
            }
            at += piece.len() as u32;
            crc = crate::png::crc(crc, piece);
        }
        return expected.is_none_or(|e| !crc == e);
    }
    let w = unsafe { &mut *mem.cast::<Work>() };
    let mut offset = 0;
    let end = at + compressed;
    let (mut lo, mut hi) = (0, 0);
    loop {
        if lo == hi && at < end {
            hi = CHUNK.min((end - at) as usize);
            if !unsafe { read(src, at, w.input.as_mut_ptr(), hi) } {
                return false;
            }
            at += hi as u32;
            lo = 0;
        }
        // Limit a run of identical bytes even if no new input is needed.
        let limit = size.min(offset + 16384);
        let flags = TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF
            | if at < end {
                TINFL_FLAG_HAS_MORE_INPUT
            } else {
                0
            };
        let (status, used, n) = decompress(
            &mut w.state,
            &w.input[lo..hi],
            &mut dst[..limit],
            offset,
            flags,
        );
        crc = crate::png::crc(crc, &dst[offset..offset + n]);
        offset += n;
        lo += used;
        match status {
            TINFLStatus::Done => {
                return offset == size
                    && expected.is_none_or(|e| at == end && lo == hi && !crc == e)
            }
            TINFLStatus::HasMoreOutput if offset == size && expected.is_none() => return true,
            TINFLStatus::NeedsMoreInput if at < end && lo == hi => (),
            TINFLStatus::HasMoreOutput if (n != 0 || used != 0) && offset < size => {
                if !unsafe { read(src, at, w.input.as_mut_ptr(), 0) } {
                    return false;
                }
            }
            _ => return false,
        }
    }
}

// Uncompressed TAR only. Read block headers and payload offsets, never use
// member names for filesystem access. Directory/link records are not pages.
fn octal(field: &[u8]) -> Option<u32> {
    let mut n = 0u32;
    let mut digit = false;
    let mut done = false;
    for &b in field {
        match b {
            b'0'..=b'7' if !done => {
                n = n.checked_mul(8)?.checked_add(u32::from(b - b'0'))?;
                digit = true;
            }
            0 | b' ' => done |= digit,
            _ => return None,
        }
    }
    digit.then_some(n)
}

fn tar_block(h: &[u8; 512], out: &mut [u8; 512]) -> Option<(i32, u32)> {
    if h.iter().all(|&b| b == 0) {
        return Some((-2, 0));
    }
    let check = h[..148]
        .iter()
        .chain(&h[156..])
        .fold(8 * 32, |n, &b| n + u32::from(b));
    if octal(&h[148..156])? != check {
        return None;
    }
    let bytes = octal(&h[124..136])?;
    match h[156] {
        b'L' => return Some((-3, bytes)),
        b'x' => return Some((-4, bytes)),
        0 | b'0' => {}
        b'1'..=b'6' | b'g' | b'K' => return Some((0, bytes)),
        _ => return None,
    }
    let mut at = 0;
    if &h[257..263] == b"ustar\0" && h[345] != 0 {
        let prefix = h[345..500].split(|&b| b == 0).next()?;
        at = prefix.len();
        out[..at].copy_from_slice(prefix);
        out[at] = b'/';
        at += 1;
    }
    let base = h[..100].split(|&b| b == 0).next()?;
    if base.is_empty() {
        return None;
    }
    out[at..at + base.len()].copy_from_slice(base);
    at += base.len();
    out[at] = 0;
    Some((at as i32, bytes))
}

/// # Safety
/// Caller supplies two disjoint 512-byte initialized blocks and a size word.
#[no_mangle]
pub unsafe extern "C" fn music_tar_header(
    h: *const [u8; 512],
    out: *mut [u8; 512],
    size: *mut u32,
) -> i32 {
    if h.is_null() || out.is_null() || size.is_null() {
        return -1;
    }
    let Some((status, bytes)) = tar_block(unsafe { &*h }, unsafe { &mut *out }) else {
        return -1;
    };
    unsafe {
        *size = bytes;
    }
    status
}

fn pax_path(mut body: &[u8]) -> Option<&[u8]> {
    let mut path = &b""[..];
    while !body.is_empty() {
        let space = body.iter().position(|&c| c == b' ')?;
        let n = core::str::from_utf8(&body[..space])
            .ok()?
            .parse::<usize>()
            .ok()?;
        let fields = body.get(space + 1..n)?.strip_suffix(b"\n")?;
        if let Some(value) = fields.strip_prefix(b"path=") {
            path = value;
        }
        // A size override or sparse extension changes the payload layout.
        if fields.starts_with(b"size=") || fields.starts_with(b"GNU.sparse.") {
            return None;
        }
        body = body.get(n..)?;
    }
    Some(path)
}

/// # Safety
/// The extended header and the 512-byte destination do not overlap.
#[no_mangle]
pub unsafe extern "C" fn music_tar_path(
    src: *const u8,
    n: usize,
    gnu: bool,
    out: *mut [u8; 512],
) -> i32 {
    if src.is_null() || out.is_null() || n == 0 || n > 16384 {
        return -1;
    }
    let header = unsafe { slice::from_raw_parts(src, n) };
    let Some(path) = (if gnu {
        Some(header.strip_suffix(&[0]).unwrap_or(header))
    } else {
        pax_path(header)
    }) else {
        return -1;
    };
    if path.len() > 511 || path.contains(&0) {
        return -1;
    }
    let out = unsafe { &mut *out };
    out[..path.len()].copy_from_slice(path);
    out[path.len()] = 0;
    path.len() as i32
}

#[cfg(test)]
mod tar_tests {
    use super::*;
    #[test]
    fn octal_and_checked_paths() {
        assert_eq!(octal(b"  00031\0 "), Some(25));
        assert_eq!(octal(b"5569\0"), None);
        assert_eq!(octal(b"770000000000"), None);
        assert_eq!(pax_path(b"13 path=a.jp\n"), Some(b"a.jp".as_slice()));
        assert!(pax_path(b"0 path=x\n").is_none());
        assert!(pax_path(b"12 size=123\n").is_none());
    }
}
