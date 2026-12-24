//! Animated memos (.ppm with the magic "PARA"): two 1-bit layers per frame,
//! packed by lines and XORed with the frame before, and 4-bit ADPCM sound.
//! Written from the public format notes of the Flipnote Collective and DSiBrew.
//! C owns one block: both layers, the ADPCM marks and the whole file.
use core::{char, slice};

const MAX_FILE: usize = 1 << 20;
const MAX_FRAMES: usize = 4096; // The editor stops at 999
const HEADER: usize = 0x6a8;
const LAYER: usize = 6144;
const ROW: usize = 32;
const RATE: u32 = 8192;
const MARK: u32 = 4096; // Samples between two saved ADPCM states
const NAME: usize = 32;

const LOOP: u32 = 1;
const LOCKED: u32 = 2;
const HIDE_FRONT: u32 = 4;
const HIDE_BACK: u32 = 8;
const SOUND: u32 = 16;
const DAMAGED: u32 = 32;

type Pump = Option<extern "C" fn()>;

#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Voice {
    at: u32, // Next nibble and the end, counted from the start of the file
    end: u32,
    value: i32,
    index: i32,
}

/// The same layout as memo_t in memo_ppm.twl.c. Offsets are from the file start.
#[repr(C)]
struct Memo {
    file: *const u8,
    size: u32,
    layers: *mut u8,
    marks: *mut u32,
    mark_cap: u32,
    frames: u32,
    speed: u32, // Frames in 100 seconds
    recorded: u32,
    thumbnail: u32,
    flags: u32,
    modified: u32, // Seconds since 2000
    author: [u8; NAME],
    original: [u8; NAME],
    data: u32,
    data_end: u32,
    triggers: u32,
    track: [u32; 4], // Music, effects 1 to 3
    length: [u32; 4],
    // Sound position
    sample: u32,
    frame: u32, // The next frame that can start an effect
    fraction: u32,
    before: i32,
    after: i32,
    voice: [Voice; 4],
    known: u32,
}

const STEPS: [u16; 89] = [
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
    494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
    2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493,
    10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
];
const TURN: [i8; 8] = [-1, -1, -1, -1, 2, 4, 6, 8];
const SPEEDS: [u32; 8] = [3000, 2000, 1200, 600, 400, 200, 100, 50];
// Blue, green, red with 5 bits each and the opaque bit.
const THUMB: [u16; 16] = [
    0xffff, 0xa94a, 0xffff, 0xce73, 0xa13f, 0xa559, 0xd6bf, 0x83e0, 0xfd09, 0xdd2a, 0xfeb5, 0x83e0,
    0xd956, 0x83e0, 0x83e0, 0x83e0,
];

fn u16_at(f: &[u8], at: usize) -> Option<u32> {
    Some(u32::from(u16::from_le_bytes(f.get(at..at + 2)?.try_into().ok()?)))
}

fn u32_at(f: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_le_bytes(f.get(at..at.checked_add(4)?)?.try_into().ok()?))
}

// Ten UTF-16 characters. The console's own symbols have no code of their own.
fn name(f: &[u8], at: usize) -> [u8; NAME] {
    let mut out = [0; NAME];
    let mut n = 0;
    let words = f.get(at..at + 22).unwrap_or_default().as_chunks::<2>().0;
    for c in char::decode_utf16(words.iter().map(|w| u16::from_le_bytes(*w))) {
        let c = c.unwrap_or('?');
        if c == '\0' {
            break;
        }
        let hidden = c.is_control() || ('\u{e000}'..='\u{f8ff}').contains(&c);
        if !hidden && n + c.len_utf8() < NAME {
            n += c.encode_utf8(&mut out[n..]).len();
        }
    }
    out
}

struct Frame<'a> {
    head: u8,
    shift: (i32, i32),
    kinds: &'a [u8],
    lines: &'a [u8],
}

impl Frame<'_> {
    fn is_key(&self) -> bool {
        self.head & 0x80 != 0
    }
}

fn frame<'a>(m: &Memo, f: &'a [u8], index: usize) -> Option<Frame<'a>> {
    let table = u32_at(f, HEADER + index * 4)? as usize;
    let end = m.data_end as usize;
    let mut at = (m.data as usize).checked_add(table)?;
    let body = f.get(..end)?;
    let head = *body.get(at)?;
    at += 1;
    let mut shift = (0, 0);
    if head & 0x80 == 0 && head & 0x60 != 0 {
        let v = body.get(at..at + 2)?;
        shift = (i32::from(v[0] as i8), i32::from(v[1] as i8));
        at += 2;
    }
    Some(Frame {
        head,
        shift,
        kinds: body.get(at..at + 96)?,
        lines: body.get(at + 96..)?,
    })
}

// The bytes of a line behind its kind, and the flags of its 8-pixel chunks.
fn line_size(kind: u8, lines: &[u8]) -> Option<(usize, u32)> {
    match kind {
        0 => Some((0, 0)),
        3 => Some((ROW, 0)),
        _ => {
            let flags = u32::from_be_bytes(lines.get(..4)?.try_into().ok()?);
            let (mut left, mut n) = (flags, 4);
            while left != 0 {
                left &= left - 1;
                n += 1;
            }
            Some((n, flags))
        }
    }
}

fn valid(frame: &Frame) -> bool {
    let mut lines = frame.lines;
    for &kinds in frame.kinds {
        for shift in [0, 2, 4, 6] {
            let rest = line_size(kinds >> shift & 3, lines).and_then(|(n, _)| lines.get(n..));
            let Some(rest) = rest else { return false };
            lines = rest;
        }
    }
    true
}

// XOR the lines of a frame onto what is there. False: damaged, drawn in part.
fn draw(frame: &Frame, layers: &mut [u8]) -> bool {
    let mut lines = frame.lines;
    for (i, row) in layers.as_chunks_mut::<ROW>().0.iter_mut().enumerate() {
        let kind = frame.kinds[i / 4] >> (i % 4 * 2) & 3;
        if kind == 0 {
            continue;
        }
        let Some((n, mut flags)) = line_size(kind, lines) else {
            return false;
        };
        if lines.len() < n {
            return false;
        }
        let (data, rest) = lines.split_at(n);
        lines = rest;
        if kind == 3 {
            for (d, s) in row.iter_mut().zip(data) {
                *d ^= s;
            }
            continue;
        }
        if kind == 2 {
            // Chunks without data are filled.
            for (x, d) in row.iter_mut().enumerate() {
                if flags & 0x8000_0000 >> x == 0 {
                    *d ^= 0xff;
                }
            }
        }
        for s in &data[4..] {
            let x = flags.leading_zeros();
            flags ^= 0x8000_0000 >> x;
            row[x as usize] ^= s;
        }
    }
    true
}

fn shifted(row: &[u8; ROW], dx: i32) -> [u8; ROW] {
    let word = |i: i32| {
        if !(0..8).contains(&i) {
            return 0;
        }
        let at = i as usize * 4;
        u32::from_le_bytes([row[at], row[at + 1], row[at + 2], row[at + 3]])
    };
    let (whole, bits) = (dx.div_euclid(32), dx.rem_euclid(32) as u32);
    let mut out = [0; ROW];
    for (i, d) in out.as_chunks_mut::<4>().0.iter_mut().enumerate() {
        let from = i as i32 - whole;
        let mut v = word(from) << bits;
        if bits != 0 {
            v |= word(from - 1) >> (32 - bits);
        }
        *d = v.to_le_bytes();
    }
    out
}

// Move the picture of one layer in place. Uncovered pixels become empty.
fn slide(layer: &mut [u8], (dx, dy): (i32, i32)) {
    let rows = layer.as_chunks_mut::<ROW>().0;
    let count = rows.len() as i32;
    for i in 0..count {
        let y = if dy > 0 { count - 1 - i } else { i };
        let from = y - dy;
        rows[y as usize] = if (0..count).contains(&from) {
            shifted(&rows[from as usize], dx)
        } else {
            [0; ROW]
        };
    }
}

impl Memo {
    // The first sample of a frame. Both factors keep this below 2^32.
    fn start(&self, frame: u32) -> u32 {
        frame * (RATE * 100) / self.speed
    }

    fn step(&self) -> u32 {
        (self.speed << 16) / self.recorded
    }

    // What the head of the file says: names, number of frames and thumbnail
    fn card(&mut self, f: &[u8]) -> Option<()> {
        if !f.starts_with(b"PARA") {
            return None;
        }
        self.frames = u16_at(f, 12)? + 1;
        self.thumbnail = u16_at(f, 0x12)?;
        self.modified = u32_at(f, 0x9a)?;
        self.original = name(f, 0x14);
        self.author = name(f, 0x40);
        if self.author[0] == 0 {
            self.author = self.original;
        }
        Some(())
    }

    fn open(&mut self, f: &[u8], pump: Pump) -> Option<()> {
        if f.len() < HEADER {
            return None;
        }
        self.card(f)?;
        let frames = self.frames as usize;
        let table = u16_at(f, 0x6a0)? as usize;
        let flags = u16_at(f, 0x6a6)?;
        let animation = u32_at(f, 4)? as usize;
        if frames > MAX_FRAMES || table < frames * 4 || animation > MAX_FILE {
            return None;
        }
        self.flags = 0;
        for (bit, flag) in [(2, LOOP), (16, HIDE_FRONT), (32, HIDE_BACK)] {
            if flags & bit != 0 {
                self.flags |= flag;
            }
        }
        if u16_at(f, 0x10)? != 0 {
            self.flags |= LOCKED;
        }
        let sound = 0x6a0 + animation;
        self.data = (HEADER + table) as u32;
        self.data_end = sound.min(f.len()) as u32;
        // Keep what is in front of the first damaged frame.
        self.frames = 0;
        for i in 0..frames {
            if !frame(self, f, i).is_some_and(|v| valid(&v)) {
                self.flags |= DAMAGED;
                break;
            }
            self.frames += 1;
            if i % 16 == 15 {
                if let Some(pump) = pump {
                    pump();
                }
            }
        }
        if self.frames == 0 {
            return None;
        }
        self.speed = 1200;
        self.recorded = 1200;
        self.track = [0; 4];
        self.length = [0; 4];
        self.triggers = 0;
        let header = (sound + frames).next_multiple_of(4);
        if f.len() < header + 32 {
            self.flags |= DAMAGED;
        } else {
            let speed = |at: usize| SPEEDS.get(f[at] as usize).copied();
            self.speed = speed(header + 16).unwrap_or(1200);
            self.recorded = speed(header + 17).unwrap_or(self.speed);
            self.triggers = sound as u32;
            let mut at = header + 32;
            for i in 0..4 {
                let size = u32_at(f, header + i * 4)? as usize;
                let room = f.len() - at;
                if size > room {
                    self.flags |= DAMAGED;
                }
                let size = size.min(room);
                // Four bytes of decoder state come first.
                if size > 4 && f[at + 2] < 89 {
                    self.track[i] = at as u32;
                    self.length[i] = size as u32;
                    self.flags |= SOUND;
                }
                at += size;
            }
        }
        self.thumbnail = self.thumbnail.min(self.frames - 1);
        Some(())
    }

    fn voice(&self, f: &[u8], track: usize) -> Voice {
        let (at, n) = (self.track[track], self.length[track]);
        if n == 0 {
            return Voice::default();
        }
        let p = at as usize;
        Voice {
            at: (at + 4) * 2,
            end: (at + n) * 2,
            value: i32::from(i16::from_le_bytes([f[p], f[p + 1]])),
            index: i32::from(f[p + 2]),
        }
    }

    fn seek(&mut self, f: &[u8], marks: &mut [u32], frame: u32, pump: Pump) {
        let frame = frame.min(self.frames);
        self.sample = self.start(frame);
        self.frame = frame;
        // Effects that are still sounding.
        for i in 1..4 {
            self.voice[i] = Voice::default();
            let bit = 1 << (i - 1);
            let on = |n: &u32| f.get((self.triggers + n) as usize).is_some_and(|b| b & bit != 0);
            if self.length[i] == 0 {
                continue;
            }
            if let Some(from) = (0..frame).rev().find(on) {
                let mut v = self.voice(f, i);
                let past = self.sample - self.start(from);
                if past < v.end - v.at {
                    for n in 1..=past {
                        v.next(f);
                        if n % 2048 == 0 {
                            if let Some(pump) = pump {
                                pump();
                            }
                        }
                    }
                    self.voice[i] = v;
                }
            }
        }
        // The music restarts from the nearest saved state.
        let first = self.voice(f, 0);
        self.voice[0] = first;
        let at = u64::from(self.sample) * u64::from(self.step());
        self.fraction = at as u32 & 0xffff;
        let want = (at >> 16).min(u64::from(first.end - first.at)) as u32;
        let mark = (want / MARK).min(self.known);
        if mark > 0 {
            let v = marks[mark as usize - 1];
            self.voice[0].at += mark * MARK;
            self.voice[0].value = i32::from(v as u16 as i16);
            self.voice[0].index = (v >> 16) as i32;
        }
        while self.voice[0].at < first.at + want {
            self.music(f, marks, first.at);
            if self.voice[0].at.is_multiple_of(MARK) {
                if let Some(pump) = pump {
                    pump();
                }
            }
        }
        self.before = self.music(f, marks, first.at);
        self.after = self.music(f, marks, first.at);
    }

    // The next music sample. Saves the state at every 4096th one.
    fn music(&mut self, f: &[u8], marks: &mut [u32], first: u32) -> i32 {
        let v = &mut self.voice[0];
        let out = v.next(f);
        let past = v.at - first;
        if past.is_multiple_of(MARK) && past / MARK == self.known + 1 {
            if let Some(m) = marks.get_mut(self.known as usize) {
                *m = u32::from(v.value as u16) | (v.index as u32) << 16;
                self.known += 1;
            }
        }
        out
    }

    fn mix(&mut self, f: &[u8], marks: &mut [u32], out: &mut [i16]) -> usize {
        let end = self.start(self.frames);
        let first = if self.length[0] > 0 { (self.track[0] + 4) * 2 } else { 0 };
        let step = self.step();
        let mut done = 0;
        while done < out.len() && self.sample < end {
            if self.frame < self.frames && self.sample == self.start(self.frame) {
                let on = f.get((self.triggers + self.frame) as usize);
                for i in 1..4 {
                    if self.length[i] > 0 && on.is_some_and(|b| b & 1 << (i - 1) != 0) {
                        self.voice[i] = self.voice(f, i);
                    }
                }
                self.frame += 1;
            }
            let until = self.start(self.frame).min(end) - self.sample;
            let n = (until as usize).min(out.len() - done);
            let part = &mut out[done..done + n];
            if self.voice[0].at == 0 {
                part.fill(0);
            } else {
                for s in part.iter_mut() {
                    let slope = (self.after - self.before) * (self.fraction >> 4) as i32;
                    *s = (self.before + (slope >> 12)) as i16;
                    self.fraction += step;
                    while self.fraction >= 0x10000 {
                        self.fraction -= 0x10000;
                        self.before = self.after;
                        self.after = self.music(f, marks, first);
                    }
                }
            }
            for v in &mut self.voice[1..] {
                if v.at < v.end {
                    for s in part.iter_mut() {
                        *s = s.saturating_add(v.next(f) as i16);
                    }
                }
            }
            done += n;
            self.sample += n as u32;
        }
        done
    }
}

impl Voice {
    // Silence behind the end.
    fn next(&mut self, f: &[u8]) -> i32 {
        if self.at >= self.end {
            return 0;
        }
        let byte = u32::from(f[(self.at >> 1) as usize]);
        let code = if self.at & 1 == 0 { byte } else { byte >> 4 };
        self.at += 1;
        let step = i32::from(STEPS[self.index as usize]);
        let mut delta = step >> 3;
        if code & 1 != 0 {
            delta += step >> 2;
        }
        if code & 2 != 0 {
            delta += step >> 1;
        }
        if code & 4 != 0 {
            delta += step;
        }
        let value = self.value + if code & 8 != 0 { -delta } else { delta };
        self.value = value.clamp(-32768, 32767);
        self.index = (self.index + i32::from(TURN[code as usize & 7])).clamp(0, 88);
        self.value
    }
}

unsafe fn file<'a>(m: &Memo) -> Option<&'a [u8]> {
    if m.file.is_null() || m.size as usize > MAX_FILE {
        return None;
    }
    Some(unsafe { slice::from_raw_parts(m.file, m.size as usize) })
}

/// # Safety
/// m is a writable memo_t whose file, layers and marks are live blocks of the
/// given sizes, for this and for every other call below. Nothing is kept.
#[no_mangle]
unsafe extern "C" fn music_memo_open(m: *mut Memo, pump: Pump) -> bool {
    let Some(m) = (unsafe { m.as_mut() }) else {
        return false;
    };
    let Some(f) = (unsafe { file(m) }) else {
        return false;
    };
    m.known = 0;
    m.open(f, pump).is_some()
}

/// Only names, number of frames and thumbnail: the first PPM_HEAD bytes of a
/// file are enough.
/// # Safety
/// See music_memo_open. Layers and marks are not used.
#[no_mangle]
unsafe extern "C" fn music_memo_card(m: *mut Memo) -> bool {
    let Some(m) = (unsafe { m.as_mut() }) else {
        return false;
    };
    let Some(f) = (unsafe { file(m) }) else {
        return false;
    };
    m.card(f).is_some()
}

/// The last frame at or before index that needs no other one.
/// # Safety
/// See music_memo_open, which must have succeeded.
#[no_mangle]
unsafe extern "C" fn music_memo_key(m: *const Memo, index: u32) -> u32 {
    let Some(m) = (unsafe { m.as_ref() }) else {
        return 0;
    };
    let Some(f) = (unsafe { file(m) }) else {
        return 0;
    };
    (0..=index)
        .rev()
        .find(|&i| frame(m, f, i as usize).is_none_or(|v| v.is_key()))
        .unwrap_or(0)
}

/// Turn the layers from frame index-1 into frame index. Returns its header
/// byte (paper and pens) or -1.
/// # Safety
/// See music_memo_open, which must have succeeded.
#[no_mangle]
unsafe extern "C" fn music_memo_frame(m: *const Memo, index: u32) -> i32 {
    let Some(m) = (unsafe { m.as_ref() }) else {
        return -1;
    };
    let Some(f) = (unsafe { file(m) }) else {
        return -1;
    };
    if index >= m.frames || m.layers.is_null() {
        return -1;
    }
    let layers = unsafe { slice::from_raw_parts_mut(m.layers, 2 * LAYER) };
    let Some(v) = frame(m, f, index as usize) else {
        return -1;
    };
    if v.is_key() || index == 0 {
        layers.fill(0);
    } else if v.shift != (0, 0) {
        for layer in layers.as_chunks_mut::<LAYER>().0 {
            slide(layer, v.shift);
        }
    }
    if draw(&v, layers) {
        i32::from(v.head)
    } else {
        -1
    }
}

/// 64x48 pixels in the colours of the console's screen.
/// # Safety
/// out has room for 3072 pixels.
#[no_mangle]
unsafe extern "C" fn music_memo_thumbnail(m: *const Memo, out: *mut u16) -> bool {
    let Some(m) = (unsafe { m.as_ref() }) else {
        return false;
    };
    let Some(f) = (unsafe { file(m) }) else {
        return false;
    };
    let Some(tiles) = f.get(0xa0..0x6a0).filter(|_| !out.is_null()) else {
        return false;
    };
    let out = unsafe { slice::from_raw_parts_mut(out, 64 * 48) };
    for (i, pair) in tiles.iter().enumerate() {
        let (tile, y, x) = (i / 32, i % 32 / 4, i % 4 * 2);
        let at = (tile / 8 * 8 + y) * 64 + tile % 8 * 8 + x;
        out[at] = THUMB[(pair & 15) as usize];
        out[at + 1] = THUMB[(pair >> 4) as usize];
    }
    true
}

unsafe fn marks<'a>(m: &Memo) -> &'a mut [u32] {
    if m.marks.is_null() {
        return &mut [];
    }
    unsafe { slice::from_raw_parts_mut(m.marks, m.mark_cap as usize) }
}

/// Set the sound to the start of a frame, with the effects still sounding.
/// # Safety
/// See music_memo_open, which must have succeeded.
#[no_mangle]
unsafe extern "C" fn music_memo_seek(m: *mut Memo, frame: u32, pump: Pump) {
    let Some(m) = (unsafe { m.as_mut() }) else {
        return;
    };
    if let Some(f) = unsafe { file(m) } {
        let marks = unsafe { marks(m) };
        m.seek(f, marks, frame, pump);
    }
}

/// Mixed mono at 8192 Hz. Fewer samples than asked for only at the end.
/// # Safety
/// See music_memo_seek, which must have been called. out holds n samples.
#[no_mangle]
unsafe extern "C" fn music_memo_audio(m: *mut Memo, out: *mut i16, n: u32) -> u32 {
    let Some(m) = (unsafe { m.as_mut() }).filter(|_| !out.is_null()) else {
        return 0;
    };
    let Some(f) = (unsafe { file(m) }) else {
        return 0;
    };
    let marks = unsafe { marks(m) };
    let out = unsafe { slice::from_raw_parts_mut(out, n as usize) };
    m.mix(f, marks, out) as u32
}
