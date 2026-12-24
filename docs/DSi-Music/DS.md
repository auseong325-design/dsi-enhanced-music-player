# DS Fliptune · DS / DS Lite · 1.0.0

[홈](../../README.ko.md) · [음악 형식](Formats.md#한국어) · [서랍](Drawer.md) · [English](#getting-started-on-a-ds-or-ds-lite)

## 내 기기에서 시작하기

**DS·DS Lite용입니다.** 음악 파일을 폴더에 넣고 아래 화면에서 곡을 선택하면 위 화면에 제목, 가수, 앨범, 재생 시간과 좌우 레벨이 표시됩니다. DS 모드의 4 MiB 메모리를 재생에 우선 배정합니다. 곡 정보에는 비트레이트나 원본 비트 깊이가 나옵니다. 한국어와 영어를 지원합니다.

1. 카드를 백업한 뒤 **DS-Music-1.0.0-NTR.zip**을 풉니다. 압축 안의 `roms/ds_music.nds`를 카드의 실행 가능한 위치에 복사하세요. 본체 파일 하나에 글꼴과 테마 네 가지가 들어 있습니다. 18개를 더 쓰려면 ZIP의 `_dsmusic/skins/`만 카드 최상위의 같은 경로로 복사하세요. 기존 설정과 즐겨찾기는 보존하세요.
2. 카드의 `Music` 같은 폴더에 직접 준비한 음악 파일을 넣으세요. DSi판이 여는 형식 가운데 PSF와 MT2를 뺀 나머지를 재생합니다. 자세한 목록은 ZIP의 Formats.md에 있습니다. 홈브루를 실행할 때 카드 저장 장치에 접근할 수 있도록 **DLDI** 드라이버를 적용하는 런처가 필요합니다. 카트리지 펌웨어는 바꾸지 않습니다.
3. 런처에서 **DS Fliptune**을 선택하세요. 처음에는 카드 최상위의 **즐겨찾기**, **설정**, **서랍**, 폴더와 음악 파일이 보입니다. 음악이 있는 폴더로 들어가 **A**로 한 곡을 열면 현재 폴더의 곡들이 재생 목록이 됩니다.

DS Fliptune은 표준 DLDI 방식으로 카드에 접근합니다. 드라이버를 넣을 공간은 32 KiB입니다. 이전 버전의 시험용 ROM 복사본에 서로 다른 드라이버 42개를 적용하고 패치 위치와 주소를 확인했습니다. 개별 카트리지에서 부팅·재생이 되는지는 실기 확인이 필요합니다. 카드 읽기 오류가 뜨면 런처의 홈브루 파일 접근 지원을 먼저 확인하세요. 저장이 되지 않으면 카드의 쓰기 보호와 여유 공간을 확인하세요.

| Lagoon CD | Amp 98 | Luna XP |
|:---:|:---:|:---:|
| ![DS에서 MP3 재생](images/ds-lagoon.png) | ![Amp 98 재생](images/ds-amp.png) | ![Luna XP 재생](images/ds-luna.png) |

## 음악을 찾고 듣기

| 두벌식 검색 | 스펙트럼 | DPG 재생 |
|:---:|:---:|:---:|
| ![달빛 검색](images/ds-search.png) | ![16대역](images/ds-scope.png) | ![변환한 시험 영상](images/ds-movie.png) |

- 폴더나 즐겨찾기, 재생목록에서 **SELECT + ↑**를 누릅니다. 파일 이름에 ‘달빛’이 있다면 ‘ㄷㅂ’이나 ‘달빛’을 입력하세요. X로 한영 전환, Y로 지우기, L·R로 커서 이동을 합니다. 방향키로 고르고 A로 재생하거나 B로 닫습니다. 하위 폴더와 태그는 검색 범위에서 빠집니다.
- **SELECT + →**로 전체 스펙트럼을 엽니다. 설정의 시각화 항목으로 재생 화면에 작은 스펙트럼을 띄울 수도 있습니다.
- **AAC·Opus·Vorbis·WMA·APE·WavPack**, **MIDI**, **트래커**, **NSF·GBS·SPC·VGM** 같은 게임기 음원과 **SDAT·2SF·GSF**도 A로 엽니다. NSF·GBS·SDAT처럼 여러 곡이 든 파일은 담긴 곡이 차례로 목록이 되고 L·R로 넘깁니다. 메모리나 계산량이 모자란 파일은 이유를 화면에 알립니다.
- **디코더 파일**은 `ds_music.nds` 안에 들어 있습니다. ‘카드에 _dsmusic/codecs를 넣으세요’가 나오면 ZIP의 `_dsmusic/codecs/`를 카드 최상위의 같은 위치에 복사하세요. ROM을 바꿀 때는 이 폴더도 함께 바꾸세요. MP3·FLAC·WAV는 이 폴더 없이 재생됩니다.
- **DPG**는 파일을 따로 골라 A로 엽니다. 가로·세로가 짝수인 최대 256×192 MPEG-1 영상과 MP2 음성 또는 무음 조합을 사용하세요. PC에 Python 3과 FFmpeg·ffprobe가 있으면 ZIP을 푼 폴더에서 `python tools/to_dpg.py input.mp4 output.dpg`로 192×144, 초당 10장짜리 DPG3 파일을 만들 수 있습니다. 출력에는 새 이름을 지정하세요.

| 벽시계 | 레코드 | 별밤 |
|:---:|:---:|:---:|
| ![아날로그](images/ds-clock.png) | ![레코드](images/ds-vinyl.png) | ![별밤](images/ds-stars.png) |

**SELECT + ←**로 30초 후 켜질 화면 보호기를 고릅니다. 처음에는 꺼져 있습니다. **SELECT + START**로 바로 띄운 뒤 좌우로 바꿔 보세요. 터치하거나 다른 키를 누르면 돌아옵니다.

## 음악을 들으며 가사와 파일 보기

| MP3 내장 표지 | 가사 · SELECT | 한글 문서 |
|:---:|:---:|:---:|
| ![MP3 내장 JPEG](images/ds-art.png) | ![싱크 가사](images/ds-lyrics.png) | ![한글 문서](images/ds-letter.png) |

| 사진 | 같은 곡이 두 번 있는 목록 | 15분 취침 예약 |
|:---:|:---:|:---:|
| ![JPEG 사진](images/ds-photo.png) | ![M3U8 목록](images/ds-mix.png) | ![예약과 폴더 표지](images/ds-timer.png) |

- **WAV**는 정수와 부동소수점 PCM, A-law·μ-law, IMA·MS ADPCM을 읽습니다. 표시되는 비트 수는 원본 기준입니다.
- **재생목록**은 M3U·M3U8 파일을 A로 열어 곡을 고릅니다. 같은 카드의 상대 경로와 중복 곡을 지원합니다. ‘일부’는 예시처럼 지원하지 않는 경로가 섞이거나 한도에 닿으면 나타납니다. B로 돌아갑니다. 재부팅 후에는 해당 곡이 있는 폴더에서 이어 듣습니다.
- **가사**는 Radio.wav 옆에 Radio.lrc처럼 같은 이름으로 두세요. [00:12.30]첫 소절처럼 시각이 있는 줄을 읽습니다. SELECT를 짧게 눌러 열고 다시 누르거나 B로 닫습니다. 최대 64 KiB, 1,024줄입니다.
- **독서**는 TXT·MD를 A로 열고 방향키로 쪽을 넘깁니다. MD는 원문으로 표시합니다. **SELECT + X**로 책갈피를 지정하거나 해제하고 **SELECT + A**로 이동합니다. `_dsmusic/pocket.bin`에 경로 24개까지 마지막 쪽과 책갈피 하나씩을 기억합니다. 문서와 목록은 각각 최대 128 KiB이며 UTF-8, BOM이 있는 UTF-16, CP949를 읽습니다.
- **사진**은 A로 열고 B로 닫습니다. 일반 JPEG는 각 변 최대 2,048픽셀, 비압축 24·32비트 BMP는 각 변 최대 1,024픽셀입니다. 사진당 최대 8 MiB를 읽습니다. 프로그레시브 JPEG는 지원하지 않습니다. PNG·GIF는 256×192 정도가 좋습니다. GIF 애니메이션은 전체 65,536픽셀 이하에서 동작하며 작업 메모리 부족 시 정지 화면만 보이거나 열리지 않을 수 있습니다. 사진에서 **SELECT + START**로 현재 폴더의 사진을 5초마다 넘기거나 멈춥니다.
- **표지**는 음악 파일 속 JPEG를 먼저 읽고 없거나 읽지 못하면 같은 폴더의 cover.jpg를 찾습니다. 각 변 1,024픽셀 이하, 512 KiB 이내의 일반 JPEG를 권장합니다. 메모리나 재생 버퍼가 부족하면 표지를 건너뛰거나 늦게 표시합니다.
- **취침 예약**은 SELECT를 누른 채 ↓를 누를 때마다 15분 → 30분 → 60분 → 해제 순서로 바뀝니다. 본체가 깨어 있는 동안 시간을 세고, 시간이 되면 재생을 일시정지합니다. 전원은 켜져 있습니다. 재부팅하면 예약이 해제됩니다.

## 서랍

| 서랍 | 믹스테이프 | 탁상 |
|:---:|:---:|:---:|
| ![서랍 첫 화면](images/ds-drawer.png) | ![테이프의 A면](images/ds-drawer-tape.png) | ![달력과 할 일](images/ds-drawer-desk.png) |

음악을 들으며 메모를 쓰고 그림을 그립니다. 쓰는 동안 듣던 노래가 함께 기록되어, 나중에 꺼내 **A**를 누르면 그 노래가 다시 나옵니다. DSi판과 같은 카드 폴더 `Drawer/`를 쓰므로 두 기기에서 번갈아 볼 수 있습니다.

1. **SELECT + B**로 카드 최상위에 가서 **서랍**을 **A**로 엽니다.
2. **메모**, **그림**, **그림일기**, **믹스테이프**, **가사 맞추기**, **탁상** 가운데 고릅니다. 탁상에는 달력, 할 일, 타이머, 초시계, 계산기와 알람이 있습니다.
3. 재생 중인 노래에 붙인 스티커 메모는 재생 화면에 나타났다가 모서리로 접힙니다.
4. **꺼내 보기**에서 예전 것을 열고, 버린 것은 휴지통에서 되살립니다.

- 오른손잡이는 **R**, 왼손잡이는 **L**을 누른 채 방향키, A, X·Y로 음악을 조작합니다. 쓰는 손은 서랍의 **도구**에서 바꿉니다. 남는 어깨 버튼을 짧게 누르면 펜 없이 방향키로 글자를 고릅니다.
- 녹음, 카메라, QR 읽기, 이달의 노래, 장난감과 재생 화면 배경은 DSi판에만 있습니다. DSi에서 녹음한 소리와 찍은 사진, 플립북은 여기서도 보고 들을 수 있습니다.
- 메모리가 모자라면 이유를 알리고 열지 않습니다. GSF를 듣는 동안에는 스티커 메모, 그림과 일기를, Ogg Vorbis를 듣는 동안에는 일기를 열 수 없습니다. 다른 곡으로 바꾸면 열립니다. 에뮬레이터에서 Opus를 들으며 여는 데 1.5~2초 걸렸습니다.
- 알람은 플레이어가 켜져 있을 때만 울립니다.
- 쓰다가 전원이 꺼지면 다음에 이어서 할지 물어봅니다. 저장하는 순간에 꺼지면 이전 것이나 새것 중 하나가 남습니다.

## 조작

| 동작 | 본체 버튼 | 터치 |
|---|---|---|
| 항목 이동, 페이지 이동 | ↑ ↓, ← → | 항목 선택, 긴 목록은 오른쪽 스크롤 막대 |
| 선택 열기, 상위 폴더 | A, B | 선택한 줄 다시 누르기, 왼쪽 위 화살표 |
| 일시정지와 계속 재생 | START | 아래 가운데 재생 키 |
| 이전 곡, 다음 곡 | L, R | 재생 키 좌우의 ◀◀, ▶▶ |
| 앞뒤로 탐색 | L 또는 R 길게 | 이전·다음 키 길게 |
| 음량 | X 높이기, Y 낮추기 | 오른쪽 아래 스피커 −와 ＋ |
| 현재 곡 찾기, 카드 최상위 | SELECT + A, SELECT + B | — |
| 현재 곡 즐겨찾기 | SELECT + X | 오른쪽 위 별 |
| 셔플, 반복 | SELECT + L, SELECT + R | 위쪽 교차 화살표, 순환 화살표 |
| 테마 전환 | SELECT + Y | 설정에서 테마 선택 |

설정에서 언어, 이어 듣기, 덮개를 닫았을 때의 동작, 소리 출력과 화면 자동 끄기를 바꿀 수 있습니다. **시작 소리**를 끄면 켤 때 나오는 그림이 조용해집니다. 기본 출력은 소리를 약 32 kHz로 변환합니다. 음악 재생이 자주 끊기면 원본 속도 출력을 시험해 보세요. 변환 부하가 줄지만 고음이 다르게 들릴 수 있습니다.

| Tape Deck | 문서 책갈피 | English settings |
|:---:|:---:|:---:|
| ![Tape Deck](images/ds-tape.png) | ![책갈피](images/ds-mark.png) | ![Settings](images/ds-settings-en.png) |

### 설정과 저장 공간

- 카드의 `_dsmusic/settings.bin`에 설정과 이어 듣기 위치를, `_dsmusic/favorites.txt`에 즐겨찾기를 저장합니다. DS판은 설정을 두 곳에 번갈아 기록하므로 마지막 기록이 손상되면 이전 기록을 불러올 수 있습니다. 즐겨찾기를 복구할 때는 `favorites.new`와 `favorites.bak`도 확인합니다. 백업할 때는 폴더 전체를 복사하세요. 카드 쓰기 중에는 전원을 끄거나 카드를 빼지 마세요.
- 이어 듣기를 켜 두면 재생 중 약 30초마다 소리에 여유가 있을 때 위치를 기록합니다. 지금 위치부터 이어 들으려면 **START**로 일시정지하고 저장이 끝난 뒤 전원을 끄세요. 폴더와 파일 이름을 합친 전체 경로는 `fat:/`를 포함해 UTF-8 기준 511바이트까지 복원할 수 있습니다.
- 폴더당 최대 4,096항목과 즐겨찾기 최대 256개를 관리합니다. 긴 파일명과 남은 메모리에 따라 더 적게 표시될 수 있습니다. 목록을 읽는 동안 재생을 우선하므로 버튼과 터치가 잠시 대기합니다. ‘목록 읽는 중’이 끝난 뒤 조작하세요. 큰 음악 모음은 앨범별로 나누면 더 빨리 열립니다.
- Wi-Fi, DSpico USB와 PC 원격 제어는 DSi판에서 사용할 수 있습니다. 이 버전의 DS판은 DPG만 동영상으로 엽니다.

### 한 카드에 두 버전 설치하기

`roms/`에 `ds_music.nds`와 `dsi_music.nds`를 함께 넣고 DSi판의 `_dsimusic/` 폴더도 카드 최상위에 복사하세요. 두 버전에서 같은 `Music/`과 `Drawer/` 폴더를 열 수 있습니다. 즐겨찾기와 이어 듣기 위치는 각 버전에서 따로 기억합니다.

| 옮길 항목 | 새 카드에 복사할 경로 |
|---|---|
| DS 설정과 즐겨찾기 | `_dsmusic/` 전체 |
| DSi 설정과 보관함 | `_dsimusic/` 전체, `_dsimusic.cfg`와 있는 경우 `_dsimusic.cfg.bak` |
| 두 버전의 음악 | 원래 폴더와 파일 이름을 유지한 음악 폴더 |
| 두 버전의 메모와 그림 | `Drawer/` 전체 |

## Getting started on a DS or DS Lite

[Home](../../README.md) · [Music formats](Formats.md#english) · [Drawer](Drawer.md#drawer) · [Themes](Themes.en.md)

| Lagoon CD | Amp 98 | Tape Deck |
|:---:|:---:|:---:|
| ![DS Fliptune in Lagoon CD](images/en/ds-lagoon.png) | ![DS Fliptune in Amp 98](images/en/ds-classicamp.png) | ![DS Fliptune in Tape Deck](images/en/ds-tape.png) |

**For DS mode.** This small player uses the original DS memory budget. Open a music file from the lower screen. The upper screen shows the song, artist, album, playback time and stereo levels, with the bit rate or the original bit depth.

1. Back up your card. Extract **DS-Music-1.0.0-NTR.zip** and copy `roms/ds_music.nds` to a location your launcher can start. Four themes are built in. Merge the optional _dsmusic/skins directory into the same location at the card root for 18 more.
2. Place your music files in a folder such as `Music`. The player opens the formats of the DSi edition except PSF and MT2. Formats.md in the ZIP has the list. Use a homebrew launcher that supplies a working DLDI storage driver. This program does not modify firmware.
3. Launch **DS Fliptune**. At the card root, choose **설정** and press **A** on **언어** to switch to English. Open a folder and press **A** on a song to play the folder.

The player reserves 32 KiB for a standard DLDI driver. In an earlier build we applied 42 different drivers to disposable ROM copies and checked the patch boundaries and relocated addresses. Boot and playback still need testing on individual cartridges. If the card cannot be read, check your launcher's homebrew storage support. If settings do not persist, check for write protection and free space.

| Action | Buttons | Touch |
|---|---|---|
| Move, page | ↑ ↓, ← → | Select a row, tap the scrollbar on longer lists |
| Open, go up | A, B | Tap the selected row again, tap the top left arrow |
| Pause or resume | START | Play key |
| Previous, next, seek | L, R, hold either to seek | Skip keys on either side of play, hold to seek |
| Volume | X up, Y down | Speaker − and ＋ at bottom right |
| Locate the track, go to root | SELECT + A, SELECT + B | — |
| Favorite the playing song | SELECT + X | Star at top right |
| Shuffle, repeat | SELECT + L, SELECT + R | Crossed and looping arrows |
| Change theme | SELECT + Y | Theme in Settings |

### While listening

- Open a local M3U or M3U8 with A. Relative paths and repeats work. Unsupported paths can trigger Partial. B returns to the folder. On restart, resume uses the track's own folder.
- Tap SELECT for a matching timed LRC file such as Radio.lrc next to Radio.wav. Tap SELECT again or B to close. Limit of 64 KiB and 1,024 lines.
- Open TXT or MD as plain text with A and turn pages with the D-pad. Text and lists accept UTF-8, UTF-16 with BOM or CP949, up to 128 KiB each.
- Use A to view a baseline JPEG (up to 2,048 pixels per side) or uncompressed 24/32-bit BMP (up to 1,024 per side). B closes it. The player reads up to 8 MiB per picture. For artwork, use an embedded baseline JPEG or cover.jpg in the album folder, up to 1,024 pixels per side and 512 KiB.
- WAV playback supports integer and floating-point PCM, A-law, μ-law, IMA and MS ADPCM. The display reports source precision.
- Hold SELECT and press ↓ to cycle through 15, 30, 60 minutes and off. The timer counts awake time and pauses playback without shutting down. Restarting clears it.

Settings include language, resume, lid behavior, sound and automatic screen blanking. **Start sound** silences the picture at the start. The default output resamples to about 32 kHz. If playback stutters, try direct output. It uses less CPU and can change the sound of high frequencies.

With resume enabled, the player saves a checkpoint about every 30 seconds when the audio buffer allows. To resume closer to the current position, press **START** to pause and let the write finish before powering off. The full path, including `fat:/`, must fit in 511 UTF-8 bytes for resume.

Settings and resume data live in `_dsmusic/settings.bin`. Favorites live in `_dsmusic/favorites.txt`. Settings alternate between two records. If a write is interrupted, the player can use the previous valid copy. Keep the whole folder in backups, including any `favorites.new` and `favorites.bak` recovery files. Leave the card inserted and power on during writes. Each folder holds up to 4,096 entries, with up to 256 favorites. Long names or low memory can lower the limit. The player gives audio priority until a folder finishes loading. Wait for the progress message to clear before pressing buttons or tapping. Split large collections by album to speed up browsing.

**Sharing a card.** Keep both `ds_music.nds` and `dsi_music.nds` in `roms/`, and copy the DSi theme folder `_dsimusic/` to the card root. Both programs can play music from the same `Music/` directory and share the pages in `Drawer/`. Each keeps its own favorites and playback position. When changing cards, copy `Drawer/`, `_dsmusic/` and `_dsimusic/`, plus `_dsimusic.cfg` and its `.bak` file if present. Keep the music at the same paths.

Use DSi Fliptune in TWL mode for Wi-Fi, DSpico USB and PC control.

### New controls and playback limits

- SELECT + Up searches file names in the current list. Type Korean initials, Hangul or Latin characters. X changes language, Y erases, L/R moves the caret. Pick a result with the D-pad and A. B closes search.
- SELECT + Right opens the full spectrum. Settings can also show a small spectrum on the player. SELECT + Left cycles the 30-second idle saver. SELECT + START previews it. Left and Right switch designs, any other key wakes the player.
- In a document, SELECT + X sets or clears a bookmark. SELECT + A recalls it. The player remembers your last page and one mark for up to 24 paths in _dsmusic/pocket.bin.
- Small PNG and GIF files work best around 256 by 192. GIF animation needs a canvas of at most 65,536 pixels. SELECT + START on a photo toggles a five-second slide show. B closes it.
- Open AAC, Opus, Vorbis, WMA, APE and WavPack files, MIDI, trackers, console music such as NSF, GBS, SPC and VGM, and SDAT, 2SF or GSF with A. A file with several songs becomes a list of its songs, and L and R change the song. The player shows the reason if a file needs too much memory or CPU time.
- The decoders are inside `ds_music.nds`. If the player says `Copy _dsmusic/codecs to the card`, copy `_dsmusic/codecs/` from the ZIP to the same place at the card root. Replace that folder together with the ROM. MP3, FLAC and WAV play without it.
- Open a DPG movie separately with A. Use MPEG-1 at even dimensions up to 256 by 192 and MP2 audio or silence. For a 192 by 144, 10 fps DPG3 file, install Python 3, FFmpeg and ffprobe on your PC and run `python tools/to_dpg.py input.mp4 output.dpg`. Use a new output name. The tool leaves your original in place.

### Drawer on the DS

Write and draw while you listen. The drawer remembers the song, and **A** plays it again when you find the page later. It uses the same `Drawer/` folder as the DSi player, so both consoles can open the same pages.

- Press **SELECT + B** for the root of the card and open **Drawer** with A. It has notes, paint, a picture diary, mixtapes, lyrics timing and a desk with a calendar, to-do list, timer, stopwatch, calculator and alarm.
- Sticky notes on a song appear on the player and fold into the corner after a moment.
- Hold **R** (**L** for left-handers) with the D-pad, A, X or Y to control the music from any page. Tap the free shoulder button to type with the D-pad.
- The microphone, the camera, reading QR codes, Songs of the month, the toys and the backdrop need a DSi. Recordings, photos and flipbooks made on one can be played or viewed here.
- If memory is short, the player says so. During GSF music it cannot open sticky notes, paint or the diary, and during Ogg Vorbis not the diary. In an emulator the drawer opened in 1.5 to 2 seconds while an Opus file played.
- The alarm rings only while the player is running.

## 카드 문제 확인하기 · Card troubleshooting

| 카드 접근 확인 · Storage check | 긴 목록의 마지막 쪽 · End of a long list |
|:---:|:---:|
| ![DLDI 안내](images/ds-card.png) | ![일부 항목만 표시](images/ds-large.png) |

드라이버가 없으면 카드 안내가 화면에 남습니다. 런처의 DLDI 적용 여부와 카드를 확인한 뒤 다시 실행하세요. 폴더가 크면 **목록 읽는 중** 옆에 확인한 항목 수가 나타납니다. **일부**가 보이면 카드 상태를 확인하고 음악을 작은 폴더로 나눠 주세요.

If the storage message stays on screen, check the card and DLDI support in your launcher, then restart. While a large folder opens, the display counts the entries scanned. The **Partial** badge means the player could only load part of a folder. Check the card for read errors and split large collections into smaller folders. The screenshots above use test music and a virtual card in melonDS.

### 큰 폴더를 여는 시간 · Large folders

이전 버전의 melonDS 시험에서 이름이 긴 파일 4,137개를 넣고 목록이 뜰 때까지 걸린 시간을 확인했습니다. 앞부분이 서로 다른 이름과 MP3 재생 조합에서는 약 11초, 이름이 거의 같고 24비트 96 kHz FLAC을 재생하는 조건에서는 약 39초 걸렸습니다. 두 시험 모두 음악은 이어졌습니다. 실제 시간은 카드와 드라이버, 음악 파일에 따라 달라집니다.

In earlier tests with 4,137 long names on a virtual card, melonDS took about 11 seconds to show the list during MP3 playback when names differed near the start. It took about 39 seconds with nearly identical names and a 24-bit, 96 kHz FLAC playing. Audio continued during both tests. Hardware timings depend on the card, driver and music.

## Source

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.

라이선스와 고지는 ZIP의 LICENSE.txt, NOTICE.txt와 licenses/에 있습니다.

See LICENSE.txt, NOTICE.txt and licenses/ in this archive.
