//! PDF stream filters with fixed memory: ASCII armour, then Flate, LZW or
//! run lengths, then a predictor. Data is pulled in pieces, so a stream
//! may be larger than any buffer. ISO 32000-1, 7.4.
use super::lex::{blank, hex};
use core::ffi::c_void;
use miniz_oxide::inflate::{
    core::{decompress, inflate_flags::*, DecompressorOxide},
    TINFLStatus,
};

pub type Read = unsafe extern "C" fn(*mut c_void, u32, *mut u8, usize) -> bool;
pub type Pump = Option<extern "C" fn()>;

pub struct File {
    pub ctx: *mut c_void,
    pub len: usize,
    pub read: Read,
    pub pump: Pump,
}
impl File {
    /// As much of the block as the file has at this offset.
    pub fn bytes<'a>(&self, offset: usize, block: &'a mut [u8]) -> Option<&'a mut [u8]> {
        let n = block.len().min(self.len.checked_sub(offset)?);
        if n == 0 || !unsafe { (self.read)(self.ctx, offset as u32, block.as_mut_ptr(), n) } {
            return None;
        }
        Some(&mut block[..n])
    }
    pub fn pump(&self) {
        if let Some(f) = self.pump {
            f()
        }
    }
}

#[derive(Clone, Copy, PartialEq)]
#[repr(u8)]
pub enum Armour {
    None = 0,
    Ascii85,
    Hex,
}
#[derive(Clone, Copy, PartialEq)]
#[repr(u8)]
pub enum Pack {
    None = 0,
    Flate,
    Lzw,
    Runs,
}
/// Image filters are left to the caller, always as the last step.
#[derive(Clone, Copy, PartialEq)]
#[repr(u8)]
pub enum Image {
    None = 0,
    Jpeg,
    Fax,
    Other,
}

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Spec {
    pub at: u32,
    pub len: u32,
    pub armour: Armour,
    pub pack: Pack,
    pub image: Image,
    pub predictor: u8,
    pub colors: u8,
    pub bits: u8,
    pub early: bool,
    pub columns: u32,
}
impl Spec {
    pub const RAW: Spec = Spec {
        at: 0,
        len: 0,
        armour: Armour::None,
        pack: Pack::None,
        image: Image::None,
        predictor: 1,
        colors: 1,
        bits: 8,
        early: true,
        columns: 1,
    };
    pub fn plain(&self) -> bool {
        self.armour == Armour::None && self.pack == Pack::None && self.predictor < 2
    }
}

const WINDOW: usize = 32768;
const ROW: usize = 32768;
const RAW: usize = 4096;
const CLEAR: usize = 256;

pub struct Decoder {
    spec: Spec,
    raw: [u8; RAW / 4],
    input: [u8; RAW],
    lo: usize,
    hi: usize,
    // Undecoded window bytes, as running totals.
    from: usize,
    to: usize,
    digits: u32,
    value: u64,
    run: usize,
    same: bool,
    // LZW
    bits: u32,
    have: u32,
    next: usize,
    last: usize,
    // Predictor
    row: usize,
    col: usize,
    tag: u8,
    left: [u8; 16],
    upper: [u8; 16],
    over: bool,
    grace: bool,
    pub damaged: bool,
    prefix: [u16; 4096],
    size: [u16; 4096],
    tail: [u8; 4096],
    line: [u8; ROW],
    window: [u8; WINDOW],
    inflate: DecompressorOxide,
}

impl Decoder {
    pub fn open(&mut self, spec: &Spec) -> bool {
        self.spec = *spec;
        self.lo = 0;
        self.hi = 0;
        self.from = 0;
        self.to = 0;
        self.digits = 0;
        self.value = 0;
        self.run = 0;
        self.bits = 0;
        self.have = 0;
        self.next = CLEAR + 2;
        self.last = usize::MAX;
        self.col = 0;
        self.over = false;
        self.grace = false;
        self.damaged = false;
        self.row = 0;
        self.tag = 255;
        if spec.predictor > 1 {
            let bits = spec.colors as usize * spec.bits as usize;
            let n = (spec.columns as usize).saturating_mul(bits).div_ceil(8);
            if n == 0 || n > ROW || bits > 128 {
                return false;
            }
            self.row = n;
            self.line[..n].fill(0);
        }
        if spec.pack == Pack::Flate {
            self.inflate.init();
        }
        true
    }

    fn source(&mut self, f: &File, mem: Option<&[u8]>) -> usize {
        let armour = self.spec.armour != Armour::None;
        let want = if armour { RAW / 4 } else { RAW }.min(self.spec.len as usize);
        let dst = if armour {
            &mut self.raw[..want]
        } else {
            &mut self.input[..want]
        };
        let at = self.spec.at as usize;
        let n = if want == 0 {
            0
        } else if let Some(mem) = mem {
            let part = mem.get(at..).unwrap_or(&[]);
            let n = part.len().min(want);
            dst[..n].copy_from_slice(&part[..n]);
            n
        } else {
            f.pump();
            f.bytes(at, dst).map_or(0, |b| b.len())
        };
        self.spec.at += n as u32;
        self.spec.len = if n == 0 { 0 } else { self.spec.len - n as u32 };
        n
    }

    // Refill the packed input. Zero at the end of the data.
    fn supply(&mut self, f: &File, mem: Option<&[u8]>) -> bool {
        self.lo = 0;
        self.hi = 0;
        while self.hi == 0 && !self.over {
            let n = self.source(f, mem);
            match self.spec.armour {
                Armour::None => self.hi = n,
                Armour::Ascii85 => self.ascii85(n),
                Armour::Hex => self.unhex(n),
            }
            if n == 0 {
                self.over = true;
            }
        }
        self.hi != 0
    }
    fn group(&mut self, n: usize) {
        let word = (self.value.min(u32::MAX as u64) as u32).to_be_bytes();
        self.input[self.hi..self.hi + n].copy_from_slice(&word[..n]);
        self.hi += n;
        self.digits = 0;
        self.value = 0;
    }
    fn ascii85(&mut self, n: usize) {
        for i in 0..n {
            match self.raw[i] {
                c if blank(c) => continue,
                b'z' if self.digits == 0 => self.group(4),
                c @ b'!'..=b'u' => {
                    self.value = self.value * 85 + (c - b'!') as u64;
                    self.digits += 1;
                    if self.digits == 5 {
                        self.group(4);
                    }
                }
                c => {
                    self.damaged |= c != b'~';
                    self.over = true;
                    break;
                }
            }
        }
        if (self.over || n == 0) && self.digits > 1 {
            let keep = self.digits as usize - 1;
            for _ in self.digits..5 {
                self.value = self.value * 85 + 84;
            }
            self.group(keep);
        }
    }
    fn unhex(&mut self, n: usize) {
        for i in 0..n {
            let c = self.raw[i];
            if c == b'>' {
                self.over = true;
                break;
            }
            if let Some(v) = hex(c) {
                self.value = self.value << 4 | v as u64;
                self.digits += 1;
                if self.digits == 2 {
                    self.input[self.hi] = self.value as u8;
                    self.hi += 1;
                    self.digits = 0;
                    self.value = 0;
                }
            }
        }
        if (self.over || n == 0) && self.digits == 1 {
            self.input[self.hi] = (self.value << 4) as u8;
            self.hi += 1;
            self.digits = 0;
        }
    }

    // Decode the next piece into the window. The previous one was consumed.
    fn unpack(&mut self, f: &File, mem: Option<&[u8]>) -> bool {
        loop {
            if self.lo == self.hi && self.spec.pack != Pack::Flate && !self.supply(f, mem) {
                return false;
            }
            let start = self.to;
            match self.spec.pack {
                Pack::None => {
                    let at = self.to % WINDOW;
                    let n = (self.hi - self.lo).min(WINDOW - at);
                    self.window[at..at + n].copy_from_slice(&self.input[self.lo..self.lo + n]);
                    self.lo += n;
                    self.to += n;
                }
                Pack::Runs => self.runs(),
                Pack::Lzw => self.lzw(),
                Pack::Flate => {
                    if self.lo == self.hi && !self.supply(f, mem) {
                        if self.grace || self.spec.armour != Armour::None || mem.is_some() {
                            self.damaged = true;
                            return false;
                        }
                        // A Length that is too short: go on behind it.
                        self.grace = true;
                        self.over = false;
                        self.spec.len = (f.len - (self.spec.at as usize).min(f.len)) as u32;
                        continue;
                    }
                    let (status, used, made) = decompress(
                        &mut self.inflate,
                        &self.input[self.lo..self.hi],
                        &mut self.window,
                        self.to % WINDOW,
                        TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_HAS_MORE_INPUT,
                    );
                    self.lo += used;
                    self.to += made;
                    f.pump();
                    match status {
                        TINFLStatus::Done => {
                            self.over = true;
                            self.lo = self.hi;
                            self.grace = true;
                            self.spec.pack = Pack::None;
                        }
                        TINFLStatus::NeedsMoreInput | TINFLStatus::HasMoreOutput
                            if used != 0 || made != 0 => {}
                        _ => {
                            self.damaged = true;
                            self.over = true;
                            self.lo = self.hi;
                            self.spec.pack = Pack::None;
                        }
                    }
                }
            }
            if self.to != start {
                return true;
            }
        }
    }
    fn put(&mut self, c: u8) {
        self.window[self.to % WINDOW] = c;
        self.to += 1;
    }
    fn runs(&mut self) {
        while self.lo < self.hi && self.to - self.from < WINDOW - 256 {
            let c = self.input[self.lo];
            self.lo += 1;
            if self.run == 0 {
                match c {
                    0..=127 => {
                        self.run = c as usize + 1;
                        self.same = false;
                    }
                    128 => {
                        self.over = true;
                        self.lo = self.hi;
                    }
                    _ => {
                        self.run = 257 - c as usize;
                        self.same = true;
                    }
                }
            } else if self.same {
                for _ in 0..self.run {
                    self.put(c);
                }
                self.run = 0;
            } else {
                self.put(c);
                self.run -= 1;
            }
        }
    }
    fn lzw(&mut self) {
        while self.to - self.from < WINDOW - 4096 {
            let next = self.next + self.spec.early as usize;
            let width = if next < 512 {
                9
            } else if next < 1024 {
                10
            } else if next < 2048 {
                11
            } else {
                12
            };
            while self.have < width {
                if self.lo == self.hi {
                    return;
                }
                self.bits = self.bits << 8 | self.input[self.lo] as u32;
                self.lo += 1;
                self.have += 8;
            }
            self.have -= width;
            let code = (self.bits >> self.have) as usize & ((1 << width) - 1);
            if code == CLEAR {
                self.next = CLEAR + 2;
                self.last = usize::MAX;
                continue;
            }
            if code == CLEAR + 1 || code > self.next || code == self.next && self.last == usize::MAX
            {
                self.damaged |= code != CLEAR + 1;
                self.over = true;
                self.lo = self.hi;
                return;
            }
            // A code that is just being defined repeats its own first byte.
            let known = if code < self.next { code } else { self.last };
            let n = self.length(known);
            let mut at = self.to + n;
            let mut c = known;
            while c >= CLEAR + 2 {
                at -= 1;
                self.window[at % WINDOW] = self.tail[c];
                c = self.prefix[c] as usize;
            }
            self.window[(at - 1) % WINDOW] = c as u8;
            self.to += n;
            if code == self.next {
                self.put(c as u8);
            }
            if self.last != usize::MAX && self.next < 4096 {
                self.prefix[self.next] = self.last as u16;
                self.tail[self.next] = c as u8;
                self.size[self.next] = (self.length(self.last) + 1) as u16;
                self.next += 1;
            }
            self.last = code;
        }
    }
    fn length(&self, code: usize) -> usize {
        if code < CLEAR + 2 {
            1
        } else {
            self.size[code] as usize
        }
    }

    // Undo the predictor in place, one byte after the other.
    fn restore(&mut self, c: u8) -> u8 {
        let bpp = (self.spec.colors as usize * self.spec.bits as usize).div_ceil(8);
        let i = self.col;
        let k = i % bpp;
        let (left, corner) = if i < bpp {
            (0, 0)
        } else {
            (self.left[k], self.upper[k])
        };
        let above = self.line[i];
        let v = match self.tag {
            1 => c.wrapping_add(left),
            2 => c.wrapping_add(above),
            3 => c.wrapping_add(((left as u16 + above as u16) / 2) as u8),
            4 => {
                let (a, b, d) = (left as i32, above as i32, corner as i32);
                let p = a + b - d;
                let (x, y, z) = ((p - a).abs(), (p - b).abs(), (p - d).abs());
                c.wrapping_add(if x <= y && x <= z {
                    left
                } else if y <= z {
                    above
                } else {
                    corner
                })
            }
            _ => c,
        };
        self.left[k] = v;
        self.upper[k] = above;
        self.line[i] = v;
        v
    }

    /// Fills out as far as the data goes. Zero is the end.
    pub fn read(&mut self, f: &File, mem: Option<&[u8]>, out: &mut [u8]) -> usize {
        let mut n = 0;
        while n < out.len() {
            if self.from == self.to && !self.unpack(f, mem) {
                break;
            }
            let at = self.from % WINDOW;
            let have = (self.to - self.from).min(WINDOW - at);
            if self.spec.predictor < 2 {
                let k = have.min(out.len() - n);
                out[n..n + k].copy_from_slice(&self.window[at..at + k]);
                self.from += k;
                n += k;
                continue;
            }
            let png = self.spec.predictor >= 10;
            let mut used = 0;
            while used < have && n < out.len() {
                let c = self.window[at + used];
                used += 1;
                if png && self.col == 0 && self.tag == 255 {
                    self.tag = c;
                    continue;
                }
                let v = if png {
                    self.restore(c)
                } else {
                    self.tiff(c)
                };
                out[n] = v;
                n += 1;
                self.col += 1;
                if self.col == self.row {
                    self.col = 0;
                    self.tag = 255;
                }
            }
            self.from += used;
        }
        n
    }
    fn tiff(&mut self, c: u8) -> u8 {
        let colors = self.spec.colors as usize;
        if self.spec.bits != 8 {
            return c;
        }
        let k = self.col % colors;
        let v = if self.col < colors {
            c
        } else {
            c.wrapping_add(self.left[k])
        };
        self.left[k] = v;
        v
    }
    pub fn skip(&mut self, f: &File, mut n: usize) -> bool {
        let mut waste = [0u8; 256];
        while n > 0 {
            let part = n.min(waste.len());
            let got = self.read(f, None, &mut waste[..part]);
            if got == 0 {
                return false;
            }
            n -= got;
        }
        true
    }
}

/// A sliding view of decoded data for the tokenizer: half of the buffer or
/// the whole rest is there after fill().
pub struct Feed<const N: usize> {
    pub lo: usize,
    pub hi: usize,
    pub end: bool,
    pub data: [u8; N],
}
impl<const N: usize> Feed<N> {
    pub fn start(&mut self) {
        self.lo = 0;
        self.hi = 0;
        self.end = false;
    }
    pub fn left(&self) -> &[u8] {
        &self.data[self.lo..self.hi]
    }
    /// Sets the position to where a tokenizer over left() stopped.
    pub fn at(&mut self, rest: usize) {
        self.lo = self.hi - rest.min(self.hi);
    }
    pub fn fill(&mut self, mut read: impl FnMut(&mut [u8]) -> usize) {
        if self.end || self.hi - self.lo >= N / 2 {
            return;
        }
        self.data.copy_within(self.lo..self.hi, 0);
        self.hi -= self.lo;
        self.lo = 0;
        let n = read(&mut self.data[self.hi..]);
        self.end = n < N - self.hi;
        self.hi += n;
    }
}

#[cfg(test)]
pub mod tests {
    use super::*;
    use core::mem;

    pub fn decoder() -> Box<Decoder> {
        unsafe { Box::<Decoder>::new_zeroed().assume_init() }
    }
    unsafe extern "C" fn none(_: *mut c_void, _: u32, _: *mut u8, _: usize) -> bool {
        false
    }
    pub fn all(d: &mut Decoder, spec: Spec, data: &[u8], piece: usize) -> Vec<u8> {
        let f = File {
            ctx: core::ptr::null_mut(),
            len: 0,
            read: none,
            pump: None,
        };
        let mut out = Vec::new();
        let mut buf = vec![0u8; piece];
        let spec = Spec {
            at: 0,
            len: data.len() as u32,
            ..spec
        };
        if !d.open(&spec) {
            return out;
        }
        loop {
            let n = d.read(&f, Some(data), &mut buf);
            if n == 0 || out.len() > 1 << 20 {
                return out;
            }
            out.extend_from_slice(&buf[..n]);
        }
    }

    #[test]
    fn adobe_ascii85_expansion_and_invalid_input() {
        let mut d = decoder();
        let spec = Spec {
            armour: Armour::Ascii85,
            ..Spec::RAW
        };
        for piece in [1, 3, 64] {
            assert_eq!(
                all(&mut d, spec, b"z 87cURD]j7BEbo80~>", piece),
                b"\0\0\0\0Hello world!"
            );
            assert_eq!(all(&mut d, spec, b"!!~>", piece), [0]);
        }
        for (bad, n) in [(b"uuuuu~>".as_slice(), 4), (b"!~>", 0), (b"!!!!!", 4), (b"!!\x80", 1)] {
            assert_eq!(all(&mut d, spec, bad, 9).len(), n);
        }
        let hex = Spec {
            armour: Armour::Hex,
            ..Spec::RAW
        };
        assert_eq!(all(&mut d, hex, b"4 86 9 7>zz", 2), b"Hip");
    }

    #[test]
    fn lzw_runs_and_predictors() {
        let mut d = decoder();
        let lzw = Spec {
            pack: Pack::Lzw,
            ..Spec::RAW
        };
        // The example of ISO 32000-1, 7.4.4.2.
        let data = [0x80, 0x0b, 0x60, 0x50, 0x22, 0x0c, 0x0c, 0x85, 0x01];
        assert_eq!(all(&mut d, lzw, &data, 5), [45, 45, 45, 45, 45, 65, 45, 45, 45, 66]);
        let runs = Spec {
            pack: Pack::Runs,
            ..Spec::RAW
        };
        assert_eq!(all(&mut d, runs, &[2, 1, 2, 3, 254, 9, 128, 7], 2), [1, 2, 3, 9, 9, 9]);
        let png = Spec {
            predictor: 12,
            columns: 3,
            ..Spec::RAW
        };
        let rows = [2u8, 1, 2, 3, 2, 1, 1, 1, 1, 5, 1, 1, 4, 0, 0, 0, 3, 2, 2, 2];
        for piece in [1, 4, 100] {
            assert_eq!(
                all(&mut d, png, &rows, piece),
                [1, 2, 3, 2, 3, 4, 5, 6, 7, 5, 6, 7, 4, 7, 9]
            );
        }
        let huge = Spec {
            predictor: 15,
            columns: u32::MAX,
            ..Spec::RAW
        };
        assert!(all(&mut d, huge, &rows, 4).is_empty());
        assert!(mem::size_of::<Decoder>() < 110 * 1024);
    }
}
