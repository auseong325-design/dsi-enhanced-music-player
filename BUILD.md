# DSi Fliptune 빌드와 검증 · Building and testing

[한국어](README.ko.md) · [English](README.md) · [구성 요소와 고지 / Credits](distribution/CREDITS.md)

이미 빌드한 파일은 [릴리스](https://github.com/auseong325-design/fliptune/releases/tag/v1.0.0)에 있습니다. 사용자는 개발 도구를 설치하지 않아도 됩니다. 이 문서는 플레이어와 Windows 앱을 직접 만들 때 사용하세요.

The [release](https://github.com/auseong325-design/fliptune/releases/tag/v1.0.0) contains ready-to-run files. These steps are for building from source. Use a clean checkout in a short path without spaces, such as `C:\src\dsimusic`. Run PowerShell commands from its root.

## 구성 · Components

```mermaid
flowchart LR
  R["Rust · queue, state, readers"] --> A["DSi ARM9 · C, assembly and Rust"]
  R -->|"Queue"| D["DS ARM9 · music, DPG and 22 skins"]
  D --> DS["ds_music.nds · NTR + DLDI"]
  C["Audio and video decoders"] --> A
  A --> S["ARM7 · SPU"]
  A --> N["dsi_music.nds"]
  T["Twenty-two theme packs"] --> SD["SD package"]
  N --> SD
  T --> P["DSi-Music.exe"]
  E["Python conversion engine"] --> P
  P <-->|"Local Wi-Fi"| A
  A <-->|"DSpico USB audio"| P
```

- `player/` contains the TWL program, codecs, theme generators, checked-in bitmaps and test harnesses. `player/rust/queue/` builds a static library for ARMv5TE. `player/experiments/usb/` and `player/experiments/wifi/` contribute to the standard build.
- `tools/desktop/` is the Windows application. It uses the transport code in `tools/wifi/` and `tools/usb-audio/`. `scripts/prepare_media.py` and `scripts/prepare_documents.py` run in a separate converter.
- `artifacts/music/` is the output directory. The build, test and ZIP commands below do not install to a physical card. Keep the output folder out of Git.

## 1. 본체 · Handheld

검증 환경은 Windows x64와 WSL의 `Ubuntu` 배포판입니다. WSL에서 [Wonderful](https://wonderful.asie.pl/wiki/doku.php?id=getting_started)을 `/opt/wonderful`에 설치하고 rustup을 준비한 뒤 아래를 실행하세요.

Use Ubuntu in WSL, with Git, curl, bzip2, make, GCC/G++, CMake, FFmpeg/ffprobe, Python 3, NumPy and Pillow. The test environment used Ubuntu 26.04, FFmpeg 8.0.1, NumPy 2.5.3 and Pillow 12.3.0. For ARM user-mode tests, put `qemu-arm` on PATH or export `QEMU` with its full path. The logs mark optional skipped tests.

```bash
# WSL, in the checkout
bash scripts/setup_toolchain.sh
rustup toolchain install nightly-2026-12-04 --component rust-src --component clippy
```

Compare the installed packages with [the recorded toolchain](tools/toolchain-packages.lock.txt) for byte comparisons. The setup script requests the repository versions. The tested BlocksDS package is 1.23.0-1. The first build fetches Rust dependencies and verifies [Mbed TLS 3.6.8](scripts/wifi_tls.sh) against a pinned SHA-256 digest.

```powershell
python -X utf8 scripts/workspace.py check
python -X utf8 scripts/workspace.py build
python -X utf8 scripts/workspace.py stage
python -X utf8 scripts/workspace.py reproduce
```

Windows uses `wsl.exe -d Ubuntu`. On Linux, run the same handheld commands with `python3`. `build` runs host tests and ROM checks. `stage` creates the card-only ZIP. `reproduce` uses a Git checkout and compares the ROM, 44 theme files and two manifests against a rebuild from HEAD. Optional stress fixtures come from `player/tools/make_listening_tests.sh` and `player/tools/make_perf_tests.sh`.

### DS / DS Lite · DS Fliptune

DS판은 `player/ntr/`에서 별도로 빌드합니다. 위의 도구를 설치한 뒤 WSL에서 아래를 실행하세요. `bash scripts/build_ds.sh`는 일반 DSi판이나 Windows 앱을 다시 빌드하지 않습니다. 생성물은 `artifacts/music/ds/ds_music.nds`와 `ds_music.sha256`입니다. [사용법](docs/DSi-Music/DS.md)에서 설치와 조작법을 확인하세요.

Build the NTR target with GNU Make 4.3 or later in WSL. Prepare the Rust dependencies once before the offline build. The DS player shares its queue and some codec sources with the DSi player. It has separate ARM7 and ARM9 targets, mixer tables, linker maps and card settings.

```bash
cargo +nightly-2026-12-04 fetch --locked --manifest-path player/rust/queue/Cargo.toml
cargo +nightly-2026-12-04 build -Z build-std=core --locked --release --target armv5te-none-eabi --manifest-path player/rust/queue/Cargo.toml --target-dir player/ntr/build/rust
bash scripts/build_ds.sh
bash scripts/test_ds.sh host
python3 -X utf8 scripts/workspace.py stage-ds
```

`stage-ds` creates `artifacts/music/DS-Music-1.0.0-NTR.zip` with the ROM, quick start, illustrated guide and third-party notices. You can run it without the DSi or desktop build. Run `python3 -X utf8 scripts/workspace.py check` to verify the current outputs. No cartridge driver is distributed. The launcher supplies one at boot.

The build checks the DS-only unit code, header CRC, six banner titles, memory layout, embedded notices and link map. The host run compares complete and partial screen rendering, with an optional ARMv5TE comparison using QEMU. For the native DS emulator suite, point `MELONDS_SOURCE` at a local Git checkout containing melonDS commit `068ef39083b4983819ee4ee25c748ff4be59f049`. The test uses generated audio and a temporary DLDI card.

```bash
export MELONDS_SOURCE=/path/to/melonDS
bash scripts/test_ds.sh emulator
```

To regenerate the launcher art and filter tables, run `python3 player/tools/make_icon.py` (both launcher tiles), `python3 player/tools/brand/make_opening.py` (the opening picture) and `python3 player/ntr/tools/gen_src_tables_ntr.py` from the checkout root. Rebuild the NTR ROM after changing an input.

## 2. Windows x64

본체 빌드를 먼저 마치세요. Windows 앱은 본체와 같은 테마와 효과음을 사용합니다. Windows용 Python 3.12.10, .NET SDK 10.0.404에서 다음 명령을 검증했습니다.

Build the handheld first. Use Windows x64, Python 3.12.10 and .NET SDK 10.0.404. The application is self-contained. Only F4 conversion needs a separate Python environment.
변환을 시험할 때만 Python 3.12 x64와 인터넷이 필요합니다. 설치 스크립트는 PC 폴더 안에 가상 환경을 만듭니다.

```powershell
python -X utf8 scripts/workspace.py desktop
& ./artifacts/music/PC/Install-Converter.cmd --quiet
python -X utf8 scripts/workspace.py test-desktop
python -X utf8 scripts/workspace.py stage-desktop
python -X utf8 scripts/workspace.py reproduce-desktop
```

Both reproduce commands require Git HEAD. If using Source.zip, initialize and commit the extracted tree first. The ZIP includes the converter scripts. It excludes locally installed Python packages and multimedia binaries.

## 3. 회귀 시험 · Regression tests

H.264 Baseline at 320×240 and 12 fps exceeded the 180 ms p95 frame age budget on the SD camera fixture (278 ms maximum). The 320×240 test at 10 fps passed. The regular camera profile uses 256×192 at 12 fps. To repeat the original stress probe in WSL, run `MUSIC_CAMERA_STRESS=1 bash scripts/test_melonds.sh video`. The timing limit is unchanged.

가상 SD와 가상 슬롯을 사용합니다. 실제 카드나 본체 시스템 파일은 필요 없습니다.

The emulator harness builds the [pinned melonDS core](scripts/melonds_core.sh) and uses temporary SD and Slot-1 fixtures. `test-wifi` uses Windows .NET through WSL interop and a disposable loopback endpoint. Capture USB test audio before the desktop monitor tests.

```powershell
python -X utf8 scripts/workspace.py emulate
python -X utf8 scripts/workspace.py emulate-video
python -X utf8 scripts/workspace.py emulate-media
python -X utf8 scripts/workspace.py emulate-formats
python -X utf8 scripts/workspace.py emulate-drawer
python -X utf8 scripts/workspace.py emulate-usb
python -X utf8 scripts/workspace.py emulate-wifi
python -X utf8 scripts/workspace.py test-wifi
python -X utf8 scripts/workspace.py test-desktop
python -X utf8 scripts/workspace.py gallery
python -X utf8 scripts/test_workspace.py -v
pwsh -NoProfile -File scripts/test_deploy.ps1
python -X utf8 scripts/workspace.py check
```

The offline gallery uses the captures from `emulate` and `test-desktop`. For optional font regeneration, see [the font sources](player/fonts/README.md).

실기 확인은 [간편 안내의 점검표](distribution/QuickStart.ko.md)를 따릅니다. 에뮬레이터에서는 실제 무선 접속, 카트리지의 USB 오디오, 배터리 사용 시간이나 실기 음질을 입증할 수 없습니다.

For hardware checks see the [quick start](distribution/QuickStart.en.md). Actual wireless association, USB enumeration, audio quality and battery life need physical devices. Review the [component notices](distribution/CREDITS.md) before redistributing any build.
