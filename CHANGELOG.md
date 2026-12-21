# DSi Music 0.53.0-dev

**DSi와 PC가 같은 플레이어를 씁니다.** 카세트 데크, 미니디스크, 반투명 CD 플레이어에서 따온 14가지 테마를 본체와 Windows에서 고를 수 있습니다. 미리 들어 보고 싶은 분은 `Theme-Gallery.html`을 내려받아 열어 보세요.

[화면과 설치 방법](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev/README.md) · [Screenshots and setup in English](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev/README.en.md)

## 달라진 점

- 본체용 파일이 `dsi_music.nds` 하나로 합쳐졌습니다. 일반 재생에서 X → Y로 PC 연결을 열고, DSpico 시작 화면에서 USB 오디오 방향을 고를 수 있습니다.
- Windows 앱 하나에 음악 재생, 보내기, 받기, 변환, 연결과 테마가 모였습니다. 언어와 미니 모드 단추, 최소화·최대화·복원·닫기 모양이 스킨에 맞춰 달라집니다.
- 테마를 한 번 눌러 미리 보고 두 번 눌러 적용하세요. Wi-Fi 연결 중에는 본체로 보내거나 본체에서 가져올 수 있습니다. Ctrl+M으로 미니 플레이어에서 원래 창으로 돌아갑니다.
- 플레이어 아이콘과 한글 글꼴을 새로 만들었습니다. 새 PDF와 지면 보기 예제를 포함한 파일 15개로 음악을 들으며 사진·전자책·문서를 여는 방법을 익힐 수 있습니다.

## 설치 파일 고르기

| 원하는 구성 / Package | 파일 / File |
|---|---|
| Windows x64 + DSi | `DSi-Music-0.53.0-dev.zip` |
| 본체 전용 / Handheld only | `DSi-Music-0.53.0-dev-SD.zip` |
| 선택 예제 / Optional samples | `DSi-Music-0.53.0-dev-Samples.zip` |
| 테마와 효과음 / Offline gallery | `Theme-Gallery.html` |
| 무결성 확인 / Checksums | `SHA256SUMS.txt` |

카드를 백업하고 통합판의 `SD/` 안이나 본체 전용 ZIP 최상위에 있는 `roms/`, `_dsimusic/` 두 폴더를 카드 루트에 합칩니다. 기본 테마 14개를 유지한 0.52 사용자는 `roms/dsi_music.nds`만 교체하세요. 설정과 Wi-Fi 등록 정보는 그대로 두세요. 펌웨어를 바꿀 필요가 없습니다. Windows 앱은 서명되지 않은 시험판입니다. 위 설치 안내에 파일 확인 방법을 적었습니다.

**확인 범위** · FAT32 카드 설치 후 파일을 다시 읽어 대조했습니다. Windows 재생·변환, 가상 카드 양쪽의 실행과 모의 통신을 시험했습니다. 실기 부팅, 무선 접속과 USB 청음은 확인 전입니다. USB-C 이어폰은 PC에 연결하세요.

[한국어 시작 안내](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev/distribution/QuickStart.ko.md) · [제작자와 고지](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev/distribution/CREDITS.md)

## English

**One player for the DSi, one companion for Windows.** Browse 14 matching skins, preview their sounds, transfer files over local Wi-Fi and choose either direction for DSpico USB audio. The PC title bar follows each skin. Ctrl+M switches to a mini player and restores the previous window. The handheld has a new animated launcher icon and two new bitmap fonts.

1. Back up the FAT32 card. Copy `roms/` and `_dsimusic/` from inside `SD/` in the combined ZIP, or from the root of the SD ZIP. With all 14 standard v0.52 skins installed, replace only `roms/dsi_music.nds`. Keep your settings and pairing. No firmware update is needed.
2. Launch `roms/dsi_music.nds` in TWL mode. Press B at the DSpico prompt for normal playback. Run `PC/DSi-Music.exe` on Windows x64 and click **English** in its title bar.
3. Try the optional 15 samples or open `Theme-Gallery.html` offline. Lower the volume before playing test clips.

The Windows executable is unsigned. See the setup guide for checksum instructions. This preview was installed and read back on a physical card. Windows playback, conversion, both virtual storage paths and simulated links were tested. Console boot, wireless association and listening over a real DSpico still need verification. Connect USB-C headphones to the PC.

[English quick start](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev/distribution/QuickStart.en.md) · [Credits and component notices](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev/distribution/CREDITS.md)
