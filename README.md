# DS Music · DSi Music · Windows 0.54.0-alpha.10

[DS · DS Lite / DSi / Windows x64](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.54.0-alpha.10)

**개발 중인 알파판**　·　[한국어](README.md)　·　[English](README.en.md)　·　[다운로드](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.54.0-alpha.10)　·　[빠른 시작](distribution/QuickStart.ko.md)

위 화면에는 가사나 스펙트럼을 띄우고, 아래 화면에서는 다음 곡을 고르세요. DSi Music은 Nintendo DSi용 MP3·FLAC 플레이어입니다. Windows 앱과 22가지 테마를 공유하고, 음악을 듣던 기기에서 책과 사진, 짧은 영상도 열 수 있습니다. DS·DS Lite에서는 [DS Music 경량판](docs/DSi-Music/DS.md)으로 같은 음악을 들을 수 있습니다.

**[alpha.7 이후 변경 내역](CHANGELOG.md)** · 테마별로 달라진 검색과 보관함, 네 가지 새 화면 보호기를 만나보세요. DS·DS Lite에서도 트래커 음악과 DPG 영상을 재생할 수 있습니다.

| 곡과 앨범 표지 | 가사 따라 읽기 | 스펙트럼 |
| :---: | :---: | :---: |
| ![곡과 앨범 표지](docs/DSi-Music/images/crystal.png) | ![가사 따라 읽기](docs/DSi-Music/images/berry-lyrics.png) | ![스펙트럼](docs/DSi-Music/images/metro-spectrum.png) |

## 내 기기에 맞는 파일

| 기기 | 받을 파일 | 실행할 파일 |
|---|---|---|
| DS·DS Lite, DS 모드 | [**DS-Music-0.54.0-alpha.10-NTR.zip**](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.10/DS-Music-0.54.0-alpha.10-NTR.zip) · [경량판 사용법](docs/DSi-Music/DS.md) | `roms/ds_music.nds` |
| DSi 모드 | [**DSi-Music-0.54.0-alpha.10-SD.zip**](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.10/DSi-Music-0.54.0-alpha.10-SD.zip) | `roms/dsi_music.nds` |
| DSi 모드와 Windows x64 | [**DSi-Music-0.54.0-alpha.10.zip**](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.10/DSi-Music-0.54.0-alpha.10.zip) | 위 DSi판과 `PC/DSi-Music.exe` |

**DS·DS Lite에서 듣기**　카드를 백업하고 경량판의 `roms/ds_music.nds`와 음악을 복사하세요. DLDI 드라이버로 카드에 접근할 수 있는 홈브루 런처에서 실행합니다. 폴더 안에서 **A**로 재생하고 **START**로 멈추거나 이어 듣습니다. 즐겨찾기, 셔플·반복, 구간 탐색, 이어 듣기와 22가지 테마를 지원합니다. 카트리지별 실기 호환성은 확인 전입니다. 추가 테마 18개는 ZIP의 `_dsmusic/skins/` 폴더를 카드 최상위의 같은 위치에 합치세요.

| Amp 98 | Tape Deck | Luna XP |
|:---:|:---:|:---:|
| ![Amp 98](docs/DSi-Music/images/ds-amp.png) | ![Tape Deck](docs/DSi-Music/images/ds-tape.png) | ![Luna XP](docs/DSi-Music/images/ds-luna.png) |

| DSi · alpha.7 | DSi · alpha.10 | DS Lite · alpha.10 |
|:---:|:---:|:---:|
| ![Folder Sky 0.54.0-alpha.7](docs/DSi-Music/images/a7-keys-result-ko.png) | ![Folder Sky 0.54.0-alpha.10](docs/DSi-Music/images/keys-result-ko.png) | ![Lagoon CD](docs/DSi-Music/images/ds-lagoon.png) |

## DSi에서 처음 실행하기

1. SD를 백업하고 [릴리스](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.54.0-alpha.10)에서 **DSi-Music-0.54.0-alpha.10.zip**을 풉니다. `SD/` **안의 내용**을 카드 최상위에 복사합니다. `-SD.zip`은 `roms/`와 `_dsimusic/` 두 폴더를 카드 최상위에 합칩니다. 기존 음악, 설정, 직접 수정한 테마와 Wi-Fi 등록 정보는 보존하세요.
2. 홈브루 실행 환경에서 `roms/dsi_music.nds`를 DSi 모드로 엽니다. Windows x64에서는 `PC/DSi-Music.exe`를 실행합니다. 펌웨어 변경은 필요 없습니다.
3. 양쪽 모두 **한국어와 영어**를 지원합니다. 이 알파판은 PC와 에뮬레이터에서 시험했습니다.

**alpha.2에서 업데이트할 때** 카드와 PC 앱을 백업하세요. DSi판은 `roms/dsi_music.nds`를 교체하고 `_dsimusic/themes/`에 `ipod`, `itunes`, `classicamp`, `luna`, `diner` 폴더를 추가하세요. PC에서는 `PC/DSi-Music.exe`를 교체합니다. 기존 설정, 음악과 Wi-Fi 등록 정보는 유지하세요.

**0.53에서 업데이트할 때** 새 PC 앱과 본체를 함께 사용하면 Wi-Fi로 재생 위치와 음량을 정확하게 지정할 수 있습니다. 새 테마는 `_dsimusic/themes/`의 `folder/`, `soda/`, `orbit/`, `ipod/`, `itunes/`, `classicamp/`, `luna/`, `diner/` 폴더를 추가하면 나타납니다.

### 실행 환경

| 실행 방법 | 음악·독서·Wi-Fi | USB 오디오 |
|---|---|---|
| DSpico에서 DSi 모드로 실행 | 사용 가능 | 호환 DSpico에서 PC 연결 메뉴로 선택 |
| TWiLight Menu++ 등에서 DSi 모드로 실행 | 시험 지원. TWL 모드로 저장 장치에 접근할 수 있어야 합니다. | DSpico가 없으면 꺼짐 |
| DS·DS Lite 또는 DS 모드 | 별도 `ds_music.nds`로 MP3·FLAC·WAV 및 레트로 음악 재생 | 미지원 |

DSi판은 DSi의 확장 메모리와 134 MHz CPU를 사용하고 Wi-Fi는 고급 연결 설정을 사용합니다. USB 오디오는 실제 DSpico와 PC에서 확인했습니다. 런처별 실기 호환성과 실제 무선 연결은 확인이 필요합니다.

## 듣는 방식에 맞춰 꾸미기

파일 목록에서 **X**로 메뉴를 열고 재생 중 **Y**로 위 화면을 넘깁니다. 자주 보는 화면만 순환하도록 설정하고, 버튼 동작과 덮개 잠금도 조정할 수 있습니다. 이퀄라이저 화면에서 **Y**를 누르면 라디오, 카세트, 8비트, 노래방 음장으로 들을 수 있습니다. 화면 보호기는 보호기가 떠 있을 때 **X**로 끕니다.

| 빠른 메뉴 | 이퀄라이저 | 시계 보호기 |
| :---: | :---: | :---: |
| ![빠른 메뉴](docs/DSi-Music/images/ion-menu.png) | ![이퀄라이저](docs/DSi-Music/images/matrix-eq.png) | ![시계 보호기](docs/DSi-Music/images/saver-clock.png) |

| 화면 설정 | Y 순환 선택 | 버튼 지정 |
| :---: | :---: | :---: |
| ![화면 설정](docs/DSi-Music/images/display-ko.png) | ![Y 순환 선택](docs/DSi-Music/images/cycle-ko.png) | ![버튼 지정](docs/DSi-Music/images/buttons-ko.png) |

## DSi에서 곡을 찾고 재생목록에 이름 붙이기

**X → 음악 보관함**을 열면 카드의 음악을 저절로 찾습니다. **Y**를 눌러 보세요. ‘여름’이나 초성 ‘ㅇㄹ’을 입력하면 위 화면에 곡이 나타납니다. **START**로 결과를 열고 **A**로 재생하세요. 듣고 있는 순서가 마음에 들면 **대기열 → X → M3U8 저장**에서 이름을 붙여 두세요. [자판 사용법과 22개 테마](docs/DSi-Music/Keyboard.md)

| 두벌식으로 검색 | 전체 결과에서 선택 | 대기열에 이름 붙이기 |
|:---:|:---:|:---:|
| ![Folder Sky의 한글 자판](docs/DSi-Music/images/keys-folder.png) | ![검색 결과](docs/DSi-Music/images/keys-result-ko.png) | ![Berry Charm의 파일 이름 입력](docs/DSi-Music/images/keys-berry.png) |

## 책갈피를 남기고, 사진과 영상을 보기

문서는 읽기 전용입니다. TXT·Markdown·EPUB은 글을 중심으로, CBZ는 페이지 단위로 봅니다. 세로로 돌리거나 책갈피로 다시 찾아가세요. 복잡한 PDF는 PC에서 페이지로 변환하면 원래 배치를 보존할 수 있습니다.

| Markdown | 세로 읽기 | 독서 도구 |
| :---: | :---: | :---: |
| ![Markdown](docs/DSi-Music/images/read-md.png) | ![세로 읽기](docs/DSi-Music/images/read-portrait.png) | ![독서 도구](docs/DSi-Music/images/read-tools.png) |

| 전자책 | 만화책 | 변환한 페이지 |
| :---: | :---: | :---: |
| ![전자책](docs/DSi-Music/images/read-epub.png) | ![만화책](docs/DSi-Music/images/read-cbz.png) | ![변환한 페이지](docs/DSi-Music/images/read-pages.png) |

| JPEG 사진 | GIF | WebP |
| :---: | :---: | :---: |
| ![JPEG 사진](docs/DSi-Music/images/photo-jpeg.png) | ![GIF](docs/DSi-Music/images/photo-gif.png) | ![WebP](docs/DSi-Music/images/photo-webp.png) |

| H.264 영상 | 재생 메뉴 | WebM |
| :---: | :---: | :---: |
| ![H.264 영상](docs/DSi-Music/images/video-avc.png) | ![재생 메뉴](docs/DSi-Music/images/video-menu.png) | ![WebM](docs/DSi-Music/images/video-webm.png) |

파일 확장자가 같아도 코덱·프로필·해상도에 따라 재생 여부가 달라집니다. **Xvid·DivX 등 MPEG-4 Part 2는 강제 재생에서도 제외**했습니다. PC에서 H.264나 MJPEG로 변환하세요. 320×240 H.264 시험 영상은 12 fps에서 화면이 늦어졌습니다. 이 경우 PC에서 256×192 이하로 변환하세요.

### 클릭 휠부터 주크박스까지

재생 중 **MENU**를 누르면 위 화면에 Wheel 메뉴가 열립니다. 아래 휠을 돌려 항목을 고르고 가운데를 눌러 엽니다. **음악 → 모든 곡**에서 곡을 선택하거나 **재생 대기열**에서 재생 순서를 따라갈 수 있습니다. MENU로 한 단계씩 돌아갑니다. 파일 작업과 대기열 편집은 X 메뉴를 씁니다.

재생 중 **START → X → A**로 **Wheel Classic**을 고르세요. 휠을 따라 펜을 돌리면 음량이 바뀝니다. 가운데를 한 번 누르고 휠을 돌린 뒤 펜을 떼면 곡 안에서 이동합니다. Windows에서는 **F6**으로 **SilverMix 7**을 고르고 **F1**을 누르면 [앨범 표지를 넘겨 볼 수 있습니다](docs/DSi-Music/images/pc-itunes.png).

| Wheel Classic | SilverMix 7 |
| --- | --- |
| ![Wheel Classic](docs/DSi-Music/images/ipod.png) | ![SilverMix 7](docs/DSi-Music/images/itunes.png) |

| Amp 98 | Luna XP | Diner 45 |
| --- | --- | --- |
| ![Amp 98](docs/DSi-Music/images/classicamp.png) | ![Luna XP](docs/DSi-Music/images/luna.png) | ![Diner 45](docs/DSi-Music/images/diner.png) |

### 폴더폰과 슬라이드폰을 떠올리는 새 테마

은빛 경첩과 보랏빛 야경의 **Folder Sky**, 여름 대기화면과 반투명 키의 **Soda Beach**, 검은 유리에 붉은 터치 조명이 켜지는 **Orbit Black**을 추가했습니다. 테마마다 작은 움직임과 네 가지 조작음이 다릅니다.

| Folder Sky | Soda Beach | Orbit Black |
| :---: | :---: | :---: |
| ![Folder Sky](docs/DSi-Music/images/folder.png) | ![Soda Beach](docs/DSi-Music/images/soda.png) | ![Orbit Black](docs/DSi-Music/images/orbit.png) |

[오프라인 테마 갤러리](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.10/Theme-Gallery.html)를 내려받아 브라우저에서 열면 22종의 본체와 Windows 화면을 비교하고 조작음을 직접 들어 볼 수 있습니다.

## PC와 연결하기

본체 고급 설정 4~6 중 하나에 2.4 GHz WPA2-PSK(AES) 공유기를 등록합니다. WPS 버튼은 최초 등록에 사용합니다. WEP와 개방망은 지원하지 않습니다. PC의 **F5**에서 대기를 시작하고 본체 파일 목록에서 **X → Y → A**를 누릅니다. DSpico가 감지되면 **X → Y → Y**로 USB 오디오를 엽니다. ↑↓로 소리를 보낼 방향을 고르고 **A**를 누릅니다. 본체에 연결 안내가 뜬 뒤 USB 데이터 케이블을 연결하세요. 끝낼 때는 **B**를 누르고 해제를 확인한 뒤 케이블을 뽑습니다.

| PC 연결 메뉴 | Wi-Fi 시작 | DSpico USB 선택 |
| :---: | :---: | :---: |
| ![PC 연결 메뉴](docs/DSi-Music/images/wifi-menu.png) | ![Wi-Fi 시작](docs/DSi-Music/images/wifi-panel.png) | ![DSpico USB 선택](docs/DSi-Music/images/usb-start.png) |

## Windows에서 음악을 관리하는 두 가지 방법

**Ctrl+L**로 두 화면이 보이는 DS형과 곡 목록이 넓은 실용형을 오갑니다. 재생 중인 곡은 그대로 이어집니다. **Ctrl+M**은 미니 모드입니다. 돋보기 메뉴에서 자동 또는 75~150% 배율을 선택할 수 있습니다.

- 재생바와 음량 바를 누르거나 끌어 조절합니다. DS형에서는 위아래 재생바를 모두 쓸 수 있습니다. 실시간 USB 입력은 음량만 조절합니다.
- **Ctrl+Shift+O**로 음악 폴더를 추가하고 **Ctrl+F**로 곡명·아티스트·앨범을 찾습니다. 열 제목을 눌러 정렬하고 **#**으로 원래 순서를 복원합니다.
- **Ctrl+Y**로 가사를, **Ctrl+Shift+Y**로 바탕화면 가사를 켭니다. 표시창을 누르면 막대, 파형, 레벨 미터, 테마 그림으로 바뀝니다. **메뉴 ▼**에 곡 알림과 취침 예약이 있습니다.
- M3U·M3U8을 불러오거나 **Ctrl+S**로 재생 목록을 저장합니다. 원하는 곡만 골라 Wi-Fi로 본체에 보낼 수도 있습니다.

| 실용형 음악 보관함 | 보관함 검색 |
| :---: | :---: |
| ![실용형 음악 보관함](docs/DSi-Music/images/pc-library.png) | ![보관함 검색](docs/DSi-Music/images/pc-search.png) |

| F1 · PC 음악 | 미니 모드 |
| :---: | :---: |
| ![F1 · PC 음악](docs/DSi-Music/images/pc-player.png) | ![미니 모드](docs/DSi-Music/images/pc-mini.png) |

| F2 · 본체에 보내기 | F3 · PC로 받기 |
| :---: | :---: |
| ![F2 · 본체에 보내기](docs/DSi-Music/images/pc-send.png) | ![F3 · PC로 받기](docs/DSi-Music/images/wifi-pc.png) |

| F4 · 파일 변환 | F5 · 장치 연결 |
| :---: | :---: |
| ![F4 · 파일 변환](docs/DSi-Music/images/pc-convert.png) | ![F5 · 장치 연결](docs/DSi-Music/images/pc-link.png) |

| USB 오디오 | F6 · 22가지 테마 |
| :---: | :---: |
| ![USB 오디오](docs/DSi-Music/images/pc-usb.png) | ![F6 · 22가지 테마](docs/DSi-Music/images/pc-themes.png) |

**F4 변환만** Windows용 Python 3.12 x64가 필요합니다. 쓰기 가능한 폴더에 `PC/` 전체를 두고 인터넷에 연결한 상태에서 `PC/Install-Converter.cmd`를 한 번 실행하세요. **F6 → 흐림**을 끄면 22개 테마의 글자와 표지, 버튼이 선명해집니다. 다시 켜면 본체 느낌으로 돌아옵니다. **F6**에서 표지를 한 번 누르면 PC 테마가 바뀌고 바로 저장됩니다. 본체도 바꾸려면 연결한 뒤 **DSi에 적용**을 누르세요.

본체 사진은 melonDS에서, PC 화면은 Windows 앱에서 시험용 파일로 캡처했습니다. 연결 예시는 가상 장치로 재현했습니다.

## 구현 언어와 자료

- DS와 DSi 모두 화면과 오디오 처리는 C와 ARM 어셈블리로 구현했습니다. 두 버전에서 Rust로 재생 순서를 만들고, DSi판에서는 재생 상태와 보관함 검색, 파일 형식 분석에도 Rust를 씁니다.
- Windows 앱은 C#과 .NET 10 WinForms로 만들었습니다. Python은 테마 제작과 변환, C++은 에뮬레이터 시험, Shell·PowerShell·Make는 빌드와 검증에 씁니다.

[본체 설명서](docs/DSi-Music/Guide.md) · [테마](docs/DSi-Music/Themes.md) · [미디어](docs/DSi-Music/Media.md) · [Windows](docs/DSi-Music/Desktop.md) · [무선](docs/DSi-Music/WiFi.md) · [USB](docs/DSi-Music/USB.md)

독립 홈브루 프로젝트입니다. 본체 자체 코드는 RPSL 1.0으로 제공합니다. 수정한 Helix와 빌드 방법은 같은 릴리스의 **Source.zip**에 있습니다. PC 앱·글꼴·외부 구성 요소에는 각 고지가 적용됩니다.

[Build](BUILD.md) · [Credits](distribution/CREDITS.md) · [Notices](NOTICE.txt) · [RPSL 1.0](LICENSE)

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
