//! Pure queue traversal, CD-frame bounds, and A/B state.
//! C owns the decoder, FIFO and the audible clock.
use crate::Slot;
use core::slice;

#[no_mangle]
unsafe extern "C" fn music_next(
    slots: *const Slot,
    count: u32,
    from: u32,
    repeat: u32,
    automatic: i32,
) -> i32 {
    if slots.is_null() || from >= count || count > u16::MAX as u32 {
        return -1;
    }
    let slots = unsafe { slice::from_raw_parts(slots, count as usize) };
    if automatic != 0 && repeat == 2 {
        return from as i32;
    }
    let pos = slots[from as usize].pos as usize;
    if pos >= slots.len() {
        return -1;
    }
    let next = if pos + 1 < slots.len() {
        pos + 1
    } else if repeat == 1 || automatic == 0 {
        0
    } else {
        return -1;
    };
    let index = slots[next].order as u32;
    if index >= count {
        -1
    } else {
        index as i32
    }
}

// Reordering never moves file names or invalidates an audible decoder index.
#[no_mangle]
unsafe extern "C" fn music_move(slots: *mut Slot, count: u32, from: u32, to: u32) -> i32 {
    if slots.is_null() || from >= count || to >= count || count > u16::MAX as u32 {
        return 0;
    }
    let slots = unsafe { slice::from_raw_parts_mut(slots, count as usize) };
    let (from, to) = (from as usize, to as usize);
    let affected = from.min(to)..=from.max(to);
    if affected
        .clone()
        .any(|p| slots[p].order as usize >= slots.len())
    {
        return 0;
    }
    let item = slots[from].order;
    if to > from {
        for i in from..to {
            slots[i].order = slots[i + 1].order;
        }
    } else {
        for i in (to..from).rev() {
            slots[i + 1].order = slots[i].order;
        }
    }
    slots[to].order = item;
    for i in affected {
        slots[slots[i].order as usize].pos = i as u16;
    }
    1
}

// A centre advances by M/L input frames on each output. Use the ratio
// selected by the filter, including the carry at gapless joins. Converting
// the wall clock back through the nominal input rate drifts over long songs.
#[no_mangle]
extern "C" fn music_elapsed(output: u64, l: u32, m: u32, carry: u32) -> u64 {
    if l == 0 || m == 0 || carry >= m {
        return 0;
    }
    let scaled = output
        .saturating_mul(u64::from(m))
        .saturating_add(u64::from(carry));
    // ARM9 has a shorter division path for the common 32-bit case.
    if let Ok(short) = u32::try_from(scaled) {
        u64::from(short / l)
    } else {
        scaled / u64::from(l)
    }
}

// The first frame labelled with this millisecond. Rounding down on both
// seek and display otherwise moves the bookmark backwards on each resume.
#[no_mangle]
extern "C" fn music_seek_frame(ms: u32, rate: u32) -> u64 {
    (u64::from(ms) * u64::from(rate)).div_ceil(1000)
}

fn bounds(first: u32, last: u32, rate: u32, total: u64) -> Option<(u64, u64)> {
    if !(8000..=192000).contains(&rate) || last != 0 && last <= first {
        return None;
    }
    let frame = |v: u32| u64::from(v) * u64::from(rate) / 75;
    let start = frame(first);
    let end = match (last, total) {
        (0, n) => n,
        (n, 0) => frame(n),
        (n, t) => frame(n).min(t),
    };
    if end != 0 && start >= end {
        return None;
    }
    Some((start, end.saturating_sub(start)))
}

#[no_mangle]
unsafe extern "C" fn music_bounds(
    first: u32,
    last: u32,
    rate: u32,
    total: u64,
    start: *mut u64,
    len: *mut u64,
) -> i32 {
    let Some((s, l)) = bounds(first, last, rate, total) else {
        return 0;
    };
    if start.is_null() || len.is_null() {
        return 0;
    }
    unsafe {
        start.write(s);
        len.write(l);
    }
    1
}

#[repr(C)]
#[derive(Default)]
struct Loop {
    a: u64,
    b: u64,
    track: i32,
    phase: u32,
}
impl Loop {
    fn mark(&mut self, track: i32, frame: u64, rate: u32, total: u64) -> i32 {
        if track < 0 || rate == 0 || self.phase == 2 {
            *self = Self::default();
            return 0;
        }
        let min_len = u64::from(rate).div_ceil(4);
        let frame = if total > 0 { frame.min(total) } else { frame };
        if self.phase == 0 || self.track != track {
            if total > 0 && total - frame < min_len {
                return -1;
            }
            *self = Self {
                a: frame,
                b: 0,
                track,
                phase: 1,
            };
        } else {
            if frame.saturating_sub(self.a) < min_len {
                return -1;
            }
            self.b = frame;
            self.phase = 2;
        }
        self.phase as i32
    }
}

#[no_mangle]
unsafe extern "C" fn music_mark(
    state: *mut Loop,
    track: i32,
    frame: u64,
    rate: u32,
    total: u64,
) -> i32 {
    if state.is_null() {
        return -1;
    }
    unsafe { &mut *state }.mark(track, frame, rate, total)
}

// Compute the next decoder request in source frames. 0 marks a real
// boundary, never a request to resample a zero-length frame.
#[no_mangle]
unsafe extern "C" fn music_limit(
    state: *const Loop,
    track: i32,
    pos: u64,
    end: u64,
    want: u32,
) -> u32 {
    let stop = match unsafe { state.as_ref() } {
        Some(s) if s.phase == 2 && s.track == track => s.b,
        _ => end,
    };
    if stop == 0 {
        want
    } else {
        stop.saturating_sub(pos).min(u64::from(want)) as u32
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rational_clock() {
        let ratios = [
            (244, 41),
            (95, 22),
            (242, 61),
            (241, 81),
            (231, 107),
            (121, 61),
            (61, 41),
            (95, 88),
            (121, 122),
            (34, 63),
            (60, 121),
        ];
        for (l, m) in ratios {
            for carry in 0..m {
                for output in [
                    0,
                    1,
                    2,
                    4096,
                    171_400_000,
                    4_300_000_000,
                    u32::MAX as u64 * 4,
                ] {
                    let reference =
                        (u128::from(output) * u128::from(m) + u128::from(carry)) / u128::from(l);
                    assert_eq!(music_elapsed(output, l, m, carry), reference as u64);
                }
            }
        }
        assert_eq!(music_elapsed(1, 0, 1, 0), 0);
        assert_eq!(music_elapsed(1, 37, 12, 12), 0);
        assert_eq!(music_elapsed(u64::MAX, 1, 2, 1), u64::MAX);
        for rate in [
            8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 88200, 96000,
        ] {
            for ms in (0..2000).chain([3_600_123, 86_400_997, u32::MAX]) {
                let frame = music_seek_frame(ms, rate);
                assert_eq!(frame * 1000 / u64::from(rate), u64::from(ms));
                assert!(frame == 0 || (frame - 1) * 1000 / u64::from(rate) < u64::from(ms));
            }
        }
    }

    #[test]
    fn frames_not_wall_time() {
        assert_eq!(bounds(1, 76, 44100, 90000), Some((588, 44100)));
        assert_eq!(bounds(1, 3, 32000, 1200), Some((426, 774)));
        assert_eq!(bounds(3, 1, 32000, 0), None);
        assert_eq!(bounds(75, 0, 44100, 44100), None);
        let mut l = Loop::default();
        assert_eq!(l.mark(4, 1000, 44100, 44100), 1);
        assert_eq!(l.mark(4, 1100, 44100, 44100), -1);
        assert_eq!(l.mark(4, 18000, 44100, 44100), 2);
        assert_eq!(unsafe { music_limit(&l, 4, 17500, 44100, 4096) }, 500);
        assert_eq!(unsafe { music_limit(&l, 5, 17500, 44100, 4096) }, 4096);
        assert_eq!(l.mark(4, 18000, 44100, 44100), 0);
    }

    #[test]
    fn play_order() {
        let mut slots = [
            Slot {
                order: 0,
                pos: 0,
                offset: 5,
            },
            Slot {
                order: 1,
                pos: 1,
                offset: 8,
            },
            Slot {
                order: 2,
                pos: 2,
                offset: 9,
            },
        ];
        for (from, to) in [(2, 0), (0, 1), (0, 2), (1, 1)] {
            assert_eq!(unsafe { music_move(slots.as_mut_ptr(), 3, from, to) }, 1);
            for i in 0..3 {
                assert_eq!(slots[slots[i].order as usize].pos as usize, i);
            }
            let last = slots[2].order as u32;
            assert_eq!(unsafe { music_next(slots.as_ptr(), 3, last, 0, 1) }, -1);
            assert_eq!(
                unsafe { music_next(slots.as_ptr(), 3, last, 1, 1) },
                slots[0].order as i32
            );
            assert_eq!(
                unsafe { music_next(slots.as_ptr(), 3, last, 2, 1) },
                last as i32
            );
        }
    }
}
