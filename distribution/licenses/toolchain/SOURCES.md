# Toolchain and runtime notices for `dsi_music.nds` (0.53.0-dev)

This folder contains the unmodified license texts of the toolchain libraries,
start-up code and Rust crates that are linked into the DSi ROM
`dsi_music.nds`, version 0.53.0-dev. Each file is a verbatim copy of the
upstream text; the only change is the file name.

Scope: BlocksDS runtime (libnds, libteak, crt0), the C library (picolibc),
the GCC support library (libgcc), and the Rust components (`core`,
`compiler_builtins`, `miniz_oxide`, `adler2`). Notices for the audio, image
and video codecs, Wi-Fi/USB components, fonts and the PC application are
provided separately.

## How the list was determined

The list comes from the linker map files of the 0.53.0-dev ARM9 and ARM7
binaries (archives and objects actually pulled into the link), the project
Makefiles, and `player/rust/queue/Cargo.lock`.

| Binary | Toolchain objects linked |
|---|---|
| ARM9 | BlocksDS `ds_arm9_crt0.o`, `libnds9.a` (including its FatFs objects), picolibc `libc.a`, GCC `libgcc.a`, `crtend.o`, `crtn.o`, Rust static library (`core`, `compiler_builtins`, `miniz_oxide`, `adler2`) |
| ARM7 | BlocksDS `ds_arm7_crt0.o`, `libnds7.a`, picolibc `libc.a`, GCC `libgcc.a`, `crtend.o`, `crtn.o` |
| Teak DSP (embedded in the ARM9 binary as a TLF image) | BlocksDS `libteak.a` |

## Files

### BlocksDS v1.23.0

Project: https://github.com/blocksds/sdk (also https://codeberg.org/blocksds/sdk).
Files copied from the installed BlocksDS v1.23.0 SDK.

| File | Covers | Upstream location in the SDK |
|---|---|---|
| `blocksds-libnds-LICENSE.txt` | libnds (`libnds9.a`, `libnds7.a`), zlib license. Copyright the libnds authors listed in the file (Michael Noland, Jason Rogers, Dave Murphy, Michael Chisholm, Relminator, fincs, Gericom, Adrian "asie" Siekierka, Antonio Niño Díaz, Epicpkmn11, profi200). | `libs/libnds/licenses/LICENSE` |
| `blocksds-libnds-FatFs-LICENSE.txt` | FatFs by ChaN, bundled in libnds (BSD-style, 1-clause) | `libs/libnds/licenses/LICENSE.FatFs` |
| `blocksds-crts-COPYING-zlib.txt` | BlocksDS start-up code (`ds_arm9_crt0.o`, `ds_arm7_crt0.o`), zlib license, Copyright (c) 2023 Antonio Niño Díaz | `sys/crts/COPYING.zlib` |
| `blocksds-crts-COPYING-MPL-2.0.txt` | BlocksDS linker scripts and specs used for the link (`SPDX-License-Identifier: MPL-2.0 AND FSFAP`) | `sys/crts/COPYING.mpl2` |
| `blocksds-libteak-Zlib.txt` | libteak (Teak DSP runtime), zlib license | `libs/libteak/licenses/Zlib.txt` |
| `blocksds-libteak-CC0-1.0.txt` | libteak parts dedicated under CC0 1.0 | `libs/libteak/licenses/cc0-1.0.txt` |

### picolibc (C library)

Version: picolibc 1.8.12, Wonderful Toolchain build
`1.8.12.r26255.40c274b4a` (package license field: BSD-3-Clause).
The installed package does not ship license files, so the text was taken
from the matching source commit.

| File | Source |
|---|---|
| `picolibc-COPYING-picolibc.txt` | https://codeberg.org/WonderfulToolchain/wf-picolibc/src/commit/40c274b4abf5d4df864f9e6083964b57b0276f5b/COPYING.picolibc |

Upstream project: https://github.com/picolibc/picolibc (Keith Packard and
contributors; includes code from Newlib and others as listed in the file).

### GCC runtime support (`libgcc.a`, `crtend.o`, `crtn.o`)

Version: GCC 16.2.0, Wonderful Toolchain build `16.2.0.r229124.be93d9d35bf`
(package license field: GPL-3.0-or-later). These objects are distributed
under the GPL version 3 with the GCC Runtime Library Exception 3.1.
The installed package does not ship license files; the texts below come
from the GCC 16.2.0 release tag.

| File | Source |
|---|---|
| `gcc-libgcc-COPYING3.txt` | https://github.com/gcc-mirror/gcc/blob/releases/gcc-16.2.0/COPYING3 |
| `gcc-libgcc-COPYING-RUNTIME.txt` | https://github.com/gcc-mirror/gcc/blob/releases/gcc-16.2.0/COPYING.RUNTIME |

Project: https://gcc.gnu.org (Free Software Foundation, Inc.).

### Rust `core` (built from source with `-Z build-std=core`)

Toolchain: `nightly-2026-12-04`, rustc 1.102.0-nightly
(commit 5989b83b125120725b75332ca63d15fe93c912dd).
`library/core/Cargo.toml` declares `MIT OR Apache-2.0`. The `rust-src`
component does not contain the top-level license files, so they were taken
from the same commit.

| File | Source |
|---|---|
| `rust-core-COPYRIGHT.txt` | https://github.com/rust-lang/rust/blob/5989b83b125120725b75332ca63d15fe93c912dd/COPYRIGHT |
| `rust-core-LICENSE-APACHE.txt` | https://github.com/rust-lang/rust/blob/5989b83b125120725b75332ca63d15fe93c912dd/LICENSE-APACHE |
| `rust-core-LICENSE-MIT.txt` | https://github.com/rust-lang/rust/blob/5989b83b125120725b75332ca63d15fe93c912dd/LICENSE-MIT |

Copyright the Rust Project Developers.

### Rust `compiler_builtins` 0.1.160

Same toolchain and commit as `core`; copied from the installed `rust-src`
component. Declared license:
`MIT AND Apache-2.0 WITH LLVM-exception AND (MIT OR Apache-2.0)`
(includes code derived from LLVM compiler-rt and from musl libm).

| File | Source |
|---|---|
| `rust-compiler-builtins-LICENSE.txt` | https://github.com/rust-lang/rust/blob/5989b83b125120725b75332ca63d15fe93c912dd/library/compiler-builtins/LICENSE.txt |
| `rust-compiler-builtins-libm-LICENSE.txt` | https://github.com/rust-lang/rust/blob/5989b83b125120725b75332ca63d15fe93c912dd/library/compiler-builtins/libm/LICENSE.txt |

### miniz_oxide 0.9.1

crates.io package `miniz_oxide` 0.9.1 (checksum
`b63fbc4a50860e98e7b2aa7804ded1db5cbc3aff9193adaff57a6931bf7c4b4c`),
license `MIT OR Zlib OR Apache-2.0`, authors as listed in its `Cargo.toml`
(Frommi, oyvindln, Rich Geldreich). Files copied from the published crate.
Repository: https://github.com/Frommi/miniz_oxide

| File | Crate file |
|---|---|
| `miniz_oxide-0.9.1-LICENSE.txt` | `LICENSE` |
| `miniz_oxide-0.9.1-LICENSE-MIT.txt` | `LICENSE-MIT.md` |
| `miniz_oxide-0.9.1-LICENSE-ZLIB.txt` | `LICENSE-ZLIB.md` |
| `miniz_oxide-0.9.1-LICENSE-APACHE.txt` | `LICENSE-APACHE.md` |

Crate page: https://crates.io/crates/miniz_oxide/0.9.1

### adler2 2.0.1

crates.io package `adler2` 2.0.1 (checksum
`320119579fcad9c21884f5c4861d16174d0e06250625266f50fe6898340abefa`),
license `0BSD OR MIT OR Apache-2.0`, authors as listed in its `Cargo.toml`
(Jonas Schievink, oyvindln). Required by miniz_oxide. Files copied from
the published crate. Repository: https://github.com/oyvindln/adler2

| File | Crate file |
|---|---|
| `adler2-2.0.1-LICENSE-0BSD.txt` | `LICENSE-0BSD` |
| `adler2-2.0.1-LICENSE-MIT.txt` | `LICENSE-MIT` |
| `adler2-2.0.1-LICENSE-APACHE.txt` | `LICENSE-APACHE` |

Crate page: https://crates.io/crates/adler2/2.0.1

## Notes

- Where a component offers a choice of licenses (Rust `core`,
  miniz_oxide, adler2), all offered texts are included.
- The GCC license texts are from the 16.2.0 release tag; the exact
  snapshot commit used by the toolchain build could not be fetched from the
  public mirror. These two files have not changed in GCC for many releases.
