//! Common local packet index for Matroska SimpleBlocks and classic FLV.
//! Both keep interleaved headers in the media stream. Scan them once and
//! store video at the front and audio at the back of a bounded allocation.
//! No attachment extraction, linked segments, encrypted blocks or scripting.
use super::{Info, Packet, MAX_PACKETS, SYNC};
use core::{
    ffi::c_void,
    mem::{self, MaybeUninit},
    slice,
};

#[path = "program.rs"]
mod program;

type Read = unsafe extern "C" fn(*mut c_void, u32, *mut u8, usize) -> bool;

struct Input {
    ctx: *mut c_void,
    read: Read,
    size: u32,
    remaining: u32,
}

#[derive(Clone, Copy, Default)]
struct Span {
    pos: u32,
    end: u32,
}

impl Span {
    fn len(self) -> u32 {
        self.end - self.pos
    }
    fn take(&mut self, n: u32) -> Option<Self> {
        let start = self.pos;
        if n > self.len() {
            return None;
        }
        self.pos += n;
        Some(Self {
            pos: start,
            end: self.pos,
        })
    }
}

fn integer(d: &[u8]) -> Option<u32> {
    if d.is_empty() || d.len() > 8 {
        return None;
    }
    let mut v = 0u32;
    for &c in d {
        v = v.checked_mul(256)? + u32::from(c);
    }
    Some(v)
}

fn vint(d: &[u8], id: bool) -> Option<(u32, usize)> {
    let x = *d.first()?;
    let n = x.leading_zeros() as usize + 1;
    if n > 8 || id && n > 4 {
        return None;
    }
    let mut v = if id {
        x
    } else {
        x & (0xffu8.checked_shr(n as u32).unwrap_or(0))
    } as u32;
    for &b in d.get(1..n)? {
        v = v.checked_mul(256)? + u32::from(b);
    }
    if !id && n <= 4 && v == (1u32 << (n * 7)) - 1 {
        return None;
    }
    Some((v, n))
}

impl Input {
    fn bytes<const N: usize>(&self, at: Span) -> Option<[u8; N]> {
        if at.end > self.size || at.len() < N as u32 {
            return None;
        }
        let mut data = [0; N];
        unsafe { (self.read)(self.ctx, at.pos, data.as_mut_ptr(), N) }.then_some(data)
    }

    fn prefix(&self, at: Span) -> Option<[u8; 16]> {
        let mut data = [0; 16];
        let n = at.len().min(16) as usize;
        if at.end > self.size || n == 0 {
            return None;
        }
        unsafe { (self.read)(self.ctx, at.pos, data.as_mut_ptr(), n) }.then_some(data)
    }

    fn number(&self, at: Span) -> Option<u32> {
        integer(self.prefix(at)?.get(..at.len() as usize)?)
    }

    fn element(&mut self, list: &mut Span) -> Option<(u32, Span)> {
        self.remaining = self.remaining.checked_sub(1)?;
        let b = self.prefix(*list)?;
        let (tag, n) = vint(&b, true)?;
        let (len, m) = vint(&b[n..], false)?;
        list.take((n + m) as u32)?;
        Some((tag, list.take(len)?))
    }
}

// RFC 6716 §3.1. A constant packet duration keeps random seeks O(1).
// Longer packets exceed the existing PCM scratch space on ARM9.
fn opus_samples(toc: u8, next: u8) -> Option<u32> {
    let config = toc >> 3;
    let one = match config {
        0..=11 => [480, 960, 1920, 2880][(config & 3) as usize],
        12..=15 => {
            if config & 1 == 0 {
                480
            } else {
                960
            }
        }
        _ => 120 << (config & 3),
    };
    let count = match toc & 3 {
        0 => 1,
        1 | 2 => 2,
        _ => u32::from(next & 63),
    };
    let n = one * count;
    (1..=960).contains(&n).then_some(n)
}

struct Index<'a> {
    meta: Info,
    packets: &'a mut [MaybeUninit<Packet>],
    times: &'a mut [MaybeUninit<u32>],
    last_delta: u32,
    video_id: u32,
    audio_id: u32,
    first: u32,
    last: u32,
    min_period: u64,
    max_period: u64,
    audio_at: u32,
    previous_sound: u32,
    delay_ns: u32,
    silent: bool,
}

impl<'a> Index<'a> {
    fn new(packets: &'a mut [MaybeUninit<Packet>], times: &'a mut [MaybeUninit<u32>]) -> Self {
        Self {
            meta: Info::default(),
            packets,
            times,
            last_delta: 0,
            video_id: 0,
            audio_id: 0,
            first: 0,
            last: 0,
            min_period: 16_666_666,
            max_period: 1_000_000_000,
            audio_at: 0,
            previous_sound: 0,
            delay_ns: 0,
            silent: false,
        }
    }

    fn config(&mut self, f: &Input, data: Span) -> Option<()> {
        if data.len() > 4096 || self.meta.bytes != 0 {
            return None;
        }
        if self.meta.video == 3 && f.bytes::<2>(data)? != [1, 66] {
            return None;
        }
        self.meta.header = data.pos;
        self.meta.bytes = data.len();
        Some(())
    }

    fn aac(&mut self, f: &Input, data: Span) -> Option<()> {
        let a = u16::from_be_bytes(f.bytes(data)?);
        if a >> 11 != 2 || a & 7 != 0 || self.meta.frequency != 0 {
            return None;
        }
        self.meta.frequency = *[
            96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000,
        ]
        .get(((a >> 7) & 15) as usize)?;
        self.meta.channels = ((a >> 3) & 15) as u32;
        (self.meta.frequency <= 48000 && (1..=2).contains(&self.meta.channels)).then_some(())
    }

    fn push(&mut self, f: &Input, picture: bool, key: bool, ms: u32, data: Span) -> Option<()> {
        let m = &mut self.meta;
        if m.frames + m.packets >= self.packets.len() as u32
            || !matches!(ms, 0..=43_200_000)
            || data.len() == 0
        {
            return None;
        }
        let mut flags = 0u32;
        let index = if picture {
            if m.video == 0
                || data.len()
                    > if m.video == 1 {
                        4 * 1024 * 1024
                    } else {
                        128 * 1024
                    }
            {
                return None;
            }
            if m.frames == 0 {
                if !key {
                    return None;
                }
                self.first = ms;
            } else if m.video != 2 {
                let (last, n) = (self.last, m.frames);
                self.step(last, ms, n)?;
            }
            let m = &mut self.meta;
            self.times.get_mut(m.frames as usize)?.write(ms);
            if m.video == 2 {
                // Blocks come in the order of decoding. Playback wants the
                // times in order: move a B picture's in front of the few later.
                let mut at = m.frames as usize;
                let from = at.saturating_sub(16);
                while at > from && unsafe { self.times[at - 1].assume_init() } > ms {
                    self.times.swap(at - 1, at);
                    at -= 1;
                }
            }
            self.last = ms;
            m.frames += 1;
            m.frames as usize - 1
        } else {
            if data.len() > (if m.audio == 7 { 8192 } else { 2048 }) || m.audio == 0 {
                return None;
            }
            if m.audio == 6 {
                let toc = f.prefix(data)?;
                let n = opus_samples(toc[0], toc[1])?;
                if m.packets > 0 && n != m.packet_samples {
                    return None;
                }
                m.packet_samples = n;
            }
            if m.audio == 7 {
                // Vorbis windows depend on each packet's mode. Save just its first
                // byte and delta here, then resolve block lengths once the setup
                // codebooks are ready. Packet 0 warms the overlap, 1 starts PCM.
                let head = f.bytes::<1>(data)?[0];
                let delta = if m.packets == 0 {
                    0
                } else {
                    ms.checked_sub(self.previous_sound)?
                };
                if head & 1 != 0 || delta > 255 {
                    return None;
                }
                self.previous_sound = ms;
                if m.packets == 1 {
                    self.audio_at = ms;
                }
                flags = (u32::from(head) << 24) | (delta << 16);
            } else if m.packets == 0 {
                self.audio_at = ms;
                if m.audio == 3 || m.audio == 5 {
                    let h = f.bytes::<4>(data)?;
                    let version = (h[1] >> 3) & 3;
                    if h[0] != 255
                        || h[1] & 0xe0 != 0xe0
                        || version == 1
                        || ((h[1] >> 1) & 3) != if m.audio == 5 { 2 } else { 1 }
                    {
                        return None;
                    }
                    m.frequency = *[44100, 48000, 32000].get(((h[2] >> 2) & 3) as usize)?
                        >> match version {
                            3 => 0,
                            2 => 1,
                            _ => 2,
                        };
                    m.channels = if m.audio == 5 || h[3] >> 6 != 3 { 2 } else { 1 };
                }
                if m.frequency == 0 {
                    return None;
                }
            } else {
                let spf = match m.audio {
                    4 => 1024,
                    6 => u64::from(m.packet_samples),
                    3 if m.frequency < 32000 => 576,
                    _ => 1152,
                };
                let expected = self.audio_at as u64
                    + u64::from(m.packets) * 1000 * spf / u64::from(m.frequency);
                if expected.abs_diff(ms as u64) > 4 {
                    return None;
                }
            }
            m.packets += 1;
            self.packets.len() - m.packets as usize
        };
        self.packets[index].write(Packet {
            offset: data.pos,
            size: data.len() | flags | if picture && key { SYNC } else { 0 },
        });
        Some(())
    }

    // Intersect all constant-rate intervals allowing for millisecond
    // rounding. Only retain the full table for variable frame rates.
    fn step(&mut self, last: u32, ms: u32, n: u32) -> Option<()> {
        self.last_delta = ms.checked_sub(last)?;
        if !(15..=10_000).contains(&self.last_delta) {
            return None;
        }
        let elapsed = u64::from(ms - self.first);
        self.min_period = self
            .min_period
            .max(elapsed.saturating_sub(2) * 1_000_000 / u64::from(n));
        self.max_period = self.max_period.min((elapsed + 2) * 1_000_000 / u64::from(n));
        Some(())
    }

    fn finish(mut self) -> Option<Info> {
        let mut m = mem::take(&mut self.meta);
        if m.frames < 2 || m.audio != 0 && m.packets == 0 || m.video == 3 && m.bytes == 0 {
            return None;
        }
        // push() has written these times.
        let time = |x: &Self, i: u32| unsafe { x.times[i as usize].assume_init() };
        self.first = time(&self, 0);
        if m.video == 2 {
            self.last = self.first;
            for i in 1..m.frames {
                let (last, ms) = (self.last, time(&self, i));
                self.step(last, ms, i)?;
                self.last = ms;
            }
        }
        for t in &mut self.times[..m.frames as usize] {
            let ms = unsafe { t.assume_init() };
            t.write(ms - self.first);
        }
        let elapsed = u64::from(self.last - self.first);
        let ticks = u64::from(m.frames - 1);
        let exact = (1..=60)
            .map(|v| (v, 1))
            .chain([(24000, 1001), (30000, 1001), (60000, 1001)]);
        // Prefer an exact broadcast or integer rate when the timestamps agree.
        let mut closest = (ticks * 1_000_000 + elapsed / 2) / elapsed;
        closest = closest.clamp(1000, 60000);
        (m.rate, m.scale) = (closest as u32, 1000);
        let mut best = u64::MAX;
        for (rate, scale) in exact {
            let period = 1_000_000_000 * scale / rate;
            let error = (elapsed * rate).abs_diff(ticks * 1000 * scale) * 1_000_000 / rate;
            if (self.min_period..=self.max_period).contains(&period) && error < best {
                best = error;
                (m.rate, m.scale) = (rate as u32, scale as u32);
            }
        }
        if self.min_period > self.max_period {
            m.variable_rate((self.last - self.first).checked_add(self.last_delta)?)?;
        }
        if m.packets > 0 {
            let ms = self.first as i64 - self.audio_at as i64;
            if ms.abs() > 1000 || self.delay_ns > 1_000_000_000 {
                return None;
            }
            m.delay = ((ms * 1_000_000 + self.delay_ns as i64) * i64::from(m.frequency)
                / 1_000_000_000) as i32;
            let start = self.packets.len() - m.packets as usize;
            self.packets[start..].reverse();
            self.packets.copy_within(start.., m.frames as usize);
        }
        Some(m)
    }
}

// RFC 9559. Use only the first picture and sound tracks. A timestamp
// scale other than 1 ms or packet lacing needs desktop conversion.
fn track(f: &mut Input, mut entries: Span, x: &mut Index<'_>) -> Option<()> {
    let (mut id, mut kind, mut delay) = (0, 0, 0);
    let (mut codec, mut private, mut video) = (Span::default(), Span::default(), Span::default());
    let mut encoded = false;
    while entries.len() > 0 {
        let (tag, d) = f.element(&mut entries)?;
        match tag {
            0xd7 => id = f.number(d)?,
            0x83 => kind = f.number(d)?,
            0x86 => codec = d,
            0x63a2 => private = d,
            0xe0 => video = d,
            0x56aa => delay = f.number(d)?,
            0x6d80 | 0x23314f => encoded = true,
            _ => {}
        }
    }
    if !(kind == 1 && x.video_id == 0 || kind == 2 && x.audio_id == 0 && !x.silent) {
        return Some(());
    }
    if encoded || id == 0 || id == x.video_id || id == x.audio_id {
        return None;
    }
    let name = f.prefix(codec)?;
    let name = name.get(..codec.len() as usize)?;
    if kind == 1 {
        x.video_id = id;
        x.meta.video = match name {
            b"V_MJPEG" => 1,
            b"V_MPEG4/ISO/ASP" | b"V_MPEG4/ISO/SP" => 2,
            b"V_MPEG4/MS/V3" => 7,
            b"V_MPEG4/ISO/AVC" => 3,
            b"V_VP8" => 4,
            b"V_MS/VFW/FOURCC" => {
                // A Windows bitmap header, then the stream's own
                let code = f.bytes::<40>(private.take(40)?)?;
                match &code[16..20] {
                    b"XVID" | b"xvid" | b"DIVX" | b"divx" | b"DX50" | b"FMP4" | b"MP4V" => 2,
                    b"DIV3" | b"div3" | b"MP43" | b"mp43" => 7,
                    _ => return None,
                }
            }
            _ => return None,
        };
        if private.len() != 0 {
            x.config(f, private)?;
        }
        while video.len() > 0 {
            let (tag, d) = f.element(&mut video)?;
            match tag {
                0xb0 => x.meta.width = f.number(d)?,
                0xba => x.meta.height = f.number(d)?,
                0x9a if f.number(d)? == 1 => return None,
                _ => {}
            }
        }
        let (w, h) = (x.meta.width, x.meta.height);
        if w == 0
            || h == 0
            || w > 1024
            || h > 768
            || matches!(x.meta.video, 3 | 4)
                && (w > 640 || h > 640 || w * h > 640 * 480 || (w | h) & 1 != 0)
        {
            return None;
        }
    } else {
        x.audio_id = id;
        x.delay_ns = delay;
        x.meta.audio = match name {
            b"A_MPEG/L3" => 3,
            b"A_AAC" => {
                x.aac(f, private)?;
                4
            }
            b"A_MPEG/L2" => 5,
            b"A_VORBIS" => {
                // Matroska Xiph lacing, identification, comments, setup.
                if private.len() > 65536 {
                    return None;
                }
                let mut parts = private;
                if f.bytes::<2>(parts.take(2)?)? != [2, 30] {
                    return None;
                }
                let mut comment = 0u32;
                loop {
                    let chunk = f.bytes::<1>(parts.take(1)?)?[0];
                    comment += u32::from(chunk);
                    if chunk < 255 {
                        break;
                    }
                }
                let h = f.bytes::<30>(parts.take(30)?)?;
                parts.take(comment)?;
                if h[..11] != *b"\x01vorbis\0\0\0\0" || h[28] >> 4 > 11 || parts.len() < 7 {
                    return None;
                }
                let rate = u32::from_le_bytes(h[12..16].try_into().ok()?);
                if !(8_000..=48_000).contains(&rate) || !matches!(h[11], 1 | 2) {
                    return None;
                }
                x.meta.frequency = rate;
                x.meta.channels = u32::from(h[11]);
                x.meta.vorbis_header = private.pos;
                x.meta.vorbis_bytes = private.len();
                7
            }
            b"A_OPUS" => {
                let head = f.bytes::<19>(private)?;
                if head[..8] != *b"OpusHead"
                    || head[8] & 0xf0 != 0
                    || !matches!(head[9], 1 | 2)
                    || head[16..] != [0, 0, 0]
                {
                    return None;
                }
                x.meta.frequency = 48000;
                x.meta.channels = u32::from(head[9]);
                if x.delay_ns == 0 {
                    let skip = u16::from_le_bytes([head[10], head[11]]);
                    x.delay_ns = (u64::from(skip) * 1_000_000_000 / 48000) as u32;
                }
                6
            }
            _ => return None,
        };
    }
    Some(())
}

fn cluster(f: &mut Input, mut c: Span, x: &mut Index<'_>) -> Option<()> {
    let mut origin = None;
    while c.len() > 0 {
        let (tag, mut d) = f.element(&mut c)?;
        let mut key = true;
        if tag == 0xe7 {
            origin = Some(f.number(d)?);
            continue;
        }
        if tag == 0xa0 {
            let mut block = None;
            while d.len() != 0 {
                let (k, content) = f.element(&mut d)?;
                match k {
                    0xa1 => block = Some(content),
                    0xfb => key = false,
                    0x75a1 => return None,
                    _ => {}
                }
            }
            d = block?;
        } else if tag != 0xa3 {
            continue;
        }
        let header = f.prefix(d)?;
        let (id, n) = vint(&header, false)?;
        d.take(n as u32 + 3)?;
        if id == 0 || (id != x.video_id && id != x.audio_id) {
            continue;
        }
        if header[n + 2] & 14 != 0 {
            return None;
        }
        let rel = i16::from_be_bytes([header[n], header[n + 1]]);
        let ms = origin?.checked_add_signed(rel as i32)?;
        key &= tag == 0xa0 || header[n + 2] & 128 != 0;
        x.push(f, id == x.video_id, key, ms, d)?;
    }
    Some(())
}

fn matroska(f: &mut Input, mut list: Span, x: &mut Index<'_>) -> Option<()> {
    if f.element(&mut list)?.0 != 0x1a45dfa3 {
        return None;
    }
    let (tag, mut segment) = f.element(&mut list)?;
    if tag != 0x18538067 || list.len() != 0 {
        return None;
    }
    while segment.len() != 0 {
        let (id, mut d) = f.element(&mut segment)?;
        match id {
            0x1549a966 | 0x1654ae6b => {
                while d.len() != 0 {
                    let (k, field) = f.element(&mut d)?;
                    if k == 0x2ad7b1 && f.number(field)? != 1_000_000 {
                        return None;
                    }
                    if k == 0xae && id == 0x1654ae6b {
                        track(f, field, x)?;
                    }
                }
            }
            0x1f43b675 => {
                if x.video_id == 0 {
                    return None;
                }
                cluster(f, d, x)?;
            }
            _ => {}
        }
    }
    Some(())
}

// FLV 10.1 tags. The AVC decoder reads the display size directly from
// the sequence parameter set. Ignore script metadata and any external URLs.
fn flv(f: &mut Input, mut list: Span, x: &mut Index<'_>) -> Option<()> {
    let h = f.bytes::<9>(list)?;
    let skip = integer(&h[5..9])?;
    if &h[..4] != b"FLV\x01" || skip < 9 || h[4] & 1 == 0 {
        return None;
    }
    list.take(skip)?;
    if f.number(list.take(4)?)? != 0 {
        return None;
    }
    while list.len() > 0 {
        f.remaining = f.remaining.checked_sub(1)?;
        let h = f.bytes::<11>(list.take(11)?)?;
        let size = integer(&h[1..4])?;
        let ms = integer(&h[4..7])? | ((h[7] as u32) << 24);
        let mut d = list.take(size)?;
        if h[8..] != [0; 3] || f.number(list.take(4)?)? != size + 11 {
            return None;
        }
        match h[0] {
            9 => {
                let v = f.bytes::<5>(d.take(5)?)?;
                if !matches!(v[0], 0x17 | 0x27) || v[2..] != [0; 3] {
                    return None;
                }
                match v[1] {
                    0 => {
                        x.meta.video = 3;
                        x.config(f, d)?;
                    }
                    1 => x.push(f, true, v[0] == 0x17, ms, d)?,
                    2 => {}
                    _ => return None,
                }
            }
            8 if x.silent => continue,
            8 => {
                let typ = f.bytes::<1>(d.take(1)?)?[0] >> 4;
                let code = match typ {
                    2 | 14 => 3,
                    10 => 4,
                    _ => return None,
                };
                if x.meta.audio != 0 && x.meta.audio != code {
                    return None;
                }
                x.meta.audio = code;
                if code == 4 {
                    match f.bytes::<1>(d.take(1)?)?[0] {
                        0 => {
                            x.aac(f, d)?;
                            continue;
                        }
                        1 => {}
                        _ => return None,
                    }
                }
                x.push(f, false, false, ms, d)?;
            }
            18 => {}
            _ => return None,
        }
    }
    Some(())
}

/// # Safety
/// The callback reads only the requested local byte range. The C caller
/// owns exclusive storage for info, capacity packet and u32 time slots. On success
/// the first (frames + packets) slots are initialized. On error discard them.
#[no_mangle]
pub unsafe extern "C" fn music_packets(
    ctx: *mut c_void,
    read: Read,
    size: u32,
    info: *mut Info,
    slots: *mut MaybeUninit<Packet>,
    times: *mut MaybeUninit<u32>,
    capacity: usize,
    silent: bool,
) -> bool {
    if ctx.is_null()
        || info.is_null()
        || slots.is_null()
        || times.is_null()
        || size > i32::MAX as u32
        || !(1..=MAX_PACKETS).contains(&capacity)
    {
        return false;
    }
    let slots = unsafe { slice::from_raw_parts_mut(slots, capacity) };
    let mut f = Input {
        ctx,
        read,
        size,
        remaining: 500_000,
    };
    let whole = Span { pos: 0, end: size };
    let times = unsafe { slice::from_raw_parts_mut(times, capacity) };
    let mut x = Index::new(slots, times);
    x.silent = silent;
    let ok = match f.bytes::<4>(whole) {
        Some([0x1a, 0x45, 0xdf, 0xa3]) => matroska(&mut f, whole, &mut x),
        Some([b'F', b'L', b'V', 1]) => flv(&mut f, whole, &mut x),
        _ => None,
    };
    if let Some(result) = ok.and_then(|_| x.finish()) {
        unsafe { info.write(result) };
        return true;
    }
    false
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ebml_lengths_and_spans() {
        assert_eq!(vint(&[0x1a, 0x45, 0xdf, 0xa3], true), Some((0x1a45dfa3, 4)));
        assert_eq!(vint(&[0x80], false), Some((0, 1)));
        assert_eq!(vint(&[0x40, 0x81], false), Some((129, 2)));
        assert_eq!(vint(&[0xff], false), None);
        assert_eq!(vint(&[0x40], false), None);
        assert_eq!(vint(&[1, 0, 0, 1, 0, 0, 0, 0], false), None);
        let mut list = Span { pos: 30, end: 50 };
        assert!(list.take(21).is_none());
        assert_eq!(list.take(20).unwrap().pos, 30);
        assert_eq!(list.len(), 0);
    }
}

#[cfg(test)]
mod opus_tests {
    use super::opus_samples;
    #[test]
    fn short_opus_packets() {
        assert_eq!(opus_samples(0xf8, 0), Some(960));
        assert_eq!(opus_samples(0xf0, 0), Some(480));
        assert_eq!(opus_samples(0xf1, 0), Some(960));
        assert_eq!(opus_samples(0x83, 4), Some(480));
        assert_eq!(opus_samples(0x83, 0), None);
        assert_eq!(opus_samples(0xff, 2), None);
        assert_eq!(opus_samples(0x18, 0), None);
    }
}
