# DSi Music 0.54.0-alpha.1 · 공개 테스트판 / Public alpha

[화면으로 보는 기능](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.1/README.md) · [English tour](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.1/README.en.md) · [설치 안내](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.1/distribution/QuickStart.ko.md) · [Quick start](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.54.0-alpha.1/distribution/QuickStart.en.md)

**개발 중인 알파판입니다.** DSi 모드를 지원하는 실행 환경이 필요합니다. 카드를 먼저 백업하세요. 펌웨어 변경은 필요 없습니다.

## 다운로드 / Downloads

| 파일 / File | 용도 / Contents |
| --- | --- |
| **DSi-Music-0.54.0-alpha.1.zip** | 본체 + Windows x64. `SD/` 안의 내용을 카드 최상위에 복사하고 PC에서 `PC/DSi-Music.exe`를 실행하세요. / Handheld + Windows x64. Copy the contents of `SD/` to the card root. Keep `PC/` on Windows. |
| **DSi-Music-0.54.0-alpha.1-SD.zip** | 본체만. `roms/`와 `_dsimusic/`을 카드 최상위에 합칩니다. / Handheld only. Merge both folders into the card root. |
| **Theme-Gallery.html** | 브라우저에서 열어 17개 테마의 화면과 조작음을 비교하세요. / Offline gallery with 17 themes and sound samples. |
| **Source.zip** | RPSL 1.0 본체 소스, 수정 Helix, Windows 앱 소스, 빌드 절차, 라이선스 고지 / Handheld source under RPSL 1.0, modified Helix, Windows sources, build instructions and notices. |
| **SHA256SUMS.txt** | 위 4개 파일의 SHA-256 / SHA-256 for the four files above. |

## 달라진 점

- **USB 오디오**가 부팅 시 잠깐 뜨던 화면에서 일반 PC 연결 메뉴로 옮겨졌습니다. DSpico로 실행한 뒤 파일 목록에서 **X → Y → Y**, ↑↓로 방향을 고르고 **A**를 누르세요. 연결 안내가 나오면 USB 데이터 케이블을 꽂습니다. **B**로 해제하고 완료 문구를 확인한 뒤 뽑으세요.
- **지연 연결과 재인식**을 위해 USB 초기화와 주소 응답 처리를 고치고 인식이 멎으면 최대 세 번 다시 연결하도록 했습니다. Windows에서 보이는 `RPI-RP2`는 부트로더입니다. 여기에 설치 파일을 복사하지 마세요.
- **일반 DSi 모드**에서도 실행할 수 있도록 DSpico 의존성을 줄였습니다. TWiLight Menu++ 등에서 `roms/dsi_music.nds`를 DSi 모드로 열 수 있습니다. DSpico를 확인하지 못한 환경에서는 USB 메뉴가 숨겨집니다. DS·DS Lite와 DS 모드는 지원하지 않습니다.
- **Windows 앱**은 **Ctrl+L**로 DS형과 넓은 실용형을 전환합니다. 재생바와 음량을 누르거나 끌어 조절하고 자동 또는 75~150% 배율을 선택할 수 있습니다. 음악 폴더 가져오기, 태그 검색·정렬, M3U·M3U8, 선택한 곡만 보내기를 지원합니다.
- **Folder Sky, Soda Beach, Orbit Black**이 추가되어 총 17개 테마가 있습니다. PC에서는 선택 즉시 테마가 바뀝니다. 연결 상태와 오디오 장치 선택도 같은 테마로 표시합니다.
- **아래 화면**은 터치와 무선 통신이 겹칠 때 깜빡임을 줄이도록 화면을 갱신하는 방식을 바꿨습니다.

기존 사용자는 설정과 Wi-Fi 등록 정보를 남기고 ROM과 새 테마 폴더 3개(`folder`, `soda`, `orbit`)를 갱신하세요. 원격 재생 위치와 음량을 정확하게 지정하려면 Windows 앱도 함께 갱신하세요. 실시간 USB 입력은 탐색할 수 없습니다.

**검증 범위**는 PC·호스트 시험과 melonDS입니다. 실제 DSi에서의 USB 인식과 양방향 청음, Wi-Fi 접속, 런처별 호환성, 터치 깜빡임 재발 여부는 확인이 필요합니다. 문제를 제보할 때는 기종과 실행 환경, 버전, 재현 순서와 화면 문구를 함께 알려주세요.

**알려진 문제**　CPU와 디스크가 매우 바쁜 PC에서는 수천 곡을 추가하거나 앱을 다시 열 때 목록이 몇 초 늦게 표시될 수 있습니다. 큰 목록을 정렬할 때는 곡 정보를 다 읽을 때까지 잠시 기다려 주세요.

## What's new

- **USB audio is now in PC Link.** With a recognized DSpico, press **X → Y → Y** in the file list. Pick the direction with ↑↓, press **A** and attach the USB data cable when prompted. Press **B** and wait for confirmation before unplugging. There is no startup timer.
- Updated USB initialization, address handling and late connection recovery, with up to three reattachment attempts. `RPI-RP2` is the bootloader. Do not copy the player to it.
- Experimental support for other DSi-mode launch environments, including TWiLight Menu++. Run `roms/dsi_music.nds` in DSi mode. USB audio is only offered when a DSpico is identified. DS mode and DS/DS Lite remain unsupported.
- **Ctrl+L** switches between dual-screen and library layouts on Windows. Click or drag to seek and adjust volume. Choose automatic sizing or 75–150% zoom. Import folders and playlists, search and sort by tags, save M3U8 and send selected tracks over Wi-Fi.
- **Folder Sky, Soda Beach and Orbit Black** bring the total to 17 themes. Selecting a PC theme applies it immediately. The new device pages follow the same skin. Handheld screen updates have been revised to reduce touch flicker during wireless use.

Keep existing settings and pairing files. Update the ROM, the `folder`, `soda` and `orbit` theme folders and the PC app together for precise Wi-Fi seeking and volume. Live USB input cannot be scrubbed.

**Known issue.** On a PC under heavy CPU or disk load, adding or reopening a library with thousands of tracks may take a few seconds. Let the app finish reading tags before sorting a large collection.

**Public alpha.** Tested on the host and in melonDS. Physical USB recognition and audio, Wi-Fi association, individual launchers and touch flicker still need hardware checks. Please include console model, launcher, version, steps and on-screen messages when reporting a problem.

Xvid·DivX는 PC에서 변환해 주세요. 선택 기능인 PC 변환에만 Python 3.12 x64와 `PC/Install-Converter.cmd` 설치가 필요합니다. / Convert Xvid or DivX on the PC first. Only optional media conversion needs Python 3.12 x64 and a one-time online run of `PC/Install-Converter.cmd`.

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
