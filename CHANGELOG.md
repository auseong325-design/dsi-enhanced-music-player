# DS Music · DSi Music 0.54.0-alpha.2

**개발 중인 알파판입니다.** DS·DS Lite에서 실행할 수 있는 경량판을 추가했습니다. DSi에서는 이제 음악 제목을 두벌식으로 검색하고, 듣고 있는 순서에 이름을 붙여 저장할 수 있습니다.

[DS·DS Lite 사용법](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.2/docs/DSi-Music/DS.md) · [DSi 자판 17종](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.2/docs/DSi-Music/Keyboard.md) · [설치 안내](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.2/distribution/QuickStart.ko.md) · [English guide](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.2/README.en.md)

| 기기 / Device | 다운로드 / Download | 실행 파일 / Run |
|---|---|---|
| DS · DS Lite · DS 모드 | [DS Music 경량판 / NTR](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.2/DS-Music-0.54.0-alpha.2-NTR.zip) | `roms/ds_music.nds` |
| DSi 모드 | [DSi Music 본체 / SD](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.2/DSi-Music-0.54.0-alpha.2-SD.zip) | `roms/dsi_music.nds` |
| DSi 모드 + Windows x64 | [본체와 PC 앱 / SD + PC](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.2/DSi-Music-0.54.0-alpha.2.zip) | `SD/roms/dsi_music.nds` · `PC/DSi-Music.exe` |

## DS와 DS Lite

| MP3 · Aqua | 즐겨찾기 · Graphite | FLAC · Lime |
|:---:|:---:|:---:|
| ![MP3](https://raw.githubusercontent.com/auseong325-design/dsi-enhanced-music-player/v0.54.0-alpha.2/docs/DSi-Music/images/ds-aqua.png) | ![Favorites](https://raw.githubusercontent.com/auseong325-design/dsi-enhanced-music-player/v0.54.0-alpha.2/docs/DSi-Music/images/ds-graphite.png) | ![FLAC](https://raw.githubusercontent.com/auseong325-design/dsi-enhanced-music-player/v0.54.0-alpha.2/docs/DSi-Music/images/ds-lime.png) |

카드를 백업하고 **NTR** 압축 파일의 `ds_music.nds` 한 개와 음악을 복사해 주세요. 글꼴과 네 가지 색상이 들어 있습니다. 카드 파일에 접근할 수 있는 **DLDI 드라이버**를 홈브루 런처가 제공해야 합니다. 카트리지별 실기 호환성은 확인 중입니다.

- 방향키와 **A**로 음악을 고르거나 선택한 줄을 한 번 더 터치하세요. **START**로 일시정지, **L·R**로 곡 이동, 길게 눌러 탐색, **X·Y**로 음량을 조절합니다.
- **SELECT + X**로 즐겨찾기를 지정하고 **SELECT + Y**로 색상을 바꿉니다. 셔플, 반복, 이어 듣기와 덮개 동작 설정을 지원합니다.
- DS 모드의 4 MiB 메모리에 맞춰 음악 재생에 집중했습니다. Wi-Fi, USB, 뷰어와 터치 자판은 DSi판에서 사용할 수 있습니다. 두 실행 파일은 같은 카드에서 각자의 설정과 이어 듣기 위치를 기억합니다.
- DS판은 한 폴더에 최대 4,096개까지 표시합니다. 수천 곡을 한곳에 넣으면 목록을 읽는 동안 조작이 늦어질 수 있습니다. 앨범 단위로 나눠 두는 것을 권합니다.

## DSi와 Windows

| 한글 검색 · Folder Sky | 영문 검색 · Soda Beach | 목록 저장 · Berry Charm |
|:---:|:---:|:---:|
| ![한글](https://raw.githubusercontent.com/auseong325-design/dsi-enhanced-music-player/v0.54.0-alpha.2/docs/DSi-Music/images/keys-folder.png) | ![English](https://raw.githubusercontent.com/auseong325-design/dsi-enhanced-music-player/v0.54.0-alpha.2/docs/DSi-Music/images/keys-soda.png) | ![Save](https://raw.githubusercontent.com/auseong325-design/dsi-enhanced-music-player/v0.54.0-alpha.2/docs/DSi-Music/images/keys-berry.png) |

- **X → 음악 보관함 → 전체 다시 찾기**로 곡을 등록하세요. **Y**를 누르고 ‘여름’이나 ‘ㅇㄹ’을 입력하면 위에 최대 네 곡이 표시됩니다. **START**로 전체 결과를 엽니다. 17개 테마마다 키 모양과 작은 표시등을 다르게 그렸습니다.
- 긴 파일명이 많은 폴더를 정렬하는 중에도 오디오 버퍼를 채웁니다. DSi에서 큰 폴더의 표지를 찾느라 첫 입력을 놓치던 문제도 수정했습니다. 큰 폴더 뒤쪽의 별도 표지는 기본 그림으로 보일 수 있습니다.
- 재생 중인 곡을 대기열에서 선택하면 제목과 재생 표시가 뚜렷하게 보입니다. 두 줄에 들어가는 긴 제목은 단어 사이에서 줄을 바꿉니다.
- PC 소리를 DSi로 받을 때 시작 직후 음정이 올라가던 문제를 줄였습니다. 전송 시작이나 재개가 늦어지면 앞부분이 최대 약 30 ms 짧아질 수 있습니다.
- **대기열 → X → M3U8 저장**에서 이름을 정하세요. 빈칸으로 두면 번호를 붙이고 같은 이름의 기존 파일은 보존합니다. **음악 보관함 → 저장한 목록**에서 다시 엽니다. 문서와 전자책은 읽기 전용입니다.
- DSi 모드로 실행하세요. TWiLight Menu++ 등은 시험 지원입니다. 파일 목록에서 **X → Y → A**는 Wi-Fi, DSpico가 감지된 경우 **X → Y → Y**는 USB 오디오입니다. USB는 방향 선택과 **A** 확인 후 안내가 뜰 때 데이터 케이블을 연결합니다. 종료는 **B**로 하고 해제 안내를 확인하세요. `RPI-RP2`는 펌웨어용 부트로더입니다.
- Windows 앱은 **Ctrl+L**로 두 화면과 넓은 보관함 사이를 전환합니다. 재생 위치와 음량은 클릭하거나 끌어 조절하세요. **F6**에서 테마를 고르면 바로 적용됩니다. 배율은 자동 또는 75~150%입니다.

업데이트 전에 카드를 백업하세요. 기존 설정, 보관함, Wi-Fi 등록 정보와 직접 수정한 테마를 보존하세요. DSi 0.54.0-alpha.1에서 올릴 때는 `dsi_music.nds`를 교체하면 새 자판을 사용할 수 있습니다. 0.53 사용자는 새 테마 세 폴더(`folder`, `soda`, `orbit`)와 Windows 앱도 함께 갱신하세요. 펌웨어 변경은 필요 없습니다.

**확인 범위**　PC와 melonDS로 시험했습니다. 위 그림은 테스트 음악으로 캡처한 에뮬레이터 화면입니다. 실제 기기에서의 장시간 재생, 카트리지와 런처별 동작, USB 인식과 청음, Wi-Fi 연결과 터치 깜빡임은 추가 확인이 필요합니다. PC 부하가 높으면 수천 곡을 불러오는 데 몇 초 더 걸릴 수 있습니다. 실시간 USB 입력은 탐색할 수 없습니다.

## English

**Public alpha.** Back up your card before installing. Choose the package for the mode your launcher uses. The DS and DSi players can share a card and keep independent settings and playback positions. DS Music lists up to 4,096 entries per folder. A large folder may take several seconds to open. Split collections into albums for faster browsing. No firmware update is needed.

- **DS / DS Lite** — Copy `roms/ds_music.nds` from the NTR package and add your MP3 and FLAC files. Use a launcher with working DLDI storage support. At the root open **설정** and press **A** on **언어** for English. The lightweight player includes touch and button controls, seeking, favorites, shuffle, repeat, resume, lid settings and four built-in colors. Wi-Fi, USB, media viewers and the keyboard are exclusive to the DSi edition.
- **DSi keyboard** — Open **X → Library → Rescan all**, press **Y**, then type in English or Korean. The top screen shows up to four matches. Press **START** for all results. Use **Queue → X → Save M3U8** to name a playlist or leave it blank for a number. Reopen it under **Library → Playlists**. All 17 skins include a matching keyboard.
- The player keeps refilling audio while it sorts long filenames. DSi checks folder artwork in a single, limited pass so it can respond to the first button press. A cover stored late in a very large directory may show a placeholder.
- The current track stays legible when selected in the queue. Titles keep words together when they fit on two lines.
- Delayed PC-to-DSi audio starts now use a bounded buffer to avoid a pitch rise. A late start or resume can trim up to about 30 ms from the beginning.
- **DSi connections** — Run in TWL mode. TWiLight Menu++ support is experimental. In Files press **X → Y → A** for Wi-Fi or **X → Y → Y** for USB audio on a detected DSpico. Choose the direction and press **A** before attaching the data cable when prompted. Exit with **B** before disconnecting. Do not install the player on the `RPI-RP2` bootloader.
- **Windows** — Press **Ctrl+L** to switch layouts. Click or drag to seek and change volume. Choose a theme in **F6** to apply it immediately. Use automatic or 75–150% zoom. Live USB audio cannot be scrubbed. Importing a large library can take a few extra seconds under heavy load.

Tested on the host and under melonDS with synthetic music. Physical cartridge compatibility, sustained playback, USB enumeration, audio, Wi-Fi and touch stability need hardware testing. Please include the console, launcher, version, steps and on-screen message when reporting a problem.

[Source.zip](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.2/Source.zip) · [SHA256SUMS.txt](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.2/SHA256SUMS.txt) · [오프라인 테마 갤러리 / Offline gallery](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.2/Theme-Gallery.html) · [Credits](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.2/distribution/CREDITS.md) · [RPSL 1.0](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.2/LICENSE)

Xvid·DivX는 PC에서 변환해 주세요. 선택 기능인 PC 변환에는 Python 3.12 x64와 `PC/Install-Converter.cmd` 설치가 필요합니다. Only optional PC conversion needs Python 3.12 x64 and a one-time online run of `PC/Install-Converter.cmd`. Convert Xvid or DivX on the PC first.

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
