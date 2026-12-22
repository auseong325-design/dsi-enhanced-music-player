# DS Music · DS / DS Lite · 0.54.0-alpha.7

[한국어](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.7/README.md) · [English](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.7/README.en.md) · [다운로드 / Download](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.54.0-alpha.7)

## 내 기기에서 시작하기

**DS·DS Lite용 공개 테스트판입니다.** 음악 파일을 폴더에 넣고 아래 화면에서 곡을 선택하면 위 화면에 제목, 가수, 앨범, 재생 시간과 좌우 레벨이 표시됩니다. DS 모드의 4 MiB 메모리를 재생에 우선 배정합니다. 곡 정보에는 MP3의 비트레이트와 FLAC의 원본 비트 깊이가 나옵니다. 한국어와 영어를 지원합니다.

1. 카드를 백업한 뒤 **DS-Music-0.54.0-alpha.7-NTR.zip**을 풉니다. 압축 안의 `roms/ds_music.nds`를 카드의 실행 가능한 위치에 복사하세요. 본체 파일 하나에 글꼴과 화면 색상이 들어 있습니다.
2. 카드의 `Music` 같은 폴더에 직접 준비한 MP3·FLAC을 넣으세요. 홈브루를 실행할 때 카드 저장 장치에 접근할 수 있도록 **DLDI** 드라이버를 적용하는 런처가 필요합니다. 카트리지 펌웨어는 바꾸지 않습니다.
3. 런처에서 **DS Music**을 선택하세요. 처음에는 카드 최상위의 **즐겨찾기**, **설정**, 폴더와 음악 파일이 보입니다. 음악이 있는 폴더로 들어가 **A**로 한 곡을 열면 현재 폴더의 곡들이 재생 목록이 됩니다.

DS Music은 표준 DLDI 방식으로 카드에 접근합니다. 드라이버를 넣을 공간은 32 KiB입니다. 시험용 ROM 복사본에 서로 다른 드라이버 42개를 적용하고 패치 위치와 주소를 확인했습니다. 개별 카트리지에서 부팅·재생이 되는지는 실기 확인이 필요합니다. 카드 읽기 오류가 뜨면 런처의 홈브루 파일 접근 지원을 먼저 확인하세요. 저장이 되지 않으면 카드의 쓰기 보호와 여유 공간을 확인하세요.

| 아쿠아 · MP3 재생 | 그래파이트 · 즐겨찾기 | 라임 · FLAC 재생 |
|:---:|:---:|:---:|
| ![DS에서 MP3 재생](images/ds-aqua.png) | ![DS 즐겨찾기와 반복](images/ds-graphite.png) | ![DS에서 FLAC 재생](images/ds-lime.png) |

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
| 색상 전환 | SELECT + Y | 설정에서 색상 선택 |

설정에서 언어, 이어 듣기, 덮개를 닫았을 때의 동작, 소리 출력과 화면 자동 끄기를 바꿀 수 있습니다. 기본 출력은 소리를 약 32 kHz로 변환합니다. 음악 재생이 자주 끊기면 원본 속도 출력을 시험해 보세요. 변환 부하가 줄지만 고음이 다르게 들릴 수 있습니다.

| 애프리콧 | 한국어 설정 | English settings |
|:---:|:---:|:---:|
| ![애프리콧](images/ds-apricot.png) | ![설정](images/ds-settings-ko.png) | ![Settings](images/ds-settings-en.png) |

### 설정과 저장 공간

- 카드의 `_dsmusic/settings.bin`에 설정과 이어 듣기 위치를, `_dsmusic/favorites.txt`에 즐겨찾기를 저장합니다. DS판은 설정을 두 곳에 번갈아 기록하므로 마지막 기록이 손상되면 이전 기록을 불러올 수 있습니다. 즐겨찾기를 복구할 때는 `favorites.new`와 `favorites.bak`도 확인합니다. 백업할 때는 폴더 전체를 복사하세요. 카드 쓰기 중에는 전원을 끄거나 카드를 빼지 마세요.
- 이어 듣기를 켜 두면 재생 중 약 30초마다 소리에 여유가 있을 때 위치를 기록합니다. 지금 위치부터 이어 들으려면 **START**로 일시정지하고 저장이 끝난 뒤 전원을 끄세요. 폴더와 파일 이름을 합친 전체 경로는 `fat:/`를 포함해 UTF-8 기준 511바이트까지 복원할 수 있습니다.
- 폴더당 최대 4,096항목과 즐겨찾기 최대 256개를 관리합니다. 긴 파일명과 남은 메모리에 따라 더 적게 표시될 수 있습니다. 목록을 읽는 동안 재생을 우선하므로 버튼과 터치가 잠시 대기합니다. ‘목록 읽는 중’이 끝난 뒤 조작하세요. 큰 음악 모음은 앨범별로 나누면 더 빨리 열립니다.
- Wi-Fi, USB, PC 원격 제어, 사진·동영상·문서 뷰어, 터치 자판과 22개 파일 테마는 DSi판 전용입니다. DS판은 아쿠아, 그래파이트, 애프리콧, 라임 네 가지 색상을 내장합니다.

### 한 카드에 두 버전 설치하기

`roms/`에 `ds_music.nds`와 `dsi_music.nds`를 함께 넣고 DSi판의 `_dsimusic/` 폴더도 카드 최상위에 복사하세요. 두 버전에서 같은 `Music/` 폴더를 열 수 있습니다. 즐겨찾기와 이어 듣기 위치는 각 버전에서 따로 기억합니다.

| 옮길 항목 | 새 카드에 복사할 경로 |
|---|---|
| DS 설정과 즐겨찾기 | `_dsmusic/` 전체 |
| DSi 설정과 보관함 | `_dsimusic/` 전체, `_dsimusic.cfg`와 있는 경우 `_dsimusic.cfg.bak` |
| 두 버전의 음악 | 원래 폴더와 파일 이름을 유지한 음악 폴더 |

## Getting started on a DS or DS Lite

**Public alpha for DS mode.** This small player uses the original DS memory budget. Open an MP3 or FLAC file from the lower screen. The upper screen shows the song, artist, album, playback time and stereo levels. It displays the bit rate of an MP3 or the original bit depth of a FLAC.

1. Back up your card. Extract **DS-Music-0.54.0-alpha.7-NTR.zip** and copy `roms/ds_music.nds` to a location your launcher can start. Fonts and all four colors are built in.
2. Place your MP3 or FLAC files in a folder such as `Music`. Use a homebrew launcher that supplies a working DLDI storage driver. This program does not modify firmware.
3. Launch **DS Music**. At the card root, choose **설정** and press **A** on **언어** to switch to English. Open a folder and press **A** on a song to play the folder.

The player reserves 32 KiB for a standard DLDI driver. We applied 42 different drivers to disposable ROM copies and checked the patch boundaries and relocated addresses. Boot and playback still need testing on individual cartridges. If the card cannot be read, check your launcher's homebrew storage support. If settings do not persist, check for write protection and free space.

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
| Change colors | SELECT + Y | Color in Settings |

Settings include language, resume, lid behavior, sound and automatic screen blanking. The default output resamples to about 32 kHz. If playback stutters, try direct output. It uses less CPU and can change the sound of high frequencies.

With resume enabled, the player saves a checkpoint about every 30 seconds when the audio buffer allows. To resume closer to the current position, press **START** to pause and let the write finish before powering off. The full path, including `fat:/`, must fit in 511 UTF-8 bytes for resume.

Settings and resume data live in `_dsmusic/settings.bin`. Favorites live in `_dsmusic/favorites.txt`. Settings alternate between two records. If a write is interrupted, the player can use the previous valid copy. Keep the whole folder in backups, including any `favorites.new` and `favorites.bak` recovery files. Leave the card inserted and power on during writes. Each folder holds up to 4,096 entries, with up to 256 favorites. Long names or low memory can lower the limit. The player gives audio priority until a folder finishes loading. Wait for the progress message to clear before pressing buttons or tapping. Split large collections by album to speed up browsing.

**Sharing a card.** Keep both `ds_music.nds` and `dsi_music.nds` in `roms/`, and copy the DSi theme folder `_dsimusic/` to the card root. Both programs can play music from the same `Music/` directory. Each keeps its own favorites and playback position. When changing cards, copy both `_dsmusic/` and `_dsimusic/`, plus `_dsimusic.cfg` and its `.bak` file if present. Keep the music at the same paths.

DS Music includes Aqua, Graphite, Apricot and Lime. Use DSi Music in TWL mode for Wi-Fi, DSpico USB, PC control, media viewers, the touch keyboard and the 22 file-based themes.

## 카드 문제 확인하기 · Card troubleshooting

| 카드 접근 확인 · Storage check | 긴 목록의 마지막 쪽 · End of a long list |
|:---:|:---:|
| ![DLDI 안내](images/ds-card.png) | ![일부 항목만 표시](images/ds-large.png) |

드라이버가 없으면 카드 안내가 화면에 남습니다. 런처의 DLDI 적용 여부와 카드를 확인한 뒤 다시 실행하세요. 폴더가 크면 **목록 읽는 중** 옆에 확인한 항목 수가 나타납니다. **일부**가 보이면 카드 상태를 확인하고 음악을 작은 폴더로 나눠 주세요.

If the storage message stays on screen, check the card and DLDI support in your launcher, then restart. While a large folder opens, the display counts the entries scanned. The **Partial** badge means the player could only load part of a folder. Check the card for read errors and split large collections into smaller folders. The screenshots above use test music and a virtual card in melonDS.

### 큰 폴더를 여는 시간 · Large folders

melonDS에서 이름이 긴 파일 4,137개를 넣고 목록이 뜰 때까지 걸린 시간을 확인했습니다. 앞부분이 서로 다른 이름과 MP3 재생 조합에서는 약 11초, 이름이 거의 같고 24비트 96 kHz FLAC을 재생하는 조건에서는 약 39초 걸렸습니다. 두 시험 모두 음악은 이어졌습니다. 실제 시간은 카드와 드라이버, 음악 파일에 따라 달라집니다.

With 4,137 long names on a virtual card, melonDS took about 11 seconds to show the list during MP3 playback when names differed near the start. It took about 39 seconds with nearly identical names and a 24-bit, 96 kHz FLAC playing. Audio continued during both tests. Hardware timings depend on the card, driver and music.

## Source

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.

[Source.zip](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.7/Source.zip) · [RPSL 1.0](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.7/LICENSE) · [Notices](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.7/NOTICE.txt) · [Build](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.7/BUILD.md)
