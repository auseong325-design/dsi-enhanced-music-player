//! A compact index for one clear MPEG transport program. The selected video
//! and audio PIDs must contain PES starts, fixed codecs and continuous packets.
//! Merge consecutive 184-byte payloads. Otherwise a 90 MiB clip would need
//! nearly 4 MiB just to seek past the four-byte transport headers.
use super::{pts, Input, Piece, Program, Read, Span};
use core::{ffi::c_void, mem::MaybeUninit, slice};

const STRIDED: u32 = 1 << 31;

#[derive(Default)]
struct Track {
    pid: u16,
    cc: u8,
    pts: Option<i64>,
    remaining: Option<u32>,
    next_full: u32,
    bytes: u32,
    count: usize,
    last: Piece,
}

impl Track {
    fn start(&mut self, p: &[u8]) -> Option<usize> {
        if self.remaining.unwrap_or(0) != 0 || p.len() < 9 || p[6] & 0xf0 != 0x80 || p[7] >> 6 == 1
        {
            return None;
        }
        let len = u16::from_be_bytes([p[4], p[5]]) as u32;
        let head = 9 + p[8] as usize;
        if head > p.len() {
            return None;
        }
        self.remaining = if len == 0 {
            None
        } else {
            Some(len.checked_sub(head as u32 - 6)?)
        };
        if p[7] & 0x80 != 0 {
            let time = pts(p.get(9..head)?.get(..5)?.try_into().ok()?)?;
            if self.bytes == 0 {
                self.pts = Some(time);
            }
        }
        Some(head)
    }
}

fn map(
    f: &Input,
    stride: u32,
    slots: &mut [MaybeUninit<Piece>],
    silent: bool,
    mut consume: impl FnMut(bool, u32, &[u8]) -> bool,
) -> Option<Program> {
    if !matches!(stride, 188 | 192) || !f.size.is_multiple_of(stride) || f.size > 128 * 1024 * 1024
    {
        return None;
    }
    let mut tracks = [Track::default(), Track::default()];
    let mut pos = stride - 188;
    while pos < f.size {
        let packet = f.bytes::<188>(Span { pos, end: f.size })?;
        let start = pos;
        pos += stride;
        if packet[0] != 0x47 {
            return None;
        }
        let pid = u16::from_be_bytes([packet[1], packet[2]]) & 0x1fff;
        if pid < 16 || pid == 0x1fff || packet[3] & 0x10 == 0 {
            continue;
        }
        let off = if packet[3] & 0x20 != 0 {
            5 + packet[4] as usize
        } else {
            4
        };
        let mut data = packet.get(off..)?;
        let first = packet[1] & 0x40 != 0;
        let stream = if first && data.starts_with(&[0, 0, 1]) {
            match *data.get(3)? {
                0xe0..=0xef => Some(0),
                0xc0..=0xdf | 0xbd if !silent => Some(1),
                _ => None,
            }
        } else {
            None
        };
        let i = if let Some(i) = tracks.iter().position(|t| t.pid == pid) {
            if first && stream != Some(i) || (packet[3] & 15) != ((tracks[i].cc + 1) & 15) {
                return None;
            }
            i
        } else if let Some(i) = stream {
            if tracks[i].pid != 0 {
                continue;
            }
            tracks[i].pid = pid;
            i
        } else {
            continue;
        };
        if packet[1] & 0x80 != 0 || packet[3] & 0xc0 != 0 {
            return None;
        }
        let available = tracks[0].count + tracks[1].count < slots.len();
        let t = &mut tracks[i];
        t.cc = packet[3] & 15;
        if first {
            let head = t.start(data)?;
            data = data.get(head..)?;
        }
        if data.is_empty() {
            continue;
        }
        let n = data.len() as u32;
        if let Some(left) = &mut t.remaining {
            *left = left.checked_sub(n)?;
        }
        let at = start + 188 - n;
        if !consume(i != 0, at, data) {
            return None;
        }
        if n != 184 || t.next_full != at {
            if !available {
                return None;
            }
            t.last.offset = at | if n == 184 { STRIDED } else { 0 };
            t.count += 1;
        }
        t.next_full = if n == 184 { at + stride } else { 0 };
        t.bytes += n;
        t.last.end = t.bytes;
        let slot = if i == 0 {
            t.count - 1
        } else {
            slots.len() - t.count
        };
        slots[slot].write(t.last);
    }
    let [v, a] = tracks;
    if v.bytes == 0 || v.remaining.unwrap_or(0) != 0 || a.remaining.unwrap_or(0) != 0 {
        return None;
    }
    let lead = match (v.pts, a.pts) {
        (Some(video), Some(audio)) => {
            ((video - audio + (1i64 << 32)) & ((1i64 << 33) - 1)) - (1i64 << 32)
        }
        _ => 0,
    };
    if lead.abs() > 180_000 {
        return None;
    }
    let start = slots.len() - a.count;
    slots[start..].reverse();
    slots.copy_within(start.., v.count);
    Some(Program {
        video: v.count as u32,
        audio: a.count as u32,
        lead: lead as i32,
    })
}

/// # Safety
/// Context, input, packet callback, index storage and output must remain live
/// and disjoint. The callback must consume the borrowed payload synchronously.
#[no_mangle]
pub unsafe extern "C" fn music_transport(
    ctx: *mut c_void,
    read: Read,
    consume: unsafe extern "C" fn(*mut c_void, bool, *const u8, usize) -> bool,
    size: u32,
    stride: u32,
    info: *mut Program,
    slots: *mut MaybeUninit<Piece>,
    capacity: usize,
    silent: bool,
) -> bool {
    if ctx.is_null() || info.is_null() || slots.is_null() || !(1..=131_072).contains(&capacity) {
        return false;
    }
    let f = Input {
        ctx,
        read,
        size,
        remaining: 0,
    };
    let slots = unsafe { slice::from_raw_parts_mut(slots, capacity) };
    if let Some(p) = map(&f, stride, slots, silent, |audio, _, payload| unsafe {
        consume(ctx, audio, payload.as_ptr(), payload.len())
    }) {
        unsafe { info.write(p) };
        return true;
    }
    false
}

#[cfg(test)]
mod tests {
    use super::*;
    unsafe extern "C" fn read(ctx: *mut c_void, off: u32, dst: *mut u8, n: usize) -> bool {
        let bytes = unsafe { &*ctx.cast::<Vec<u8>>() };
        let Some(p) = bytes.get(off as usize..off as usize + n) else {
            return false;
        };
        unsafe { dst.copy_from_nonoverlapping(p.as_ptr(), n) };
        true
    }

    fn stream(stride: u32) -> Vec<u8> {
        let mut data = Vec::new();
        for j in 0..5 {
            data.extend_from_slice(&[0; 4][..(stride - 188) as usize]);
            let mut p = [j; 188];
            p[..4].copy_from_slice(&[0x47, if j == 0 { 0x41 } else { 1 }, 1, 0x10 + j]);
            if j == 0 {
                p[4..13].copy_from_slice(&[0, 0, 1, 0xe0, 0, 0, 0x80, 0, 0]);
            }
            data.extend_from_slice(&p);
        }
        data
    }

    fn check(data: &mut Vec<u8>, stride: u32, cancel: bool) -> Option<Piece> {
        let f = Input {
            ctx: (data as *mut Vec<u8>).cast(),
            size: data.len() as u32,
            read,
            remaining: 0,
        };
        let mut slots = [MaybeUninit::uninit(); 2];
        let mut consumed = 0;
        let p = map(&f, stride, &mut slots, false, |audio, _, b| {
            assert!(!audio);
            consumed += b.len();
            !cancel
        })?;
        assert_eq!((p.video, p.audio, consumed), (2, 0, 5 * 184 - 9));
        Some(unsafe { slots[1].assume_init() })
    }

    #[test]
    fn payload_runs_and_early_exit() {
        for stride in [188, 192] {
            let mut d = stream(stride);
            let p = check(&mut d, stride, false).unwrap();
            assert_eq!(p.offset, STRIDED | (stride * 2 - 184));
            assert_eq!(p.end, 5 * 184 - 9);
            assert!(check(&mut d, stride, true).is_none());
            d.pop();
            assert!(check(&mut d, stride, false).is_none());
        }
    }

    #[test]
    fn reject_missing_scrambled_or_invalid_payloads() {
        for (index, value) in [
            (0, 0),
            (3, 0x90),
            (12, 233),
            (188 + 3, 0x16),
            (188 + 1, 0x81),
            (188 + 3, 0x50),
        ] {
            let mut d = stream(188);
            d[index] = value;
            assert!(check(&mut d, 188, false).is_none());
        }
        let mut d = stream(188);
        d[3] = 0x30;
        d[4] = 184;
        assert!(check(&mut d, 188, false).is_none());
    }
}
