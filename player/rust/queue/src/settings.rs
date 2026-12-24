//! Bounded parser shared by legacy v0.24/25 and checksummed settings.
//! No libc numeric parsing and no partial paths on malformed input.
use core::{slice, str};

#[repr(C)]
#[derive(Default)]
struct Point {
    sample: u64,
    ordinal: u32,
    offset: u32,
    guard: u32,
    estimated: u32,
}

impl Point {
    fn parse(v: &str) -> Option<Self> {
        let mut parts = v.split(',');
        let mut number = || parts.next()?.parse::<u32>().ok();
        let lo = u64::from(number()?);
        let hi = u64::from(number()?);
        let ordinal = number()?;
        let offset = number()?;
        let guard = number()?;
        let estimated = number()?;
        if parts.next().is_some() || offset > i32::MAX as u32 || estimated > 1 {
            return None;
        }
        Some(Self {
            sample: lo | (hi << 32),
            ordinal,
            offset,
            guard,
            estimated,
        })
    }
}

#[repr(C)]
struct Fields {
    vol_db: i32,
    headroom: i32,
    replaygain: i32,
    big: i32,
    view: i32,
    repeat: i32,
    shuffle: i32,
    theme: i32,
    flow: i32,
    eq_on: i32,
    preset: i32,
    block: i32,
    idle: i32,
    economy: i32,
    tone: i32,
    pos: u32,
    queue_crc: u32,
    queue_track: u32,
    bands: [i8; 10],
    theme_id: [u8; 32],
    path: [u8; 512],
    point: Point,
    english: u8,
    effects: u8,
    still: u8,
    saver: u8,
    lid_lock: u8,
    binding: [u8; 12],
    top_cycle: u8,
    usb: u8,
    usb_sound: u8,
    start_sound: u8,
}

fn text(dst: &mut [u8], v: &str) {
    if v.len() < dst.len() && !v.chars().any(char::is_control) {
        dst.fill(0);
        dst[..v.len()].copy_from_slice(v.as_bytes());
    }
}

impl Fields {
    fn parse(&mut self, bytes: &[u8], presets: i32) -> bool {
        let mut found = false;
        for raw in bytes.split(|b| *b == b'\n') {
            let Ok(line) = str::from_utf8(raw) else {
                continue;
            };
            let Some((k, v)) = line.trim_end_matches('\r').split_once('=') else {
                continue;
            };
            let num = |min, max, fallback| {
                v.parse::<i32>()
                    .ok()
                    .filter(|n| (min..=max).contains(n))
                    .unwrap_or(fallback)
            };
            match k {
                "volume" => self.vol_db = num(-41, 0, 0),
                "headroom" => self.headroom = num(0, 2, 1),
                "replaygain" => self.replaygain = num(0, 2, 0),
                "list_big" => self.big = num(0, 1, 0),
                "top_view" => self.view = num(0, 3, 0),
                "top_cycle" => self.top_cycle = num(1, 15, 15) as u8,
                "usb" => self.usb = num(0, 15, 0) as u8,
                "usb_sound" => {
                    let both = num(0, 79, 0);
                    self.usb_sound = if both & 15 <= presets { both as u8 } else { 0 };
                }
                "repeat" => self.repeat = num(0, 2, 0),
                "shuffle" => self.shuffle = num(0, 1, 0),
                "theme" => self.theme = num(0, 1, 0),
                "theme_id" => text(&mut self.theme_id, v),
                "list_flow" => self.flow = num(0, 1, 1),
                "eq_on" => self.eq_on = num(0, 1, 0),
                "eq_preset" => self.preset = num(0, presets, 0),
                "eq_custom" => {
                    for (band, gain) in self.bands.iter_mut().zip(v.split(',')) {
                        *band = gain.parse::<i32>().unwrap_or(0).clamp(-12, 12) as i8;
                    }
                }
                "block" => self.block = num(0, 4, 0),
                "idle" => self.idle = num(0, 4, 0),
                "tone" => self.tone = num(0, 4, 0),
                "economy" => self.economy = num(0, 1, 0),
                "path" if v.starts_with("sd:/") || v.starts_with("fat:/") => {
                    if !v.contains('\\') && !v.split('/').any(|c| c == "..") {
                        text(&mut self.path, v);
                    }
                }
                "english" => self.english = num(0, 1, 0) as u8,
                "effects" => self.effects = num(0, 3, 1) as u8,
                "still" => self.still = num(0, 1, 0) as u8,
                "saver" => self.saver = num(0, 6, 0) as u8,
                "lid_lock" => self.lid_lock = num(0, 1, 0) as u8,
                "start_sound" => self.start_sound = num(0, 1, 1) as u8,
                "buttons" => {
                    // A partial or unknown map must not strand the controls.
                    self.binding.fill(0);
                    if v.len() == self.binding.len()
                        && v.bytes().all(|c| (b'A'..=b'T').contains(&c))
                    {
                        for (key, value) in self.binding.iter_mut().zip(v.bytes()) {
                            *key = value - b'A';
                        }
                    }
                }
                "mp3_point" => self.point = Point::parse(v).unwrap_or_default(),
                "pos_ms" => self.pos = v.parse().unwrap_or(0),
                "queue_crc" => self.queue_crc = v.parse().unwrap_or(0),
                "queue_track" => self.queue_track = v.parse().unwrap_or(0),
                _ => continue,
            }
            found = true;
        }
        found
    }
}

#[no_mangle]
unsafe extern "C" fn music_settings(
    out: *mut Fields,
    size: usize,
    p: *const u8,
    n: usize,
    presets: i32,
) -> i32 {
    if out.is_null() || size != core::mem::size_of::<Fields>() || p.is_null() || n > 2048 {
        return 0;
    }
    // C initializes the complete struct with defaults before parsing.
    i32::from(unsafe { &mut *out }.parse(unsafe { slice::from_raw_parts(p, n) }, presets))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn resume_point_is_all_or_nothing() {
        let p = Point::parse("128,2,98172,3370013,4294967295,1").unwrap();
        assert_eq!(p.sample, (2u64 << 32) + 128);
        assert_eq!(
            (p.ordinal, p.offset, p.guard, p.estimated),
            (98172, 3370013, u32::MAX, 1)
        );
        for text in [
            "",
            "0,0,2,1,4",
            "0,0,1,1,0,0,0",
            "0,0,1,1,0,2",
            "1,0,-1,0,0,0",
            "0,0,0,2147483648,0,0",
            "0,0,1,1,4294967296,1",
        ] {
            assert!(Point::parse(text).is_none());
        }
    }
    #[test]
    fn top_view_mask_and_legacy_files() {
        let mut f: Fields = unsafe { core::mem::zeroed() };
        f.top_cycle = 15;
        assert!(f.parse(b"top_view=2\n", 12));
        assert_eq!((f.view, f.top_cycle), (2, 15));
        for mask in 1..=15 {
            assert!(f.parse(format!("top_cycle={mask}\n").as_bytes(), 12));
            assert_eq!(f.top_cycle, mask);
            assert_eq!(f.view, 2);
        }
        for bad in ["", "0", "16", "-1", "4.5", "abc", "255"] {
            f.top_cycle = 7;
            assert!(f.parse(format!("top_cycle={bad}\n").as_bytes(), 12));
            assert_eq!(f.top_cycle, 15);
        }
    }
    #[test]
    fn usb_page_memory() {
        let mut f: Fields = unsafe { core::mem::zeroed() };
        assert!(f.parse(b"volume=-5\n", 12));
        assert_eq!(f.usb, 0);
        for bits in 0..=15 {
            assert!(f.parse(format!("usb={bits}\n").as_bytes(), 12));
            assert_eq!(f.usb, bits);
        }
        for bad in ["", "16", "-1", "1.5", "abc", "255"] {
            f.usb = 3;
            assert!(f.parse(format!("usb={bad}\n").as_bytes(), 12));
            assert_eq!(f.usb, 0);
        }
        // The equalizer in the low half, one of five sound modes above it.
        assert_eq!(f.usb_sound, 0);
        for good in [1, 12, 16, 64 + 12] {
            assert!(f.parse(format!("usb_sound={good}\n").as_bytes(), 12));
            assert_eq!(f.usb_sound, good);
        }
        for bad in ["", "13", "80", "-1", "31", "256"] {
            f.usb_sound = 3;
            assert!(f.parse(format!("usb_sound={bad}\n").as_bytes(), 12));
            assert_eq!(f.usb_sound, 0);
        }
    }
    #[test]
    fn ui_settings_and_key_map() {
        let mut f: Fields = unsafe { core::mem::zeroed() };
        f.effects = 1;
        f.start_sound = 1;
        assert!(f.parse(b"volume=-5\n", 12));
        assert_eq!((f.effects, f.start_sound, f.binding), (1, 1, [0; 12]));
        for (line, want) in [("0", 0), ("1", 1), ("2", 1), ("", 1), ("-1", 1)] {
            f.start_sound = 0;
            assert!(f.parse(format!("start_sound={line}\n").as_bytes(), 12));
            assert_eq!(f.start_sound, want, "start_sound={line}");
        }
        assert!(f.parse(
            b"english=1\neffects=3\nstill=1\nsaver=2\nlid_lock=1\nbuttons=ABCDEFGHIJKQ\n",
            12
        ));
        assert_eq!(
            [f.english, f.effects, f.still, f.saver, f.lid_lock],
            [1, 3, 1, 2, 1]
        );
        assert_eq!(f.binding, [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 16]);
        assert_eq!(f.tone, 0);
        assert!(f.parse(b"tone=4\n", 12));
        assert_eq!(f.tone, 4);
        assert!(f.parse(b"tone=5\n", 12));
        assert_eq!(f.tone, 0);
        for data in [
            "buttons=ABC",
            "buttons=ABCDEFGHIJKU",
            "buttons=ABCDEFGHIJKLM",
        ] {
            f.binding.fill(8);
            assert!(f.parse(data.as_bytes(), 12));
            assert_eq!(f.binding, [0; 12]);
        }
        assert!(f.parse(b"english=2\neffects=4\nstill=-1\nsaver=7\nlid_lock=7\n", 12));
        assert_eq!(
            [f.english, f.effects, f.still, f.saver, f.lid_lock],
            [0, 1, 0, 0, 0]
        );
    }

    #[test]
    fn checked_numbers_and_names() {
        let mut f: Fields = unsafe { core::mem::zeroed() };
        assert!(f.parse(b"volume=-16\r\npos_ms=-18\nheadroom=99\ntheme_id=a\xff\npath=fat:/../a.mp3\neq_custom=33,-88,5,-,99999999999999999\nrepeat=-999999999999\nidle=2\n", 12));
        assert_eq!(
            (f.vol_db, f.pos, f.headroom, f.repeat, f.idle),
            (-16, 0, 1, 0, 2)
        );
        assert_eq!(&f.bands[..5], &[12, -12, 5, 0, 0]);
        assert_eq!((f.path[0], f.theme_id[0]), (0, 0));
        assert!(f.parse(
            format!(
                "path=sd:/{}\ntheme_id=bright\npos_ms=4294967295",
                "가".repeat(300)
            )
            .as_bytes(),
            12
        ));
        assert_eq!(f.path[0], 0);
        assert_eq!(f.pos, u32::MAX);
    }
}
