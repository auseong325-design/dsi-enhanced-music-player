//! Bounded scanline decoder for non-interlaced PNG album art.
//! Only the caller owns memory and files. The inflate history is kept separate
//! from unfiltered rows, so wrapping it cannot change a future up/Paeth byte.
use core::{ffi::c_void, mem, ptr, slice};
use miniz_oxide::inflate::{
    core::{decompress, inflate_flags::*, DecompressorOxide},
    TINFLStatus,
};

type Read = unsafe extern "C" fn(*mut c_void, *mut u8, usize) -> bool;
type Setup = unsafe extern "C" fn(*mut c_void, u32, u32, usize) -> *mut u8;
type Emit = unsafe extern "C" fn(*mut c_void, *const u8) -> bool;
type Enough = unsafe extern "C" fn(*mut c_void) -> bool;

const HISTORY: usize = 32768;
const BLOCK: usize = 2048;
const PALETTE: usize = 256 * 4;
const STATE: usize = mem::size_of::<DecompressorOxide>();
const _: () = assert!(mem::align_of::<DecompressorOxide>() <= mem::align_of::<u64>());
const _: () = assert!(!mem::needs_drop::<DecompressorOxide>());

const CRC: [u32; 256] = {
    let mut t = [0; 256];
    let mut i = 0;
    while i < 256 {
        let mut v = i as u32;
        let mut j = 0;
        while j < 8 {
            v = (v >> 1) ^ (0xedb88320 & 0u32.wrapping_sub(v & 1));
            j += 1;
        }
        t[i] = v;
        i += 1;
    }
    t
};

pub(crate) fn crc(mut v: u32, bytes: &[u8]) -> u32 {
    for &b in bytes {
        v = CRC[((v as u8) ^ b) as usize] ^ (v >> 8);
    }
    v
}

fn be32(s: &[u8]) -> u32 {
    u32::from_be_bytes([s[0], s[1], s[2], s[3]])
}

fn be16(s: &[u8]) -> u16 {
    u16::from_be_bytes([s[0], s[1]])
}

fn unfilter(filter: u8, stride: usize, bytes: &mut [u8], prev: &[u8]) -> bool {
    if filter == 0 {
        return true;
    }
    if filter > 4 {
        return false;
    }
    for i in 0..bytes.len() {
        let a = if i >= stride { bytes[i - stride] } else { 0 };
        let b = prev[i];
        let base = match filter {
            1 => a,
            2 => b,
            3 => ((a as u16 + b as u16) >> 1) as u8,
            _ => {
                let c = if i >= stride { prev[i - stride] } else { 0 };
                let da = b as i32 - c as i32;
                let db = a as i32 - c as i32;
                let dc = (da + db).abs();
                if da.abs() <= db.abs() && da.abs() <= dc {
                    a
                } else if db.abs() <= dc {
                    b
                } else {
                    c
                }
            }
        };
        bytes[i] = bytes[i].wrapping_add(base);
    }
    true
}

struct Rows<'a> {
    kind: u8,
    bits: usize,
    stride: usize,
    left: usize,
    background: [u8; 3],
    key: Option<[u16; 3]>,
    colors: usize,
    palette: &'a mut [u8],
    buf: &'a mut [u8],
    prev: &'a mut [u8],
    rgb: &'a mut [u8],
    filled: usize,
    swapped: bool,
    ctx: *mut c_void,
    emit: Emit,
}

impl Rows<'_> {
    // Convert to RGB888 before downsampling. Compare transparent keys at
    // native sample depth, including the low byte of a 16-bit component.
    fn convert(&mut self) -> bool {
        let data = &self.buf[1..];
        if self.kind == 2 && self.bits == 8 && self.key.is_none() {
            self.rgb.copy_from_slice(data);
            return true;
        }
        for (x, dest) in self.rgb.as_chunks_mut::<3>().0.iter_mut().enumerate() {
            let mut alpha = 255;
            if self.kind == 3 || self.bits < 8 {
                let shift = 8 - self.bits - ((x * self.bits) & 7);
                let mask = (1usize << self.bits) - 1;
                let v = ((data[(x * self.bits) >> 3] >> shift) as usize) & mask;
                if self.kind == 3 {
                    if v >= self.colors {
                        return false;
                    }
                    dest.copy_from_slice(&self.palette[v * 4..v * 4 + 3]);
                    alpha = self.palette[v * 4 + 3];
                } else {
                    let gray = (v * (255 / mask)) as u8;
                    dest.fill(gray);
                    if self.key == Some([v as u16; 3]) {
                        alpha = 0;
                    }
                }
            } else {
                let d = &data[x * self.stride..];
                let step = self.bits >> 3;
                let color = self.kind & 2 != 0;
                if color {
                    dest.copy_from_slice(&[d[0], d[step], d[step * 2]]);
                } else {
                    dest.fill(d[0]);
                }
                if self.kind & 4 != 0 {
                    alpha = d[self.stride - step];
                } else if let Some(key) = self.key {
                    let sample = |c| {
                        if step == 2 {
                            be16(&d[c * 2..])
                        } else {
                            d[c] as u16
                        }
                    };
                    let value = if color {
                        [sample(0), sample(1), sample(2)]
                    } else {
                        [sample(0); 3]
                    };
                    if key == value {
                        alpha = 0;
                    }
                }
            }
            if alpha != 255 {
                let a = alpha as u32;
                for (v, &bg) in dest.iter_mut().zip(self.background.iter()) {
                    *v = ((*v as u32 * a + bg as u32 * (255 - a) + 127) / 255) as u8;
                }
            }
        }
        true
    }

    fn push(&mut self, mut data: &[u8]) -> bool {
        while !data.is_empty() {
            if self.left == 0 {
                return false;
            }
            let n = (self.buf.len() - self.filled).min(data.len());
            self.buf[self.filled..self.filled + n].copy_from_slice(&data[..n]);
            data = &data[n..];
            self.filled += n;
            if self.filled == self.buf.len() {
                if !unfilter(
                    self.buf[0],
                    self.stride,
                    &mut self.buf[1..],
                    &self.prev[1..],
                ) || !self.convert()
                    || !unsafe { (self.emit)(self.ctx, self.rgb.as_ptr()) }
                {
                    return false;
                }
                mem::swap(&mut self.buf, &mut self.prev);
                self.swapped = !self.swapped;
                self.filled = 0;
                self.left -= 1;
            }
        }
        true
    }
}

// miniz_oxide 0.9.1 documents all-zero initialization for this type.
// Check the validity of that bit pattern at compile time on both targets.
// A temporary DecompressorOxide::new() exceeds the entire ARM9 DTCM stack.
const _: DecompressorOxide = unsafe { mem::zeroed() };

#[derive(Clone, Copy)]
enum Stage {
    Tag,
    Body,
    Inflate,
    Sum,
}

/// What is kept between two calls. It lies at the start of the caller's
/// buffer, followed by the inflate state and the bytes of all rows.
struct Png {
    ctx: *mut c_void,
    read: Read,
    emit: Emit,
    bytes: usize,
    width: usize,
    row: usize,
    bits: usize,
    stride: usize,
    left: usize,
    filled: usize,
    colors: usize,
    offset: usize,
    budget: usize,
    chunks: usize,
    len: usize,
    piece: usize,
    used: usize,
    sum: u32,
    key: Option<[u16; 3]>,
    tag: [u8; 4],
    background: [u8; 3],
    kind: u8,
    stage: Stage,
    swapped: bool,
    has_idat: bool,
    after_idat: bool,
    transparent: bool,
    done: bool,
}
const HEAD: usize = mem::size_of::<Png>().next_multiple_of(8);
const _: () = assert!(mem::align_of::<Png>() <= mem::align_of::<u64>());
const _: () = assert!(!mem::needs_drop::<Png>());

const FAILED: i32 = 0;
const FINISHED: i32 = 1;
const LATER: i32 = -1;

impl Png {
    unsafe fn read(&self, bytes: &mut [u8]) -> bool {
        (self.read)(self.ctx, bytes.as_mut_ptr(), bytes.len())
    }

    // The head of a chunk: may it come here?
    fn admit(&mut self, head: &[u8; 8], rows: &Rows) -> bool {
        let key = &head[4..];
        let len = be32(head) as usize;
        if len > self.budget
            || !key.iter().all(u8::is_ascii_alphabetic)
            || key[2].is_ascii_lowercase()
        {
            return false;
        }
        self.budget -= len;
        if self.has_idat && key != b"IDAT" {
            self.after_idat = true;
        }
        let kind = self.kind;
        match key {
            b"PLTE"
                if !(self.has_idat
                    || self.transparent
                    || rows.colors != 0
                    || kind == 0
                    || kind == 4
                    || len == 0
                    || len > 768
                    || len % 3 != 0
                    || (kind == 3 && len / 3 > 1 << self.bits)) => {}
            b"tRNS"
                if !self.has_idat
                    && !self.transparent
                    && ((kind == 3 && len > 0 && len <= rows.colors)
                        || (kind == 2 && len == 6)
                        || (kind == 0 && len == 2)) => {}
            b"IDAT" if !self.after_idat && (kind != 3 || rows.colors > 0) => {
                self.has_idat = true;
            }
            b"IEND" if len == 0 && self.done && rows.left == 0 => {}
            _ if key[0].is_ascii_lowercase() && key != b"tRNS" => {}
            _ => return false,
        }
        self.sum = crc(!0, key);
        self.tag.copy_from_slice(key);
        self.len = len;
        true
    }

    unsafe fn run(
        &mut self,
        inflater: &mut DecompressorOxide,
        history: &mut [u8],
        block: &mut [u8],
        rows: &mut Rows,
        enough: Enough,
    ) -> i32 {
        loop {
            match self.stage {
                Stage::Tag => {
                    let mut head = [0; 8];
                    self.chunks += 1;
                    if self.chunks > 8192 || !self.read(&mut head) || !self.admit(&head, rows) {
                        return FAILED;
                    }
                    self.stage = Stage::Body;
                }
                Stage::Body if self.len == 0 => self.stage = Stage::Sum,
                Stage::Body => {
                    let n = self.len.min(BLOCK);
                    let piece = &mut block[..n];
                    if !self.read(piece) {
                        return FAILED;
                    }
                    self.sum = crc(self.sum, piece);
                    self.len -= n;
                    match &self.tag {
                        b"PLTE" => {
                            rows.colors = n / 3;
                            for (dst, src) in rows
                                .palette
                                .as_chunks_mut::<4>()
                                .0
                                .iter_mut()
                                .zip(piece.as_chunks::<3>().0.iter())
                            {
                                dst[..3].copy_from_slice(src);
                                dst[3] = 255;
                            }
                        }
                        b"tRNS" => {
                            self.transparent = true;
                            if self.kind == 3 {
                                for (i, &alpha) in piece.iter().enumerate() {
                                    rows.palette[i * 4 + 3] = alpha;
                                }
                            } else {
                                let k = if self.kind == 2 {
                                    [be16(piece), be16(&piece[2..]), be16(&piece[4..])]
                                } else {
                                    [be16(piece); 3]
                                };
                                if k.iter().any(|&v| v as usize >= (1 << self.bits)) {
                                    return FAILED;
                                }
                                rows.key = Some(k);
                            }
                        }
                        b"IDAT" => {
                            if self.done {
                                return FAILED;
                            }
                            self.piece = n;
                            self.used = 0;
                            self.stage = Stage::Inflate;
                        }
                        _ => {}
                    }
                }
                Stage::Inflate => {
                    let (status, count, produced) = decompress(
                        inflater,
                        &block[self.used..self.piece],
                        history,
                        self.offset,
                        TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_HAS_MORE_INPUT,
                    );
                    if !rows.push(&history[self.offset..self.offset + produced]) {
                        return FAILED;
                    }
                    self.used += count;
                    self.offset = (self.offset + produced) & (HISTORY - 1);
                    match status {
                        TINFLStatus::Done if self.used == self.piece => {
                            self.done = true;
                            self.stage = Stage::Body;
                        }
                        TINFLStatus::NeedsMoreInput if self.used == self.piece => {
                            self.stage = Stage::Body;
                        }
                        TINFLStatus::HasMoreOutput if count != 0 || produced != 0 => {}
                        _ => return FAILED,
                    }
                    if enough(self.ctx) {
                        return LATER;
                    }
                }
                Stage::Sum => {
                    let mut stored = [0; 4];
                    if !self.read(&mut stored) || be32(&stored) != !self.sum {
                        return FAILED;
                    }
                    if &self.tag == b"IEND" {
                        return FINISHED;
                    }
                    self.stage = Stage::Tag;
                }
            }
        }
    }
}

/// Reads the header and takes a buffer from the caller. The result is what
/// music_png_more needs, or null.
///
/// # Safety
/// Callbacks are valid and synchronous. read_exact must fill all requested
/// bytes on success. setup returns null or a fresh, zeroed, malloc-aligned
/// buffer of the requested size, exclusive until the last call of
/// music_png_more has returned. ctx and the callbacks stay valid as long.
#[no_mangle]
pub unsafe extern "C" fn music_png_open(
    ctx: *mut c_void,
    background: u16,
    read_exact: Read,
    setup: Setup,
    emit_row: Emit,
) -> *mut c_void {
    let mut header = [0; 33];
    if !read_exact(ctx, header.as_mut_ptr(), header.len())
        || &header[..16] != b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR"
        || header[26..29] != [0, 0, 0]
        || !crc(!0, &header[12..29]) != be32(&header[29..])
    {
        return ptr::null_mut();
    }
    let width = be32(&header[16..]) as usize;
    let height = be32(&header[20..]) as usize;
    if !(1..=8192).contains(&width) || !(1..=8192).contains(&height) || width * height > 16_777_216
    {
        return ptr::null_mut();
    }
    let bits = header[24] as usize;
    let kind = header[25];
    let channels = match (kind, bits) {
        (0, 1 | 2 | 4 | 8 | 16) | (3, 1 | 2 | 4 | 8) => 1,
        (2, 8 | 16) => 3,
        (4, 8 | 16) => 2,
        (6, 8 | 16) => 4,
        _ => return ptr::null_mut(),
    };
    let row = (width * bits * channels).div_ceil(8) + 1;
    let bytes = HISTORY + BLOCK + PALETTE + row * 2 + width * 3;
    let storage = setup(ctx, width as u32, height as u32, HEAD + STATE + bytes);
    if storage.is_null() {
        return ptr::null_mut();
    }
    storage.cast::<Png>().write(Png {
        ctx,
        read: read_exact,
        emit: emit_row,
        bytes,
        width,
        row,
        bits,
        stride: (bits * channels).div_ceil(8),
        left: height,
        filled: 0,
        colors: 0,
        offset: 0,
        budget: 32 * 1024 * 1024,
        chunks: 0,
        len: 0,
        piece: 0,
        used: 0,
        sum: 0,
        key: None,
        tag: [0; 4],
        background: [0, 5, 10].map(|shift| {
            let v = ((background >> shift) & 31u16) as u8;
            v << 3 | v >> 2
        }),
        kind,
        stage: Stage::Tag,
        swapped: false,
        has_idat: false,
        after_idat: false,
        transparent: false,
        done: false,
    });
    // setup guarantees zeroed bytes. Reset through the public API so the
    // stream does not depend on the numeric value of the Start variant.
    (*storage.add(HEAD).cast::<DecompressorOxide>()).init();
    storage.cast()
}

/// Goes on until the picture is finished (1), cannot be read (0), or enough
/// answers true between two blocks (-1): then call it again.
///
/// # Safety
/// png comes from music_png_open and has not finished or failed yet.
/// emit_row may read exactly width*3 bytes during the callback and must not
/// retain the pointer.
#[no_mangle]
pub unsafe extern "C" fn music_png_more(png: *mut c_void, enough: Enough) -> i32 {
    let storage = png.cast::<u8>();
    let p = &mut *storage.cast::<Png>();
    let inflater = &mut *storage.add(HEAD).cast::<DecompressorOxide>();
    let (history, rest) =
        slice::from_raw_parts_mut(storage.add(HEAD + STATE), p.bytes).split_at_mut(HISTORY);
    let (block, rest) = rest.split_at_mut(BLOCK);
    let (palette, rest) = rest.split_at_mut(PALETTE);
    let (one, rest) = rest.split_at_mut(p.row);
    let (two, rgb) = rest.split_at_mut(p.row);
    debug_assert_eq!(rgb.len(), p.width * 3);
    let (buf, prev) = if p.swapped { (two, one) } else { (one, two) };
    let mut rows = Rows {
        kind: p.kind,
        bits: p.bits,
        stride: p.stride,
        left: p.left,
        background: p.background,
        key: p.key,
        colors: p.colors,
        palette,
        buf,
        prev,
        rgb,
        filled: p.filled,
        swapped: p.swapped,
        ctx: p.ctx,
        emit: p.emit,
    };
    let result = p.run(inflater, history, block, &mut rows, enough);
    (p.left, p.filled, p.colors) = (rows.left, rows.filled, rows.colors);
    (p.key, p.swapped) = (rows.key, rows.swapped);
    result
}

unsafe extern "C" fn never(_: *mut c_void) -> bool {
    false
}

/// The whole picture in one call.
///
/// # Safety
/// As for music_png_open and music_png_more.
#[no_mangle]
pub unsafe extern "C" fn music_png(
    ctx: *mut c_void,
    background: u16,
    read_exact: Read,
    setup: Setup,
    emit_row: Emit,
) -> bool {
    let png = music_png_open(ctx, background, read_exact, setup, emit_row);
    !png.is_null() && music_png_more(png, never) == FINISHED
}
