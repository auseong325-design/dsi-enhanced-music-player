#![cfg_attr(not(test), no_std)]

mod archive;
mod browser;
mod ebook;
mod edit;
mod formats;
mod hwp;
mod library;
mod lyrics;
mod markdown;
mod mp4;
mod office;
mod pdf;
mod playlist;
mod png;
mod ppm;
mod tiff;
mod reader;
mod settings;
mod snapshot;
mod subtitle;
mod table;
mod tags;
mod transport;

use core::{ffi::CStr, slice};

#[cfg(not(test))]
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    loop {
        core::hint::spin_loop()
    }
}

// C owns the browser, the allocation and its lifetime. Never retain a borrow.
#[repr(C)]
pub struct Entry {
    name: *const u8,
    dir: u8,
}

#[repr(C)]
pub struct Slot {
    offset: u32,
    order: u16,
    pos: u16,
}

#[repr(C)]
pub struct Plan {
    count: u32,
    bytes: u32,
    first: u32,
}

fn reorder(slots: &mut [Slot], first: usize, mut seed: u32) {
    for (i, slot) in slots.iter_mut().enumerate() {
        slot.order = i as u16;
    }
    if seed != 0 {
        let mut current = first;
        for i in (1..slots.len()).rev() {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            let j = ((seed as u64 * (i + 1) as u64) >> 32) as usize;
            let tmp = slots[i].order;
            slots[i].order = slots[j].order;
            slots[j].order = tmp;
            if current == i {
                current = j;
            } else if current == j {
                current = i;
            }
        }
        slots[current].order = slots[0].order;
        slots[0].order = first as u16;
    }
    for i in 0..slots.len() {
        let index = slots[i].order as usize;
        slots[index].pos = i as u16;
    }
}

/// # Safety
/// slots points to count initialized, exclusively owned C slots.
#[no_mangle]
pub unsafe extern "C" fn mq_order(slots: *mut Slot, count: u32, first: u32, seed: u32) {
    if !slots.is_null() && first < count && count <= u16::MAX as u32 {
        reorder(
            slice::from_raw_parts_mut(slots, count as usize),
            first as usize,
            seed,
        );
    }
}

/// # Safety
/// name is a non-null NUL-terminated filename. Also used by the C browser.
#[no_mangle]
pub unsafe extern "C" fn music_list_format(name: *const u8) -> i32 {
    if name.is_null() {
        return -1;
    }
    let name = unsafe { CStr::from_ptr(name.cast()) }.to_bytes();
    let Some(dot) = name.iter().rposition(|&b| b == b'.') else {
        return -1;
    };
    let ext = &name[dot + 1..];
    if ext.eq_ignore_ascii_case(b"m3u") {
        0
    } else if ext.eq_ignore_ascii_case(b"m3u8") {
        1
    } else if ext.eq_ignore_ascii_case(b"cue") {
        2
    } else if ext.eq_ignore_ascii_case(b"wpl") {
        3
    } else if ext.eq_ignore_ascii_case(b"asx") {
        4
    } else if ext.eq_ignore_ascii_case(b"pls") {
        5
    } else {
        -1
    }
}

fn skip(e: &Entry) -> bool {
    e.dir != 0 || unsafe { music_list_format(e.name) >= 0 || reader::music_view_kind(e.name) != 0 }
}

/// # Safety
/// entries and dir are stable for the call. All non-null strings are NUL terminated.
/// plan is writable. A null storage measures only. Otherwise storage is a disjoint,
/// aligned, zeroed allocation of capacity bytes. No Rust allocations or callbacks.
#[no_mangle]
pub unsafe extern "C" fn mq_build(
    entries: *const Entry,
    n: u32,
    selected: u32,
    dir: *const u8,
    plan: *mut Plan,
    storage: *mut u8,
    capacity: u32,
    seed: u32,
) -> i32 {
    if entries.is_null()
        || dir.is_null()
        || plan.is_null()
        || selected >= n
        || n as usize > isize::MAX as usize / size_of::<Entry>()
    {
        return 0;
    }
    let entries = slice::from_raw_parts(entries, n as usize);
    // DPG is a single, explicit selection. Never auto-play movies between songs.
    let skip = |e: &Entry| {
        if cfg!(feature = "ntr") && n == 1 && e.dir == 0 && !e.name.is_null()
            && CStr::from_ptr(e.name.cast()).to_bytes().rsplit(|&c| c == b'.').next()
                .is_some_and(|ext| ext.eq_ignore_ascii_case(b"dpg")) {
            return false;
        }
        skip(e)
    };
    if skip(&entries[selected as usize]) {
        return 0;
    }
    let prefix = CStr::from_ptr(dir.cast()).to_bytes_with_nul();
    if !prefix.ends_with(b"/\0") || prefix.len() > 512 {
        return 0;
    }
    let mut count = 0;
    let mut first = 0;
    let mut bytes = prefix.len();
    // Each name is at most 511 bytes incl. NUL. 65535 slots fit in isize on ARM9.
    for (i, e) in entries.iter().enumerate() {
        if skip(e) {
            continue;
        }
        if e.name.is_null() || count == u16::MAX as usize {
            return 0;
        }
        let name = CStr::from_ptr(e.name.cast()).to_bytes_with_nul();
        if name.len() < 2 || prefix.len() - 1 + name.len() > 512 {
            return 0;
        }
        if i == selected as usize {
            first = count;
        }
        bytes += size_of::<Slot>() + name.len();
        count += 1;
    }
    if !storage.is_null() {
        if (capacity as usize) < bytes {
            return 0;
        }
        let slots = slice::from_raw_parts_mut(storage.cast::<Slot>(), count);
        let start = count * size_of::<Slot>();
        let text = slice::from_raw_parts_mut(storage.add(start), bytes - start);
        text[..prefix.len()].copy_from_slice(prefix);
        let mut end = prefix.len();
        for (slot, e) in slots.iter_mut().zip(entries.iter().filter(|e| !skip(e))) {
            let name = CStr::from_ptr(e.name.cast()).to_bytes_with_nul();
            slot.offset = end as u32;
            text[end..end + name.len()].copy_from_slice(name);
            end += name.len();
        }
        reorder(slots, first, seed);
    }
    plan.write(Plan {
        count: count as u32,
        bytes: bytes as u32,
        first: first as u32,
    });
    1
}
