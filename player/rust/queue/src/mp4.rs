//! Bounded ISO base media sample tables for ARM9. The caller reads only
//! moov; each packet points back into a single local, unfragmented mdat.
//! QuickTime File Format, 'Sample table atom' and 'Sample description atom'.
use core::{mem, slice};

#[path = "packets.rs"]
mod packets;

const MAX_PACKETS: usize = 200_000;
const SYNC: u32 = 1 << 31;
#[repr(C)]
#[derive(Default, PartialEq)]
pub struct Info {
    video: u32,
    width: u32,
    height: u32,
    frames: u32,
    rate: u32,
    scale: u32,
    header: u32,
    bytes: u32,
    audio: u32,
    channels: u32,
    frequency: u32,
    packets: u32,
    delay: i32,
    packet_samples: u32,
    duration_ms: u32, // nonzero when the caller must retain per-picture timestamps
    vorbis_header: u32,
    vorbis_bytes: u32,
}

impl Info {
    fn variable_rate(&mut self, ms: u32) -> Option<()> {
        if ms == 0 || ms > 43_200_000 || self.frames == 0 {
            return None;
        }
        self.duration_ms = ms;
        // The UI reports the mean rate. Playback uses the actual presentation times.
        self.scale = 1000;
        self.rate = ((self.frames as u64 * 1_000_000 + u64::from(ms) / 2) / u64::from(ms)) as u32;
        (1..=60_000).contains(&self.rate).then_some(())
    }
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Packet {
    offset: u32,
    size: u32,
}
const _: () = assert!(mem::size_of::<Info>() == 68 && mem::size_of::<Packet>() == 8);

fn word(d: &[u8], i: usize) -> Option<u32> {
    Some(u32::from_be_bytes(d.get(i..i + 4)?.try_into().ok()?))
}
fn half(d: &[u8], i: usize) -> Option<u32> {
    Some(u16::from_be_bytes(d.get(i..i + 2)?.try_into().ok()?) as u32)
}
fn wide(d: &[u8], i: usize) -> Option<u32> {
    if word(d, i)? != 0 {
        return None;
    }
    word(d, i + 4)
}

struct Boxes<'a>(&'a [u8]);
impl<'a> Boxes<'a> {
    fn next(&mut self) -> Option<(&'a [u8], &'a [u8])> {
        let (header, n) = match word(self.0, 0)? {
            0 => (8, self.0.len()),
            1 => (16, wide(self.0, 8)? as usize),
            n => (8, n as usize),
        };
        let kind = self.0.get(4..8)?;
        let data = self.0.get(header..n)?;
        self.0 = &self.0[n..];
        Some((kind, data))
    }
}
fn find<'a>(d: &'a [u8], kind: &[u8]) -> Option<&'a [u8]> {
    let mut it = Boxes(d);
    while let Some((k, data)) = it.next() {
        if k == kind {
            return Some(data);
        }
    }
    None
}

fn descriptor(d: &[u8], tag: u8) -> Option<&[u8]> {
    if *d.first()? != tag {
        return None;
    }
    let mut n = 0usize;
    for i in 1..=4 {
        let b = d.get(i)?;
        n = (n << 7) | (b & 127) as usize;
        if b & 128 == 0 {
            return d.get(i + 1..i + 1 + n);
        }
    }
    None
}
fn esds(entry: &[u8]) -> Option<(u8, &[u8])> {
    let children = find(entry, b"wave").unwrap_or(entry);
    let es = descriptor(find(children, b"esds")?.get(4..)?, 3)?;
    // No remote URLs, stream dependencies or multiple decoder configs.
    if es.get(2)? & 0xe0 != 0 {
        return None;
    }
    let decoder = descriptor(es.get(3..)?, 4)?;
    let codec = *decoder.first()?;
    let extra = decoder.get(13..)?;
    Some((
        codec,
        if extra.is_empty() {
            &[]
        } else {
            descriptor(extra, 5)?
        },
    ))
}

// Edit lists may put a short empty edit in front of a track. This is
// common at split points of AAC videos, where one packet spans 1024 samples.
fn edit_start(track: &[u8]) -> Option<(u32, u32)> {
    let Some(edits) = find(track, b"edts") else {
        return Some((0, 0));
    };
    let d = find(edits, b"elst")?;
    let count = word(d, 4)?;
    let gap = match (d.first()?, count) {
        (_, 1) => 0,
        (0, 2) if word(d, 12)? == u32::MAX && word(d, 16)? == 65536 => word(d, 8)?,
        (1, 2) if word(d, 16)? == u32::MAX && word(d, 20)? == u32::MAX && word(d, 24)? == 65536 => {
            wide(d, 8)?
        }
        _ => return None,
    };
    let row = count as usize - 1;
    let start = match d.first()? {
        0 if word(d, 16 + row * 12)? == 65536 => word(d, 12 + row * 12)?,
        1 if word(d, 24 + row * 20)? == 65536 => wide(d, 16 + row * 20)?,
        _ => return None,
    };
    Some((start, gap))
}

struct Table<'a> {
    sizes: &'a [u8],
    offsets: &'a [u8],
    runs: &'a [u8],
    sync: Option<&'a [u8]>,
    stride: usize,
    chunks: usize,
    count: usize,
    fixed: u32,
}

fn entries(d: &[u8], stride: usize) -> Option<&[u8]> {
    let n = word(d, 4)? as usize;
    let bytes = d.get(8..)?;
    if n == 0 || n.checked_mul(stride)? != bytes.len() {
        return None;
    }
    Some(bytes)
}

impl<'a> Table<'a> {
    fn parse(stbl: &'a [u8]) -> Option<Self> {
        let runs = entries(find(stbl, b"stsc")?, 12)?;
        if word(runs, 0)? != 1 {
            return None;
        }
        let (offsets, stride) = if let Some(d) = find(stbl, b"stco") {
            (entries(d, 4)?, 4)
        } else {
            (entries(find(stbl, b"co64")?, 8)?, 8)
        };
        let sizes = find(stbl, b"stsz")?;
        let fixed = word(sizes, 4)?;
        let count = word(sizes, 8)? as usize;
        let sizes = sizes.get(12..)?;
        if count == 0 || (fixed == 0 && count.checked_mul(4)? != sizes.len()) {
            return None;
        }
        let sync = if let Some(s) = find(stbl, b"stss") {
            Some(entries(s, 4)?)
        } else {
            None
        };
        Some(Self {
            sizes,
            offsets,
            runs,
            sync,
            stride,
            chunks: offsets.len() / stride,
            count,
            fixed,
        })
    }

    // holes: an empty sample stands for a picture like the one before
    fn fill(&self, dst: &mut [Packet], lo: u32, hi: u32, pcm: bool, video: bool, holes: bool) -> Option<()> {
        let mut run = 0;
        let mut seen = 0usize;
        let mut used = 0usize;
        let mut sync = 0;
        for chunk in 1..=self.chunks {
            if run + 12 < self.runs.len() {
                let next = word(self.runs, run + 12)? as usize;
                if next < chunk || next > self.chunks {
                    return None;
                }
                if next == chunk {
                    run += 12;
                }
            }
            if word(self.runs, run + 8)? != 1 {
                return None;
            }
            let n = word(self.runs, run + 4)? as usize;
            if n == 0 || seen.checked_add(n)? > self.count {
                return None;
            }
            let at = (chunk - 1) * self.stride;
            let mut pos = if self.stride == 4 {
                word(self.offsets, at)?
            } else {
                wide(self.offsets, at)?
            };
            let end = seen + n;
            while seen < end {
                let len = if pcm {
                    self.fixed.checked_mul(n as u32)?
                } else if self.fixed != 0 {
                    self.fixed
                } else {
                    word(self.sizes, seen * 4)?
                };
                if len == 0 && !holes || pos < lo || pos.checked_add(len)? > hi {
                    return None;
                }
                let mut flags = 0;
                if video {
                    if let Some(keys) = self.sync {
                        if sync < keys.len() && word(keys, sync)? as usize == seen + 1 {
                            flags = SYNC;
                            sync += 4;
                        }
                    } else {
                        flags = SYNC;
                    }
                    if seen == 0 && flags == 0 {
                        return None;
                    }
                }
                *dst.get_mut(used)? = Packet {
                    offset: pos,
                    size: len | flags,
                };
                used += 1;
                pos += len;
                seen += if pcm { n } else { 1 };
            }
        }
        (used == dst.len()
            && seen == self.count
            && run + 12 == self.runs.len()
            && (!video || self.sync.is_none_or(|s| sync == s.len())))
        .then_some(())
    }
}

// A multi-run stts table can describe a dropped camera frame. The times are
// those of the samples in file order. MPEG-4 with B pictures shows its pictures
// in another order, but at the same steps.
fn video_times(
    meta: &mut Info,
    data: &[u8],
    count: usize,
    rate: u32,
    mut out: Option<&mut [u32]>,
) -> Option<()> {
    if count == 0 || count > MAX_PACKETS || rate == 0 || rate > 1_000_000 {
        return None;
    }
    let step = word(data, 4)?;
    if step == 0 {
        return None;
    }
    meta.frames = count as u32;
    // A final sample shortened by the muxer does not change any start time.
    if (data.len() == 8 && word(data, 0)? as usize == count)
        || (data.len() == 16
            && count > 1
            && word(data, 0)? as usize == count - 1
            && word(data, 8)? == 1
            && word(data, 12)? <= step)
    {
        if step > 100_000 || rate < step || rate > 60 * step {
            return None;
        }
        meta.rate = rate;
        meta.scale = step;
        return Some(());
    }
    let mut index = 0;
    let mut ticks = 0u64;
    let rate = u64::from(rate);
    let stamp = |ticks: u64| ((ticks * 1000 + rate / 2) / rate) as u32;
    let (runs, tail) = data.as_chunks::<8>();
    for run in runs {
        let n = word(run, 0)? as usize;
        let step = u64::from(word(run, 4)?);
        if n == 0 || n > count - index || step * 1000 < rate * 15 || step > rate * 10 {
            return None;
        }
        if let Some(table) = out.as_deref_mut() {
            for (i, slot) in table.get_mut(index..index + n)?.iter_mut().enumerate() {
                *slot = stamp(ticks + i as u64 * step);
            }
        }
        ticks += n as u64 * step;
        if ticks > rate * 43200 {
            return None;
        }
        index += n;
    }
    if index != count || !tail.is_empty() {
        return None;
    }
    meta.variable_rate(stamp(ticks))
}

#[allow(clippy::too_many_arguments)]
fn parse(
    moov: &[u8],
    lo: u32,
    hi: u32,
    mut video: Option<&mut [Packet]>,
    mut audio: Option<&mut [Packet]>,
    mut timestamps: Option<&mut [u32]>,
    silent: bool,
    audio_only: bool,
) -> Option<Info> {
    let mut meta = Info::default();
    let main = find(moov, b"mvhd")?;
    let units = match main.first()? {
        0 => word(main, 12)?,
        1 => word(main, 20)?,
        _ => return None,
    };
    if units == 0 {
        return None;
    }
    let mut video_gap = 0;
    let mut video_late = (0i64, 1i64);
    let mut audio_gap = 0;
    let mut items = Boxes(moov);
    while !items.0.is_empty() {
        let (name, track) = items.next()?;
        if name != b"trak" {
            continue;
        }
        let media = find(track, b"mdia")?;
        let ty = find(media, b"hdlr")?.get(8..12)?;
        let picture = ty == b"vide";
        if audio_only && picture { return None; }
        if !picture && (silent || ty != b"soun" || meta.audio != 0) {
            continue;
        }
        let mdhd = find(media, b"mdhd")?;
        let rate = match mdhd.first()? {
            0 => word(mdhd, 12)?,
            1 => word(mdhd, 20)?,
            _ => return None,
        };
        let stbl = find(find(media, b"minf")?, b"stbl")?;
        let entries_ = find(stbl, b"stsd")?;
        if word(entries_, 4)? != 1 {
            return None;
        }
        let (tag, desc) = Boxes(entries_.get(8..)?).next()?;
        if half(desc, 6)? != 1 {
            return None;
        }
        let table = Table::parse(stbl)?;
        let times = entries(find(stbl, b"stts")?, 8)?;
        let step = word(times, 4)?;
        if !picture
            && (step == 0
                || times.len() > 16
                || word(times, 0)? as usize != table.count - (times.len() / 8 - 1)
                || (times.len() == 16 && (word(times, 8)? != 1 || word(times, 12)? > step)))
        {
            return None;
        }
        let (skip, gap) = edit_start(track)?;
        if gap > units {
            return None;
        }
        if picture {
            // The first picture may stand later than zero when B pictures follow.
            let mut late = -i64::from(skip);
            if let Some(d) = find(stbl, b"ctts") {
                late += i64::from(word(entries(d, 8)?, 4)? as i32);
            }
            let reorders = tag == b"mp4v" && late.unsigned_abs() <= u64::from(rate);
            if meta.video != 0 || !reorders && (skip != 0 || find(stbl, b"ctts").is_some()) {
                return None;
            }
            video_late = (late, i64::from(rate));
            video_gap = gap;
            meta.width = half(desc, 24)?;
            meta.height = half(desc, 26)?;
            video_times(&mut meta, times, table.count, rate, timestamps.take())?;
            meta.video = match tag {
                b"jpeg" | b"mjpa" => 1,
                b"avc1" => {
                    let cfg = find(desc.get(78..)?, b"avcC")?;
                    if !cfg.starts_with(&[1, 66]) || cfg.len() > 4096 {
                        return None;
                    }
                    meta.header = (cfg.as_ptr() as usize - moov.as_ptr() as usize) as u32;
                    meta.bytes = cfg.len() as u32;
                    3
                }
                b"mp4v" => {
                    let (kind, extra) = esds(desc.get(78..)?)?;
                    if kind != 0x20 || extra.len() > 4096 {
                        return None;
                    }
                    if !extra.is_empty() {
                        meta.header = (extra.as_ptr() as usize - moov.as_ptr() as usize) as u32;
                        meta.bytes = extra.len() as u32;
                    }
                    2
                }
                b"s263" | b"H263" | b"h263" => 6,
                _ => return None,
            };
            if let Some(dst) = video.take() {
                table.fill(dst, lo, hi, false, true, matches!(meta.video, 2 | 6))?
            }
        } else {
            let version = half(desc, 8)?;
            if version > 1 || !(8000..=48000).contains(&rate) || skip > rate {
                return None;
            }
            meta.channels = half(desc, 16)?;
            meta.frequency = rate;
            meta.delay = skip as i32;
            audio_gap = gap;
            meta.audio = match tag {
                b"sowt" => 1,
                b"twos" => 2,
                b".mp3" | b"mp3 " => 3,
                b"mp4a" => {
                    let (kind, config) = esds(desc.get(if version == 1 { 44 } else { 28 }..)?)?;
                    match kind {
                        0x69 | 0x6b => 3,
                        0x40 | 0x67 => {
                            let a = half(config, 0)?;
                            let rates = [
                                96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000,
                                12000, 11025, 8000,
                            ];
                            if a >> 11 != 2
                                || a & 7 != 0
                                || *rates.get(((a >> 7) & 15) as usize)? != rate
                            {
                                return None;
                            }
                            meta.channels = (a >> 3) & 15;
                            4
                        }
                        _ => return None,
                    }
                }
                _ => return None,
            };
            if audio_only {
                if meta.audio != 4 || gap != 0 || table.count > MAX_PACKETS { return None; }
                meta.packet_samples = if times.len() == 16 { word(times, 12)? } else { step };
                if meta.packet_samples == 0 { return None; }
            }
            let pcm = meta.audio <= 2;
            if !(1..=2).contains(&meta.channels) {
                return None;
            }
            if pcm {
                if table.fixed != 2 * meta.channels || half(desc, 18)? != 16 || step != 1 {
                    return None;
                }
            } else if meta.audio == 4 && step != 1024
                || meta.audio == 3 && step != if rate >= 32000 { 1152 } else { 576 }
            {
                return None;
            }
            meta.packets = if pcm { table.chunks } else { table.count } as u32;
            if let Some(dst) = audio.take() {
                table.fill(dst, lo, hi, pcm, false, false)?
            }
        }
    }
    if audio_only { return (meta.audio == 4 && meta.packets > 0).then_some(meta); }
    if meta.video == 0 || meta.packets as usize > MAX_PACKETS - meta.frames as usize {
        return None;
    }
    let hz = i64::from(meta.frequency);
    let shift = (video_gap as i64 - audio_gap as i64) * hz / units as i64;
    meta.delay += (shift + video_late.0 * hz / video_late.1) as i32;
    Some(meta)
}

/// # Safety
/// src is a valid moov body. info and the optional packet array of
/// capacity elements must be writable and disjoint from all other inputs.
#[no_mangle]
pub unsafe extern "C" fn music_m4a(src: *const u8, len: usize, lo: u32, hi: u32,
    info: *mut Info, dst: *mut Packet, capacity: usize) -> bool {
    if src.is_null() || info.is_null() || lo >= hi || hi > i32::MAX as u32 ||
        len > 2*1024*1024 || capacity > MAX_PACKETS { return false; }
    let d = unsafe { slice::from_raw_parts(src, len) };
    let out = if dst.is_null() { None } else {
        Some(unsafe { slice::from_raw_parts_mut(dst, capacity) })
    };
    let Some(meta) = parse(d,lo,hi,None,out,None,false,true) else { return false; };
    unsafe { *info = meta; }
    true
}

/// # Safety
/// Caller supplies an immutable moov body and an exclusive, zeroed Info.
/// On the second call use the same buffers and allocate exactly the two
/// packet counts and, for variable rates, frames zeroed u32 timestamp slots.
/// No buffers may overlap.
#[no_mangle]
pub unsafe extern "C" fn music_mp4(
    src: *const u8,
    len: usize,
    lo: u32,
    hi: u32,
    info: *mut Info,
    v: *mut Packet,
    a: *mut Packet,
    timestamps: *mut u32,
    silent: bool,
) -> bool {
    if src.is_null() || info.is_null() || lo >= hi || hi > i32::MAX as u32 || len > 2 * 1024 * 1024
    {
        return false;
    }
    let d = unsafe { slice::from_raw_parts(src, len) };
    let m = unsafe { &mut *info };
    if v.is_null() {
        let Some(meta) = parse(d, lo, hi, None, None, None, silent, false) else {
            return false;
        };
        *m = meta;
        return true;
    }
    if m.frames as usize > MAX_PACKETS
        || m.packets as usize > MAX_PACKETS
        || a.is_null() && m.packets != 0
    {
        return false;
    }
    let video = unsafe { slice::from_raw_parts_mut(v, m.frames as usize) };
    let audio = if a.is_null() {
        None
    } else {
        Some(unsafe { slice::from_raw_parts_mut(a, m.packets as usize) })
    };
    let times = if m.duration_ms == 0 {
        None
    } else if timestamps.is_null() {
        return false;
    } else {
        Some(unsafe { slice::from_raw_parts_mut(timestamps, m.frames as usize) })
    };
    parse(d, lo, hi, Some(video), audio, times, silent, false).is_some_and(|again| again == *m)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn variable_video_timestamps() {
        let mut m = Info::default();
        let data = b"\0\0\0\x01\0\0\0\x50\0\0\0\x03\0\0\0\x28";
        let mut times = [0; 4];
        assert!(video_times(&mut m, data, 4, 1000, Some(&mut times)).is_some());
        assert_eq!(times, [0, 80, 120, 160]);
        assert_eq!((m.duration_ms, m.rate, m.scale), (200, 20000, 1000));
        assert!(video_times(&mut m, data, 3, 1000, None).is_none());
        assert!(video_times(&mut m, data, 4, 10000, None).is_none());
        assert!(video_times(&mut m, data, 4, 1000, Some(&mut times[..3])).is_none());
        assert!(video_times(&mut m, data, 4, 0, None).is_none());
    }

    #[test]
    fn packet_boundaries_and_random_access() {
        let mut packets = [const { Packet { offset: 0, size: 0 } }; 2];
        let mut t = Table {
            sizes: b"\0\0\0\x05\0\0\0\x07",
            offsets: b"\0\0\0\x64",
            runs: b"\0\0\0\x01\0\0\0\x02\0\0\0\x01",
            sync: Some(b"\0\0\0\x01"),
            stride: 4,
            chunks: 1,
            count: 2,
            fixed: 0,
        };
        assert_eq!(t.fill(&mut packets, 100, 112, false, true, false), Some(()));
        assert_eq!((packets[0].offset, packets[0].size), (100, SYNC | 5));
        assert_eq!((packets[1].offset, packets[1].size), (105, 7));
        assert_eq!(t.fill(&mut packets, 101, 112, false, true, false), None);
        assert_eq!(t.fill(&mut packets, 100, 111, false, true, false), None);
        t.sync = Some(b"\0\0\0\x02");
        assert_eq!(t.fill(&mut packets, 100, 112, false, true, false), None);
        t.sync = None;
        t.offsets = b"\xff\xff\xff\xfe";
        assert_eq!(t.fill(&mut packets, 0, u32::MAX, false, true, false), None);
    }

    #[test]
    fn invalid_headers_and_descriptor_lengths() {
        assert_eq!(find(b"\0\0\0\x07moov", b"moov"), None);
        assert_eq!(find(b"\0\0\0\x18moov", b"moov"), None);
        assert_eq!(find(b"\0\0\0\x01moov\0\0\0\x01\0\0\0\x10", b"moov"), None);
        assert_eq!(descriptor(b"\x05\x80\x80\x80\x80\x01a", 5), None);
        assert_eq!(
            descriptor(b"\x05\x80\x80\x80\x02ab", 5),
            Some(b"ab".as_slice())
        );
    }
}
