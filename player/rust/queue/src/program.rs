//! Index MPEG program stream packet payloads. A picture or an MP2 frame can
//! span many PES packets, so keep a logical byte offset for each stream.
use super::{Input, Read, Span};
use core::{ffi::c_void, mem::MaybeUninit, slice};

#[path = "mpeg_ts.rs"]
mod mpeg_ts;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Piece {
    offset: u32,
    end: u32,
}

#[repr(C)]
#[derive(Default)]
pub struct Program {
    video: u32,
    audio: u32,
    lead: i32,
}

const _: () = assert!(size_of::<Program>() == 12 && size_of::<Piece>() == 8);

fn pts(v: &[u8; 5]) -> Option<i64> {
    if v[0] & v[2] & v[4] & 1 == 0 {
        return None;
    }
    Some(
        ((v[0] as i64 & 14) << 29)
            | ((u16::from_be_bytes([v[1], v[2]]) as i64 >> 1) << 15)
            | (u16::from_be_bytes([v[3], v[4]]) as i64 >> 1),
    )
}

fn payload(f: &Input, d: &mut Span) -> Option<Option<i64>> {
    let mut tag = f.bytes::<1>(*d)?[0];
    // MPEG-2 PES header.
    if tag & 0xc0 == 0x80 {
        let h = f.bytes::<3>(d.take(3)?)?;
        if tag & 0x30 != 0 || h[1] >> 6 == 1 {
            return None;
        }
        let extra = d.take(h[2] as u32)?;
        return if h[1] & 0x80 != 0 {
            Some(Some(pts(&f.bytes::<5>(extra)?)?))
        } else {
            Some(None)
        };
    }
    // MPEG-1 stuffing, optional STD field, then PTS, PTS + DTS or 0x0f.
    for _ in 0..16 {
        if tag != 0xff {
            break;
        }
        d.take(1)?;
        tag = f.bytes::<1>(*d)?[0];
    }
    if tag & 0xc0 == 0x40 {
        d.take(2)?;
        tag = f.bytes::<1>(*d)?[0];
    }
    if tag == 0x0f {
        d.take(1)?;
        return Some(None);
    }
    let n = match tag >> 4 {
        2 => 5,
        3 => 10,
        _ => return None,
    };
    Some(Some(pts(&f.bytes::<5>(d.take(n)?)?)?))
}

fn scan(
    f: &mut Input,
    slots: &mut [MaybeUninit<Piece>],
    silent: bool,
    mut video: impl FnMut(Span) -> bool,
) -> Option<Program> {
    let mut file = Span {
        pos: 0,
        end: f.size,
    };
    let mut bytes = [0u32; 2];
    let mut counts = [0usize; 2];
    let mut first = [None; 2];
    while file.len() > 0 {
        f.remaining = f.remaining.checked_sub(1)?;
        let tag = f.bytes::<4>(file.take(4)?)?;
        if tag[..3] != [0, 0, 1] {
            return None;
        }
        match tag[3] {
            0xb9 => break,
            0xba => {
                let head = f.bytes::<1>(file)?[0];
                if head >> 4 == 2 {
                    file.take(8)?;
                } else if head >> 6 == 1 {
                    let header = f.bytes::<10>(file.take(10)?)?;
                    file.take((header[9] & 7) as u32)?;
                } else {
                    return None;
                }
                continue;
            }
            0xbb..=0xff => (),
            _ => return None,
        }
        let size = f.number(file.take(2)?)?;
        let mut part = file.take(size)?;
        let track = match tag[3] {
            0xe0 => 0,
            0xbd | 0xc0..=0xdf if silent => continue,
            0xc0 => 1,
            0xbb | 0xbc | 0xbe | 0xbf => continue,
            _ => return None,
        };
        let time = payload(f, &mut part)?;
        if part.len() == 0 {
            continue;
        }
        if counts[0] + counts[1] == slots.len() {
            return None;
        }
        if counts[track] == 0 {
            first[track] = time;
        }
        let pos = if track == 0 {
            if !video(part) {
                return None;
            }
            counts[0]
        } else {
            slots.len() - 1 - counts[1]
        };
        bytes[track] += part.len();
        slots[pos].write(Piece {
            offset: part.pos,
            end: bytes[track],
        });
        counts[track] += 1;
    }
    if counts[0] == 0 {
        return None;
    }
    let lead = match (first[0], first[1]) {
        // Nearest signed difference on the 33-bit, 90 kHz clock.
        (Some(v), Some(a)) => ((v - a + (1i64 << 32)) & ((1i64 << 33) - 1)) - (1i64 << 32),
        _ => 0,
    };
    if lead.abs() > 180_000 {
        return None;
    }
    let start = slots.len() - counts[1];
    slots[start..].reverse();
    slots.copy_within(start.., counts[0]);
    Some(Program {
        video: counts[0] as u32,
        audio: counts[1] as u32,
        lead: lead as i32,
    })
}

/// # Safety
/// The C caller supplies bounded read and picture callbacks, a writable Program and a
/// disjoint array of capacity pieces. Only video + audio pieces become live.
#[no_mangle]
pub unsafe extern "C" fn music_program(
    ctx: *mut c_void,
    read: Read,
    video: unsafe extern "C" fn(*mut c_void, u32, u32) -> bool,
    size: u32,
    info: *mut Program,
    slots: *mut MaybeUninit<Piece>,
    capacity: usize,
    silent: bool,
) -> bool {
    if ctx.is_null()
        || info.is_null()
        || slots.is_null()
        || size > 128 * 1024 * 1024
        || !(1..=131_072).contains(&capacity)
    {
        return false;
    }
    let slots = unsafe { slice::from_raw_parts_mut(slots, capacity) };
    let mut f = Input {
        ctx,
        read,
        size,
        remaining: 400_000,
    };
    if let Some(result) = scan(&mut f, slots, silent, |s| unsafe {
        video(ctx, s.pos, s.len())
    }) {
        unsafe { info.write(result) };
        return true;
    }
    false
}

#[cfg(test)]
mod tests {
    use super::*;

    unsafe extern "C" fn read(ctx: *mut c_void, pos: u32, out: *mut u8, n: usize) -> bool {
        let data = unsafe { &*ctx.cast::<&[u8]>() };
        if let Some(src) = data.get(pos as usize..pos as usize + n) {
            unsafe { out.copy_from_nonoverlapping(src.as_ptr(), n) };
            return true;
        }
        false
    }

    #[test]
    fn two_tracks_both_pes_headers_and_short_input() {
        let stream = b"\0\0\x01\xba\x21\0\0\0\0\0\0\0\
                       \0\0\x01\xe0\0\x09\x21\0\x01\0\x05abcd\
                       \0\0\x01\xc0\0\x0a\x80\x80\x05\x21\0\x01\0\x01ef\
                       \0\0\x01\xe0\0\x03\x0fgh\
                       \0\0\x01\xc0\0\x02\x0fi";
        let mut ctx = &stream[..];
        let mut input = Input {
            ctx: (&mut ctx as *mut &[u8]).cast(),
            read,
            size: stream.len() as u32,
            remaining: 100,
        };
        let mut pieces = [MaybeUninit::uninit(); 6];
        let mut lengths = Vec::new();
        let result = scan(&mut input, &mut pieces, false, |s| {
            lengths.push(s.len());
            true
        })
        .unwrap();
        assert_eq!(lengths, [4, 2]);
        assert!(scan(&mut input, &mut pieces, false, |_| false).is_none());
        assert_eq!((result.video, result.audio, result.lead), (2, 2, 2));
        for (index, (end, data)) in [(4, b'a'), (6, b'g'), (2, b'e'), (3, b'i')]
            .into_iter()
            .enumerate()
        {
            let piece = unsafe { pieces[index].assume_init() };
            assert_eq!((piece.end, stream[piece.offset as usize]), (end, data));
        }
        assert!(scan(&mut input, &mut pieces[..3], false, |_| true).is_none());
        let muted = scan(&mut input, &mut pieces[..2], true, |_| true).unwrap();
        assert_eq!((muted.video, muted.audio, muted.lead), (2, 0, 0));
        input.size -= 1;
        assert!(scan(&mut input, &mut pieces, false, |_| true).is_none());
        assert_eq!(pts(&[0x2f, 0xff, 0xff, 0xff, 0xff]), Some((1i64 << 33) - 1));
    }
}
