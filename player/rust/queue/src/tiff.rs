//! TIFF strip decompression. No source-size pixel allocation: feed the
//! downsampler each time the 32 KiB history buffer fills.
use core::{ffi::c_void, mem};
use miniz_oxide::inflate::{
    core::{decompress, inflate_flags::*, DecompressorOxide},
    TINFLStatus,
};
const WINDOW: usize = 32768;
#[repr(C)]
struct Work {
    inflater: DecompressorOxide,
    input: [u8; 4096],
    history: [u8; WINDOW],
    prefix: [u16; 4096],
    suffix: [u8; 4096],
    reverse: [u8; 4096],
}
const _: DecompressorOxide = unsafe { mem::zeroed() };
const _: () = assert!(mem::align_of::<Work>() <= 8 && !mem::needs_drop::<Work>());
type Read = unsafe extern "C" fn(*mut c_void, u32, *mut u8, usize) -> bool;
type Emit = unsafe extern "C" fn(*mut c_void, *const u8, usize) -> bool;
struct Stream {
    ctx: *mut c_void,
    read: Read,
    emit: Emit,
    pos: u32,
    left: u32,
    limit: usize,
}
impl Stream {
    fn chunk(&mut self, input: &mut [u8]) -> Option<usize> {
        let n = input.len().min(self.left as usize);
        if n == 0 || !unsafe { (self.read)(self.ctx, self.pos, input.as_mut_ptr(), n) } {
            return None;
        }
        self.left -= n as u32;
        self.pos += n as u32;
        Some(n)
    }
    fn send(&mut self, b: &[u8]) -> Option<()> {
        self.limit = self.limit.checked_sub(b.len())?;
        if !b.is_empty() && !unsafe { (self.emit)(self.ctx, b.as_ptr(), b.len()) } {
            return None;
        }
        Some(())
    }
    fn zlib(&mut self, w: &mut Work) -> Option<()> {
        w.inflater.init();
        let mut at = 0;
        loop {
            let n = self.chunk(&mut w.input)?;
            let mut used = 0;
            let flags = TINFL_FLAG_PARSE_ZLIB_HEADER
                | if self.left > 0 {
                    TINFL_FLAG_HAS_MORE_INPUT
                } else {
                    0
                };
            loop {
                let (status, k, m) = decompress(
                    &mut w.inflater,
                    &w.input[used..n],
                    &mut w.history,
                    at,
                    flags,
                );
                used += k;
                self.send(&w.history[at..at + m])?;
                at = (at + m) & (WINDOW - 1);
                match status {
                    TINFLStatus::Done if used == n && self.left == 0 => return Some(()),
                    TINFLStatus::NeedsMoreInput if used == n => break,
                    TINFLStatus::HasMoreOutput if k != 0 || m != 0 => (),
                    _ => return None,
                }
            }
        }
    }
    fn lzw(&mut self, w: &mut Work) -> Option<()> {
        // TIFF 6.0 uses MSB-first codes and the early transition at 511.
        let (mut width, mut next, mut prev) = (9u32, 258usize, None);
        let (mut bits, mut acc, mut used) = (0u32, 0u32, 0usize);
        while self.left > 0 {
            let n = self.chunk(&mut w.input)?;
            for &byte in &w.input[..n] {
                acc = (acc << 8) | u32::from(byte);
                bits += 8;
                if bits < width {
                    continue;
                }
                bits -= width;
                let code = ((acc >> bits) & ((1 << width) - 1)) as usize;
                match code {
                    256 => {
                        width = 9;
                        next = 258;
                        prev = None;
                        continue;
                    }
                    257 => return self.send(&w.history[..used]),
                    _ if code > next => return None,
                    _ => (),
                }
                let repeat = code == next;
                let mut id = if repeat { prev? } else { code };
                let mut p = 4096;
                while id >= 258 {
                    if id >= next || p < 2 {
                        return None;
                    }
                    p -= 1;
                    w.reverse[p] = w.suffix[id];
                    id = w.prefix[id] as usize;
                }
                if id >= 256 {
                    return None;
                }
                p -= 1;
                w.reverse[p] = id as u8;
                if let Some(old) = prev {
                    if next == 4096 {
                        return None;
                    }
                    w.prefix[next] = old as u16;
                    w.suffix[next] = id as u8;
                    next += 1;
                    if width < 12 && next == (1 << width) - 1 {
                        width += 1;
                    }
                }
                prev = Some(code);
                if used + 4096 - p + usize::from(repeat) > WINDOW {
                    self.send(&w.history[..used])?;
                    used = 0;
                }
                let end = used + 4096 - p;
                w.history[used..end].copy_from_slice(&w.reverse[p..]);
                used = end;
                if repeat {
                    w.history[used] = id as u8;
                    used += 1;
                }
            }
        }
        None
    }
}

#[no_mangle]
pub extern "C" fn music_tiff_work() -> usize {
    mem::size_of::<Work>()
}

/// # Safety
/// The work area is a zeroed allocation of music_tiff_work() bytes, reusable
/// between strips. Callbacks borrow only the supplied slice for this call.
#[no_mangle]
pub unsafe extern "C" fn music_tiff_strip(
    ctx: *mut c_void,
    read: Read,
    emit: Emit,
    work: *mut u8,
    pos: u32,
    left: u32,
    limit: usize,
    lzw: bool,
) -> bool {
    if ctx.is_null() || work.is_null() || pos.checked_add(left).is_none() || limit == 0 {
        return false;
    }
    let mut stream = Stream {
        ctx,
        read,
        emit,
        pos,
        left,
        limit,
    };
    let w = unsafe { &mut *work.cast::<Work>() };
    let result = if lzw { stream.lzw(w) } else { stream.zlib(w) };
    result.is_some() && stream.limit == 0
}
