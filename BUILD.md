# DSi Music 빌드와 검증 · Building and testing

[한국어](README.md) · [English](README.en.md) · [구성 요소와 고지 / Credits](distribution/CREDITS.md)

이미 빌드한 파일은 [릴리스](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev)에 있습니다. 사용자는 개발 도구를 설치하지 않아도 됩니다. 이 문서는 플레이어와 Windows 앱을 직접 만들 때 사용하세요.

The [release](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev) contains ready-to-run files. These steps are for building from source. Use a clean checkout in a short path without spaces, such as `C:\src\dsimusic`. Run PowerShell commands from its root.

## 구성 · Components

```mermaid
flowchart LR
  R["Rust · queue, state, readers"] --> A["ARM9 · C, assembly and Rust"]
  C["Audio and video decoders"] --> A
  A --> S["ARM7 · SPU"]
  A --> N["dsi_music.nds"]
  T["Fourteen theme packs"] --> SD["SD package"]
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

Windows uses `wsl.exe -d Ubuntu`. On Linux, run the same handheld commands with `python3`. `build` runs host tests and ROM checks. `stage` creates the card-only ZIP. `reproduce` uses a Git checkout and compares the ROM, 28 theme files and two manifests against a rebuild from HEAD. Optional stress fixtures come from `player/tools/make_listening_tests.sh` and `player/tools/make_perf_tests.sh`.

## 2. Windows x64

본체 빌드를 먼저 마치세요. Windows 앱은 본체와 같은 테마와 효과음을 사용합니다. Windows용 Python 3.12.10, .NET SDK 10.0.404에서 다음 명령을 검증했습니다.

Build the handheld first. Use Windows x64, Python 3.12.10 and .NET SDK 10.0.404. The app embeds its conversion engine and can run without a separately installed Python or .NET runtime.

```powershell
python -m venv .local/media-tools
$py = (Resolve-Path .local/media-tools/Scripts/python.exe).Path
& $py -m pip install -r scripts/requirements-media.txt
& ./scripts/build_media_tool.ps1 -Python $py
python -X utf8 scripts/workspace.py test-desktop
python -X utf8 scripts/workspace.py desktop
& $py -X utf8 scripts/test_media_tool.py --desktop artifacts/music/PC/DSi-Music.exe
python -X utf8 scripts/workspace.py stage-desktop
python -X utf8 scripts/workspace.py reproduce-desktop
```

`reproduce-desktop` compares the .NET application with the **same existing converter binary**. Repackaging Python and FFmpeg can change its bytes. `stage-desktop` writes the combined ZIP, preserving the separate `PC/` and `SD/` folders. The license manifest is checked during packaging.

## 3. 회귀 시험 · Regression tests

가상 SD와 가상 슬롯을 사용합니다. 예제 15개도 시험하려면 릴리스의 `DSi-Music-0.53.0-dev-Samples.zip`과 같은 이름의 `.zip.sha256` 파일을 `artifacts/music/`에 내려받으세요. 개인 SD 카드나 본체 시스템 파일은 필요 없습니다.

The emulator harness builds the [pinned melonDS core](scripts/melonds_core.sh) and uses temporary SD and Slot-1 fixtures. Download the Samples ZIP and its `.zip.sha256` sidecar to `artifacts/music/` to include the 15 optional samples. `test-wifi` uses Windows .NET through WSL interop and a disposable loopback endpoint. Capture USB test audio before the desktop monitor tests.

```powershell
python -X utf8 scripts/workspace.py emulate
python -X utf8 scripts/workspace.py emulate-video
python -X utf8 scripts/workspace.py emulate-media
python -X utf8 scripts/workspace.py emulate-formats
python -X utf8 scripts/workspace.py emulate-usb
python -X utf8 scripts/workspace.py emulate-wifi
python -X utf8 scripts/workspace.py test-wifi
python -X utf8 scripts/workspace.py test-desktop
python -X utf8 scripts/workspace.py gallery
python -X utf8 scripts/test_workspace.py -v
pwsh -NoProfile -File scripts/test_deploy.ps1
python -X utf8 scripts/workspace.py check
```

The offline gallery uses the captures from `emulate` and `test-desktop`. For optional font regeneration, see [the font sources](player/fonts/README.md). The sample PDF and DSPG can be rebuilt with `scripts/sample_book.py`, ReportLab 5.1.3 and the pinned Galmuri archive. Pass the release Samples ZIP to `--base` to preserve the other examples.

실기 확인은 [간편 안내의 점검표](distribution/QuickStart.ko.md)를 따릅니다. 에뮬레이터에서는 실제 무선 접속, 카트리지의 USB 오디오, 배터리 사용 시간이나 실기 음질을 입증할 수 없습니다.

For hardware checks see the [quick start](distribution/QuickStart.en.md). Actual wireless association, USB enumeration, audio quality and battery life need physical devices. Review the [component notices](distribution/CREDITS.md) before redistributing any build.
