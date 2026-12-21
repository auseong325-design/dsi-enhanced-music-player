# DSi Music · 0.53.0-dev.2

> 개발 중 · [후보판 소스와 안내](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/public-preview/README.md) · [기존 비공개판 안내](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/9066e6ff51b5679bdb70ede50b7bea7e822f9ffd/README.md)
> 아래 설명은 공개 후보판 기준입니다. main의 코드는 기존 비공개판이며 배포 대상에서 제외됩니다.

**개발 중인 시험판**　·　[한국어](README.md)　·　[English](README.en.md)　·　[다운로드](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev.2)　·　[빠른 시작](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/distribution/QuickStart.ko.md)

위 화면에는 가사나 스펙트럼을 띄우고, 아래 화면에서는 다음 곡을 고르세요. DSi Music은 Nintendo DSi용 MP3·FLAC 플레이어입니다. Windows 앱과 14가지 테마를 공유하고, 음악을 듣던 기기에서 책과 사진, 짧은 영상도 열 수 있습니다.
| 곡과 앨범 표지 | 가사 따라 읽기 | 스펙트럼 |
| :---: | :---: | :---: |
| ![곡과 앨범 표지](docs/preview/crystal.png) | ![가사 따라 읽기](docs/preview/berry-lyrics.png) | ![스펙트럼](docs/preview/metro-spectrum.png) |

## 처음 실행하기

1. SD를 백업하고 [릴리스](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev.2)에서 **DSi-Music-0.53.0-dev.2.zip**을 풉니다. `SD/` **안의 내용**을 카드 최상위에 복사합니다. 본체만 갱신할 때는 `-SD.zip` 안의 내용을 바로 복사합니다. 기존 설정과 음악은 그대로 둡니다.
2. 홈브루 실행 환경에서 `roms/dsi_music.nds`를 DSi 모드로 엽니다. Windows x64에서는 `PC/DSi-Music.exe`를 실행합니다. 펌웨어 변경은 필요 없습니다.
3. 양쪽 모두 **한국어와 영어**를 지원합니다. 이 버전은 호스트와 에뮬레이터에서 시험했습니다. 실기 음질, 실제 무선 연결과 USB 인식은 확인이 필요합니다.

## 듣는 방식에 맞춰 꾸미기

파일 목록에서 **X**로 메뉴를 열고 재생 중 **Y**로 위 화면을 넘깁니다. 자주 보는 화면만 순환하도록 설정하고, 버튼 동작과 덮개 잠금도 조정할 수 있습니다.

| 빠른 메뉴 | 이퀄라이저 | 시계 보호기 |
| :---: | :---: | :---: |
| ![빠른 메뉴](docs/preview/ion-menu.png) | ![이퀄라이저](docs/preview/matrix-eq.png) | ![시계 보호기](docs/preview/saver-clock.png) |

| 화면 설정 | Y 순환 선택 | 버튼 지정 |
| :---: | :---: | :---: |
| ![화면 설정](docs/preview/display-ko.png) | ![Y 순환 선택](docs/preview/cycle-ko.png) | ![버튼 지정](docs/preview/buttons-ko.png) |

## 책갈피를 남기고, 사진과 영상을 보기

문서는 읽기 전용입니다. TXT·Markdown·EPUB은 글을 중심으로, CBZ는 페이지 단위로 봅니다. 세로로 돌리거나 책갈피로 다시 찾아가세요. 복잡한 PDF는 PC에서 페이지로 변환하면 원래 배치를 보존할 수 있습니다.

| Markdown | 세로 읽기 | 독서 도구 |
| :---: | :---: | :---: |
| ![Markdown](docs/preview/read-md.png) | ![세로 읽기](docs/preview/read-portrait.png) | ![독서 도구](docs/preview/read-tools.png) |

| 전자책 | 만화책 | 변환한 페이지 |
| :---: | :---: | :---: |
| ![전자책](docs/preview/read-epub.png) | ![만화책](docs/preview/read-cbz.png) | ![변환한 페이지](docs/preview/read-pages.png) |

| JPEG 사진 | GIF | WebP |
| :---: | :---: | :---: |
| ![JPEG 사진](docs/preview/photo-jpeg.png) | ![GIF](docs/preview/photo-gif.png) | ![WebP](docs/preview/photo-webp.png) |

| H.264 영상 | 재생 메뉴 | WebM |
| :---: | :---: | :---: |
| ![H.264 영상](docs/preview/video-avc.png) | ![재생 메뉴](docs/preview/video-menu.png) | ![WebM](docs/preview/video-webm.png) |

파일 확장자가 같아도 코덱·프로필·해상도에 따라 재생 여부가 달라집니다. **Xvid·DivX 등 MPEG-4 Part 2는 강제 재생에서도 제외**했습니다. PC에서 H.264나 MJPEG로 변환하세요. 320×240 H.264 시험 영상은 12 fps에서 화면이 늦어졌습니다. 이 경우 PC에서 256×192 이하로 변환하세요.

## PC와 연결하기

본체 고급 설정 4~6 중 하나에 2.4 GHz WPA2-PSK(AES) 공유기를 등록합니다. WPS 버튼은 최초 등록에 사용합니다. WEP와 개방망은 지원하지 않습니다. PC의 **F5**에서 대기를 시작하고 본체 파일 목록에서 **X → Y → A**를 누릅니다. DSpico USB 오디오는 시작 시 별도로 선택합니다.

| PC 연결 메뉴 | Wi-Fi 시작 | DSpico 시작 선택 |
| :---: | :---: | :---: |
| ![PC 연결 메뉴](docs/preview/wifi-menu.png) | ![Wi-Fi 시작](docs/preview/wifi-panel.png) | ![DSpico 시작 선택](docs/preview/usb-start.png) |

| F1 · PC 음악 | 미니 모드 |
| :---: | :---: |
| ![F1 · PC 음악](docs/preview/pc-player.png) | ![미니 모드](docs/preview/pc-mini.png) |

| F2 · 본체에 보내기 | F3 · PC로 받기 |
| :---: | :---: |
| ![F2 · 본체에 보내기](docs/preview/pc-send.png) | ![F3 · PC로 받기](docs/preview/wifi-pc.png) |

| F4 · 파일 변환 | F5 · 장치 연결 |
| :---: | :---: |
| ![F4 · 파일 변환](docs/preview/pc-convert.png) | ![F5 · 장치 연결](docs/preview/pc-link.png) |

| USB 오디오 | F6 · 14가지 테마 |
| :---: | :---: |
| ![USB 오디오](docs/preview/pc-usb.png) | ![F6 · 14가지 테마](docs/preview/pc-themes.png) |

**F4 변환만** Windows용 Python 3.12 x64가 필요합니다. 쓰기 가능한 폴더에 `PC/` 전체를 두고 인터넷에 연결한 상태에서 `PC/Install-Converter.cmd`를 한 번 실행하세요. F6에서는 미리 본 테마를 PC와 연결된 본체에 각각 적용할 수 있습니다.

본체 사진은 melonDS에서, PC 화면은 Windows 앱에서 시험용 파일로 캡처했습니다. 일부 독서·영상·연결 장면은 0.53 개발 과정에서 찍어 현재 문구와 다를 수 있습니다.

## 구현 언어와 자료

- 본체는 C와 ARM 어셈블리로 화면·오디오를 처리하고 Rust로 재생 상태·목록·파싱을 관리합니다.
- Windows 앱은 C#과 .NET 10 WinForms로 만들었습니다. Python은 테마 제작과 변환, C++은 에뮬레이터 시험, Shell·PowerShell·Make는 빌드와 검증에 씁니다.

[본체 설명서](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/Guide.md) · [테마](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/Themes.md) · [미디어](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/Media.md) · [Windows](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/Desktop.md) · [무선](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/WiFi.md) · [USB](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/USB.md)

독립 홈브루 프로젝트입니다. 본체 자체 코드는 RPSL 1.0으로 제공합니다. 수정한 Helix와 빌드 방법은 같은 릴리스의 **Source.zip**에 있습니다. PC 앱·글꼴·외부 구성 요소에는 각 고지가 적용됩니다.

[Build](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/BUILD.md) · [Credits](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/distribution/CREDITS.md) · [Notices](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/NOTICE.txt) · [RPSL 1.0](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/LICENSE)

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
