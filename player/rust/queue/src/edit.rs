//! Measure and fill a replacement directly from the current compact queue.
//! No row array, second copy of the strings or allocator inside Rust.
use core::{ffi::CStr, slice};
const LIMIT: usize = 4 * 1024 * 1024;

#[repr(C)]
struct Song {
    path: *const u8,
    title: *const u8,
    artist: *const u8,
    album: *const u8,
    first: u32,
    end: u32,
    track: u32,
}

#[derive(Default, Copy, Clone)]
struct Row<'a> {
    prefix: &'a [u8],
    names: [&'a [u8]; 4],
    first: u32,
    end: u32,
    track: u32,
}

impl Row<'_> {
    fn has_clip(&self) -> bool {
        self.first != 0
            || self.end != 0
            || self.track != 0
            || self.names[1..].iter().any(|s| !s.is_empty())
    }
}

// Pointers in the song reference the source collection. That collection
// outlives every row borrow, including the previous row used for deduplication.
unsafe fn added<'a>(s: &Song) -> Option<Row<'a>> {
    let mut row = Row {
        first: s.first,
        end: s.end,
        track: s.track,
        ..Row::default()
    };
    for (dst, p) in row
        .names
        .iter_mut()
        .zip([s.path, s.title, s.artist, s.album])
    {
        if !p.is_null() {
            *dst = unsafe { CStr::from_ptr(p.cast()) }.to_bytes();
        }
    }
    if row.names[0].is_empty() || row.track > 65535 || (row.end != 0 && row.first >= row.end) {
        return None;
    }
    for (i, v) in row.names.iter().enumerate() {
        if v.len() >= if i == 0 { 512 } else { 96 } || v.contains(&b'\r') || v.contains(&b'\n') {
            return None;
        }
    }
    Some(row)
}

fn string(text: &[u8], offset: usize, limit: usize) -> Option<&[u8]> {
    let rest = text.get(offset..)?;
    let n = rest[..rest.len().min(limit)].iter().position(|&b| b == 0)?;
    Some(&rest[..n])
}

struct Writer<'a> {
    out: Option<&'a mut [u8]>,
    base: usize,
    count: usize,
    clips: bool,
    used: usize,
}
impl<'a> Writer<'a> {
    fn new(out: Option<&'a mut [u8]>, count: usize, clips: bool) -> Self {
        let base = count * if clips { 32 } else { 8 };
        Self {
            out,
            count,
            clips,
            base,
            used: 0,
        }
    }

    fn put(&mut self, pos: usize, data: &[u8]) -> Option<()> {
        if let Some(b) = &mut self.out {
            b.get_mut(pos..pos + data.len())?.copy_from_slice(data);
        }
        Some(())
    }
    fn name(&mut self, prefix: &[u8], part: &[u8]) -> Option<u32> {
        let off = self.used;
        let pos = self.base + off;
        self.used += prefix.len() + part.len() + 1;
        if self.base + self.used > LIMIT {
            return None;
        }
        self.put(pos, prefix)?;
        self.put(pos + prefix.len(), part)?;
        self.put(self.base + self.used - 1, &[0])?;
        Some(off as u32)
    }

    fn row(
        &mut self,
        i: usize,
        p: usize,
        saved: &mut [u32; 4],
        previous: &Row<'_>,
        r: &Row<'_>,
    ) -> Option<()> {
        if i >= self.count
            || p >= self.count
            || r.names[0].is_empty()
            || r.names[0].len() + r.prefix.len() >= 512
        {
            return None;
        }
        for (k, off) in saved.iter_mut().enumerate() {
            let prefix = if k == 0 { r.prefix } else { &[] };
            if r.names[k].is_empty() {
                *off = 0;
            } else if r.names[k] != previous.names[k] || (k == 0 && prefix != previous.prefix) {
                *off = self.name(prefix, r.names[k])?;
            }
        }
        self.put(i * 8, &saved[0].to_le_bytes())?;
        self.put(p * 8 + 4, &(i as u16).to_le_bytes())?;
        self.put(i * 8 + 6, &(p as u16).to_le_bytes())?;
        if self.clips {
            let at = 8 * self.count + 24 * i;
            for (k, val) in [r.first, r.end, saved[1], saved[2], saved[3], r.track]
                .iter()
                .enumerate()
            {
                self.put(at + 4 * k, &val.to_le_bytes())?;
            }
        }
        Some(())
    }
}

#[repr(C)]
struct Edit {
    old: *const u8,
    bytes: u32,
    count: u32,
    clips: u32,
    add: *const Song,
    position: u32,
    shuffled: u32,
    pump: Option<extern "C" fn()>,
}

#[repr(C)]
struct Plan {
    count: u32,
    bytes: u32,
    clips: u32,
}

fn pack(
    edit: &Edit,
    old: &[u8],
    addition: Option<Row<'_>>,
    out: Option<&mut [u8]>,
) -> Option<Plan> {
    let n = edit.count as usize;
    let pos = edit.position as usize;
    let adding = addition.is_some();
    if n > 65535
        || edit.clips > 1
        || pos > n
        || (!adding && (n <= 1 || pos == n))
        || (adding && n == 65535)
    {
        return None;
    }
    let next = if adding { n + 1 } else { n - 1 };
    let before_clips = edit.clips != 0;
    let clips = before_clips || addition.is_some_and(|r| r.has_clip());
    let start = n * if before_clips { 32 } else { 8 };
    let text = old.get(start..)?;
    let dir = if n == 0 {
        &[][..]
    } else {
        string(text, 0, 512)?
    };
    let keep_prefix = !clips
        && !dir.is_empty()
        && addition.is_none_or(|r| {
            r.names[0]
                .strip_prefix(dir)
                .is_some_and(|name| !name.is_empty() && !name.contains(&b'/'))
        });
    let mut w = Writer::new(out, next, clips);
    w.name(&[], if keep_prefix { dir } else { &[] })?;
    let short = |i: usize| u16::from_le_bytes([old[i], old[i + 1]]) as usize;
    let word = |i: usize| u32::from_le_bytes([old[i], old[i + 1], old[i + 2], old[i + 3]]);
    // In shuffle mode an inserted song enters the visible order at pos,
    // and the end of the canonical order. Removing preserves both orders.
    let pivot = if adding {
        if edit.shuffled != 0 {
            n
        } else {
            pos
        }
    } else {
        short(8 * pos + 4)
    };
    if pivot >= n && !adding {
        return None;
    }
    let mut previous = Row::default();
    let mut saved = [0u32; 4];
    for i in 0..next {
        if i & 127 == 127 {
            if let Some(f) = edit.pump {
                f();
            }
        }
        let (r, p) = if i == pivot && adding {
            let mut r = addition?;
            if keep_prefix {
                r.names[0] = r.names[0].get(dir.len()..)?;
            }
            (r, pos)
        } else {
            let j = if i < pivot {
                i
            } else if adding {
                i - 1
            } else {
                i + 1
            };
            let old_pos = short(8 * j + 6);
            if old_pos >= n || short(8 * old_pos + 4) != j {
                return None;
            }
            let p = if old_pos < pos {
                old_pos
            } else if adding {
                old_pos + 1
            } else {
                old_pos.checked_sub(1)?
            };
            let mut r = Row::default();
            r.names[0] = string(text, word(j * 8) as usize, 512)?;
            if !keep_prefix {
                r.prefix = dir;
            }
            if before_clips {
                let at = 8 * n + 24 * j;
                r.first = word(at);
                r.end = word(at + 4);
                r.track = word(at + 20);
                for (k, name) in r.names.iter_mut().enumerate().skip(1) {
                    *name = string(text, word(at + 4 + 4 * k) as usize, 96)?;
                }
            }
            (r, p)
        };
        w.row(i, p, &mut saved, &previous, &r)?;
        previous = r;
    }
    Some(Plan {
        count: next as u32,
        bytes: (w.base + w.used) as u32,
        clips: clips as u32,
    })
}

// C supplies live, disjoint old storage and new output. Added strings are
// NUL-terminated and stay valid until both passes finish. Pump may only
// decode the existing queue, never change it or the song to add.
#[no_mangle]
unsafe extern "C" fn music_queue_edit(
    edit: *const Edit,
    plan: *mut Plan,
    dst: *mut u8,
    cap: usize,
) -> i32 {
    let Some(e) = (unsafe { edit.as_ref() }) else {
        return 0;
    };
    if plan.is_null()
        || e.bytes as usize > LIMIT
        || cap > LIMIT
        || (e.count != 0 && e.old.is_null())
    {
        return 0;
    }
    let old = if e.count == 0 {
        &[]
    } else {
        unsafe { slice::from_raw_parts(e.old, e.bytes as usize) }
    };
    let added = if e.add.is_null() {
        None
    } else {
        let Some(r) = (unsafe { added(&*e.add) }) else {
            return 0;
        };
        Some(r)
    };
    let output = if dst.is_null() {
        None
    } else {
        Some(unsafe { slice::from_raw_parts_mut(dst, cap) })
    };
    let Some(p) = pack(e, old, added, output) else {
        return 0;
    };
    unsafe { plan.write(p) };
    1
}

// Caller-owned, stable catalog / saved shelf. No temporary array of Song
// references is needed even for a full 20,000-track library.
#[repr(C)]
struct Source {
    ctx: *const core::ffi::c_void,
    count: u32,
    get: unsafe extern "C" fn(*const core::ffi::c_void, u32, *mut Song) -> bool,
    pump: Option<extern "C" fn()>,
}

unsafe fn collect(src: &Source, clips: bool, out: Option<&mut [u8]>) -> Option<Plan> {
    let n = src.count as usize;
    if !(1..=65535).contains(&n) {
        return None;
    }
    let filling = out.is_some();
    let mut w = Writer::new(out, n, clips);
    w.name(&[], &[])?;
    let mut saved = [0u32; 4];
    let mut previous = Row::default();
    let mut extended = false;
    for i in 0..n {
        if i & 127 == 127 {
            if let Some(f) = src.pump {
                f();
            }
        }
        let mut row = core::mem::MaybeUninit::<Song>::uninit();
        if !unsafe { (src.get)(src.ctx, i as u32, row.as_mut_ptr()) } {
            return None;
        }
        let current = unsafe { added(row.assume_init_ref()) }?;
        extended |= current.has_clip();
        w.row(i, i, &mut saved, &previous, &current)?;
        previous = current;
    }
    let size = n * if extended { 32 } else { 8 } + w.used;
    if size > LIMIT || (filling && (extended != clips || w.out.as_ref()?.len() != size)) {
        return None;
    }
    Some(Plan {
        count: src.count,
        bytes: size as u32,
        clips: extended as u32,
    })
}

// C calls twice. get must initialize all fields on success and return
// NUL-terminated strings valid through both passes. pump may decode audio
// but must not modify the source. The second call reuses the measured plan.
#[no_mangle]
unsafe extern "C" fn music_collect(
    src: *const Source,
    plan: *mut Plan,
    dst: *mut u8,
    cap: usize,
) -> i32 {
    let (Some(src), Some(plan)) = (unsafe { src.as_ref() }, unsafe { plan.as_mut() }) else {
        return 0;
    };
    let out = if dst.is_null() {
        None
    } else {
        if cap > LIMIT || cap != plan.bytes as usize || src.count != plan.count || plan.clips > 1 {
            return 0;
        }
        Some(unsafe { slice::from_raw_parts_mut(dst, cap) })
    };
    let clips = out.is_some() && plan.clips != 0;
    let Some(p) = (unsafe { collect(src, clips, out) }) else {
        return 0;
    };
    *plan = p;
    1
}
