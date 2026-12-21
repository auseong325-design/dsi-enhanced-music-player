# DSi Music

**한 곡을 틀고, 두 화면을 펼치세요.**

Nintendo DSi의 방향키로 폴더를 찾고 A로 재생하는 MP3·FLAC 플레이어입니다. 위 화면에 앨범 표지나 가사를 띄우고 아래 화면에서 곡을 고릅니다. 책처럼 세워 읽거나 덮개를 닫은 채 다음 곡으로 넘어갈 수도 있습니다.

[설치 파일과 예제](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev) · [빠른 시작](distribution/QuickStart.ko.md) · [사용 설명서](docs/DSi-Music/Guide.md) · [English](README.en.md)

| Crystal | Tape Deck | Metro FM |
|:---:|:---:|:---:|
| ![하늘색 유리 위의 음표와 재생 조작](docs/DSi-Music/images/crystal.png) | ![카세트와 재생 메뉴](docs/DSi-Music/images/tape-menu.png) | ![노을과 주파수 분석 화면](docs/DSi-Music/images/metro-spectrum.png) |

## 처음 듣기까지

**0.53.0-dev는 실기 검증 중인 시험판입니다.** TWL 모드에서 홈브루를 실행할 수 있는 본체와 FAT32 카드가 필요합니다. Windows 앱은 선택 사항입니다.

1. [릴리스](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev)에서 설치 ZIP을 받고 기존 카드를 PC에 백업하세요.

   | 원하는 구성 | 받을 파일 | 카드에 복사할 항목 |
   |---|---|---|
   | 본체와 Windows 앱 | `DSi-Music-0.53.0-dev.zip` | `SD/` 안의 `roms/`와 `_dsimusic/` |
   | 본체만 | `DSi-Music-0.53.0-dev-SD.zip` | 압축을 푼 최상위의 `roms/`와 `_dsimusic/` |

2. 두 폴더를 카드 루트에 합칩니다. 음악은 원하는 폴더에 넣으세요. 0.52의 기본 테마 14개가 그대로라면 **`roms/dsi_music.nds`만 교체**하면 됩니다. `_dsimusic.cfg`와 `_dsimusic/wifi/`는 보존하세요.
3. 안전하게 제거한 카드를 본체나 DSpico에 넣고 `roms/dsi_music.nds`를 실행합니다. DSpico 시작 화면에서 **B**를 누르면 일반 재생으로 들어갑니다. 방향키로 곡을 골라 **A**를 누르세요.

> DSpico 펌웨어를 다시 쓸 필요가 없습니다. `RPI-RP2`는 카트리지의 펌웨어용 드라이브입니다. 플레이어는 FAT32 카드에만 복사하세요.

<details>
<summary>다운로드한 파일 확인하기</summary>

이 시험판의 Windows 앱은 코드 서명이 없습니다. 릴리스에서 `SHA256SUMS.txt`를 함께 내려받아 같은 폴더의 PowerShell에서 확인하세요. 카드용 ZIP은 아래 파일명에 `-SD`를 붙입니다.

```powershell
Get-FileHash -Algorithm SHA256 .\DSi-Music-0.53.0-dev.zip
Get-Content .\SHA256SUMS.txt
```

받은 파일 이름 옆의 64자리 값이 PowerShell에 나온 값과 일치해야 합니다. 대소문자는 무관합니다. 다르면 실행하지 말고 파일과 목록을 다시 받으세요.

</details>

## 내 플레이어 만들기

- **START → X → A**로 [14가지 테마](docs/DSi-Music/Themes.md)를 넘겨 봅니다. A는 적용, B는 취소입니다. 타일과 창 버튼, 짧은 효과음까지 테마에 맞춰 바뀝니다.
- **START → X → Y**에서 위 화면의 표지·가사·재생 정보·스펙트럼을 고릅니다. 재생할 때 Y를 누르면 선택한 화면만 돌아갑니다.
- **L/R**로 곡을 넘기고, 좌우로 10초씩 이동합니다. 한글 초성 검색, M3U8, CUE, LRC 가사, 북마크, 구간 반복, 10밴드 EQ와 ReplayGain도 사용할 수 있습니다.
- **음악과 함께** 사진을 넘기거나 문서·전자책을 읽습니다. 동영상을 닫으면 듣던 음악으로 돌아옵니다. PDF는 본문을 추출해 읽거나 PC에서 지면을 변환합니다. [직접 열리는 형식과 변환이 필요한 경우](docs/DSi-Music/Media.md)를 참고하세요.

## PC와 함께 쓰기

![Windows 앱에서 보는 Lagoon CD 테마와 14개 표지](docs/DSi-Music/images/pc-themes.png)

Windows x64에서 **`PC/DSi-Music.exe`** 하나를 실행하세요. F1부터 F6까지 음악, 보내기, 받기, 변환, 연결, 테마 순서입니다. 표지를 한 번 누르면 미리 보고 두 번 누르면 저장합니다. **Ctrl+M**으로 미니 플레이어를 켰다가 같은 크기로 돌아올 수 있습니다.

| 하고 싶은 일 | 시작하는 곳 |
|---|---|
| 음악·사진·책 주고받기, 본체 재생 조작, 테마 보내기 | [Wi-Fi 연결](docs/DSi-Music/WiFi.md)에서 처음 한 번 카드를 등록한 뒤 PC에서 대기 시작, 본체에서 **X → Y → A** |
| DSi 소리를 PC에서 듣거나 PC 소리를 DSi에서 듣기 | [DSpico USB 오디오](docs/DSi-Music/USB.md) 시작 화면에서 방향 선택. USB-C 이어폰은 PC에 연결 |
| 동영상이나 스캔한 PDF 준비하기 | [Windows 앱](docs/DSi-Music/Desktop.md)의 **변환(F4)** 탭에서 파일 추가 |

Wi-Fi는 본체 고급 설정 4~6에 저장한 2.4 GHz WPA2-PSK(AES) 환경을 사용합니다. WPS는 공유기 등록 방법입니다. WEP 및 개방망은 제외합니다. USB 오디오와 Wi-Fi는 따로 사용합니다.

## 한번 둘러보세요

`Theme-Gallery.html`을 내려받아 PC에서 열면 한국어와 영어로 화면을 비교하고 테마별 효과음을 들어볼 수 있습니다. `DSi-Music-0.53.0-dev-Samples.zip`은 선택 사항입니다. **03 여름의 기록.pdf**와 **04 여름의 지면.dspg**를 번갈아 열면 본문 읽기와 원래 지면 보기의 차이를 알 수 있습니다. 시험 영상은 음량을 먼저 낮춰 주세요.

## 확인한 범위와 도움말

본체 화면은 melonDS에서, PC 화면은 Windows 앱에서 캡처했습니다. 가상 SD와 슬롯, Windows 재생·변환 및 모의 연결 시험을 거쳤습니다. 실제 본체의 부팅·무선 접속·USB 오디오·배터리 사용 시간과 3DS 동작은 확인이 필요합니다.

오류를 알릴 때는 버전, 실행 환경, 파일 형식과 재현 순서를 적어 주세요. Wi-Fi 등록 파일, 개인 음악, 메모리 덤프, 펌웨어는 첨부하지 마세요.

[빌드와 시험 방법](BUILD.md) · [제작에 도움을 준 분들과 고지](distribution/CREDITS.md) · [이 버전의 변경점](CHANGELOG.md)

Nintendo와 별개로 개발하는 홈브루 프로젝트입니다. 시스템 파일, 게임 및 상용 음악은 포함하지 않습니다.
