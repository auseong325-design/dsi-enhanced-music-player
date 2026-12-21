# DSi Music · DSpico USB 오디오

**USB-C 이어폰은 PC에 꽂고 DSpico의 USB 단자는 PC와 연결한다.** DSi의 곡을 PC에서 듣거나 PC 소리를 DSi에서 들을 수 있다. 한 번에 한 방향을 쓴다. 카트리지의 microSD는 PC에 드라이브로 노출되지 않는다.

## 바로 듣기

1. microSD와 카트리지를 PC에 따로 연결했다면 작업을 끝낸 뒤 각각 안전하게 제거하고 케이블을 분리한다. 전원이 꺼진 상태에서 카트리지에 microSD를 넣고 DSi에 장착한다.
2. DSi에서 TWL 모드로 **roms/dsi_music.nds**를 연다. DSpico가 인식되면 USB 선택 화면이 약 1.25초간 나타난다. **SELECT**를 누르면 12초로 늘어난다. 이미 일반 재생에 들어갔다면 **X → Y → Y**로 조작법을 볼 수 있다. USB를 쓰려면 플레이어를 다시 시작한다.
3. 아래 키 조합이나 터치 타일을 약 ¼초간 누른다. 선택한 모드가 열린 뒤 DSpico를 USB 데이터 케이블로 PC에 연결한다. A+R은 곡을 골라 읽기가 끝난 뒤 연결한다.
4. 작은 음량으로 시작한다. 이어폰을 PC에 연결한 뒤 **PC/DSi-Music.exe → 연결(F5) → USB 오디오**에서 출력을 고르고 **PC로 듣기**를 누른다. A+Y에는 이 앱이 필요 없다.

| 시작 키 | 음악과 소리의 방향 | 준비와 조작 |
|---|---|---|
| **A+R** | 카트리지 한 곡 → PC | 본체 SD 없이 사용. 카트리지의 music 폴더에서 시작하며, 없으면 루트가 열린다. MP3 또는 FLAC을 A로 선택한다. 최대 10 MiB다. PC 모니터를 시작한 후 DSi에서 A를 눌러 재생한다. |
| **A+X** | DSi 본체 SD → PC | 본체 SD에 곡을 넣고 평소처럼 재생한다. 여러 곡을 이어 듣거나 재생 목록을 사용할 때 적합하다. 테마와 설정도 본체 SD에서 읽는다. |
| **A+Y** | PC → DSi | Windows 소리 출력에서 **DSi Music Speaker**를 고른다. DSi 스피커 또는 본체의 3.5 mm 이어폰으로 듣는다. 시작 음량은 25%, 위아래로 5%씩 조절하고 A로 음소거한다. |
| **B** 또는 시간 만료 | 일반 재생 | USB를 켜지 않는다. 파일 목록이나 재생 화면에서 **X → Y → A**로 Wi-Fi를 쓸 수 있다. |

| 시작 선택 | A+R로 재생 중 | A+Y로 수신 중 |
|---|---|---|
| ![시작 화면](images/usb-start.png) | ![카트리지 한 곡](images/usb-cart.png) | ![PC에서 DSi로](images/usb-speaker.png) |

세 화면은 가상 DSpico를 연결한 ROM의 모의 실행 예이며 이전 개발판 화면일 수 있다. 실제 DSi와 DSpico에서 찍은 사진이나 전송 시간 측정값이 아니다.

### 카트리지로 한 곡 듣기

- 위아래로 곡을, 좌우로 목록 한 쪽을 이동한다. 터치로 고른 뒤 같은 줄을 다시 누르면 열린다. B는 상위 폴더, 최상위에서는 일반 재생으로 돌아간다. 읽는 중에는 B로 취소할 수 있다.
- 읽기가 끝나면 곡 전체를 메모리에 보관한다. 이 모드에서 A는 재생과 일시 정지, 좌우는 10초 이동, 위아래는 음량, X는 한 곡 반복이다. 원곡에 쓰거나 재생 위치를 저장하지 않는다.
- 한 곡 모드와 스피커 모드에서는 B를 약 0.6초간 눌러 끝낸다. 이미 USB로 전환한 뒤 다른 곡이나 방향을 고르려면 PC에서 소리를 멈추고 케이블을 분리한 뒤 DSi를 다시 켠다. 재생 중 카트리지를 뽑지 않는다.
- 곡이 10 MiB를 넘거나 연속 재생이 필요하면 본체 SD로 옮겨 A+X를 쓴다. 슬롯을 USB와 파일 읽기에 동시에 쓰지 않는다. A+X에서 본체 SD 오류가 나오면 USB를 분리하고 전원을 껐다 켜서 A+R을 고른다.

### Windows 이어폰 모니터

[통합 PC 도구](Desktop.md)는 Windows x64에서 별도 런타임 설치 없이 동작한다. DSi가 보내는 48 kHz, 16비트 스테레오 신호가 **DSi Music USB Audio Lab**이라는 입력으로 보일 수 있다. DS 본체의 마이크와 UI 효과음은 이 신호에 섞지 않는다. DSi의 로컬 재생도 계속된다. 이중으로 들리면 본체의 물리 음량부터 낮춘다.

![PC의 USB 오디오 탭](images/pc-usb.png)

- 이어폰을 PC에 연결해 Windows 출력 목록에 나타나는지 확인한다. 무선 헤드셋, USB DAC, 내장 사운드 출력도 선택할 수 있다. USB-C 아날로그 전용 제품은 PC 단자가 이를 지원해야 한다.
- 모니터는 DSpico 오디오 입력과 직접 고른 출력만 연다. 기본 25%로 시작한다. 시작 전까지 소리를 받지 않고 녹음 파일을 만들지 않는다. 장치 분리 시 다른 마이크나 출력으로 자동 전환하지 않는다.
- 출력을 바꾸려면 **듣기 중지 → PC 출력 선택 → PC로 듣기** 순서로 조작한다. 앱은 Windows의 기본 출력을 변경하지 않는다. A+Y 사용이 끝나면 Windows의 출력을 원래 장치로 바꾼다.

## 연결이 되지 않을 때

| 증상 | 조치 |
|---|---|
| PC에 RPI-RP2가 보인다 | 카트리지만 PC에 연결하면 RP2040 부트로더로 보일 수 있다. 이 드라이브에 ROM이나 앱을 복사하지 않는다. 안전하게 제거한 뒤 DSi에서 통합판을 실행하고 USB 모드를 선택한다. 다른 RP2040이 연결되어도 같은 안내가 나올 수 있다. |
| USB 선택 화면 없이 일반 재생이 열린다 | 통합 ROM, TWL 실행과 DSpico DLDI 적용을 확인한다. 실행할 때 SELECT를 누르고 기다린다. 인식되지 않은 슬롯에는 USB 명령을 보내지 않는다. |
| DSi에서 USB 대기 중이다 | 충전 전용 케이블을 피하고 데이터 통신이 되는 케이블과 PC의 다른 포트를 확인한다. A+R은 읽기 완료 후, A+X는 초기 화면이 열린 뒤 장치가 나타난다. |
| Windows에 연결되었지만 입력이 없다 | A+Y는 출력 장치로만 보인다. A+X 또는 A+R인지, Windows 소리 설정에서 DSi 입력이 활성 상태인지 확인한다. 앱에서 입력을 열 수 없으면 데스크톱 앱의 마이크 액세스 설정과 다른 앱의 독점 점유도 확인한다. |
| 다시 켠 뒤 인식이 안 된다 | PC 모니터를 정지하고 USB를 분리한 상태에서 본체 전원을 완전히 껐다 켠다. [LNH의 USB 예제와 재시작 주의 사항](https://github.com/LNH-team/dspico-usb-examples)을 참고한다. |

![Windows 앱에 RP2040 부트로더 상태를 모의 입력한 예시](images/usb-boot.png)

## 설치와 범위

통합본 `DSi-Music-0.53.0-dev.2.zip`의 **SD** 폴더 안에 있는 **roms**와 **_dsimusic**을 카트리지 microSD 루트에 합치고, **PC** 폴더는 PC에 둔다. 카드 전용 `DSi-Music-0.53.0-dev.2-SD.zip`에서는 두 폴더만 합친다. 0.52 기본 테마를 유지한 경우에는 `roms/dsi_music.nds`만 교체한다. A+X에서 14개 테마를 쓰려면 **_dsimusic/themes**도 본체 SD에 둔다. 파일 테마가 없으면 내장 화면을 쓴다. USB 전용 구판은 보관해도 된다.

이 로컬 시험판은 [DSpico 펌웨어의 USB 장치 명령](https://github.com/LNH-team/dspico-firmware/blob/472c9d8e9957ad18df367f14b9cc337b9b887e65/src/ntrCardRomGameUsb.cpp)을 사용한다. 카트리지 펌웨어 파일은 패키지에 포함하지 않는다. [공식 V1.3 회로도](https://github.com/LNH-team/dspico-hardware/blob/develop/dspico-pcb/docs/v1.3/DSpico-Schematics_V1-3.PDF)는 Micro-USB를 기준으로 한다. 사진의 USB-C 변형에서 이어폰용 5 V 출력과 [USB-C 호스트 역할 감지](https://developerhelp.microchip.com/xwiki/bin/view/applications/usb/typec-features/cc-vconn-signals/) 회로를 확인하지 못했다. **카트리지에 USB-C 이어폰을 직접 꽂아 듣는 기능은 지원하지 않는다.** 실제 DSi와 PC 간의 USB 인식과 청음도 별도 실기 확인이 필요하다.

## English quick start

1. Safely eject any standalone card reader and RP2 boot drive. Disconnect USB, insert the microSD into DSpico, and insert the cartridge with the DSi powered off. From `DSi-Music-0.53.0-dev.2.zip`, merge the `roms/` and `_dsimusic/` folders inside **SD/** into the card root, or use the card-only `DSi-Music-0.53.0-dev.2-SD.zip`. Keep the **PC** folder with **DSi-Music.exe** on the Windows x64 PC.
2. Start **roms/dsi_music.nds** in DSi TWL mode. Hold SELECT during startup to extend the short USB choice to 12 seconds. Hold a tile or button combination for a quarter of a second. Connect the DSpico to the PC with a USB data cable once the mode is ready.
3. **A+R** loads one MP3 or FLAC up to 10 MiB from the cartridge. Select the song with A, wait for loading, then connect. **A+X** plays from the DSi SD and supports playlists. Plug USB-C headphones into the **PC**. Open **DSi-Music.exe → Connect → USB audio**, choose your headphones and press **Monitor on PC**. Press A on the DSi to play. In single-track mode, A pauses, Left/Right seeks, Up/Down adjusts volume and X toggles repeat.
4. **A+Y** makes the DSi an output. Select **DSi Music Speaker** in Windows. Start at low volume. Use Up/Down for volume and A for mute. No monitor app is needed. Hold B to exit either speaker or one-track mode. **B** at startup or a timeout starts normal playback.
5. Only one direction is available at a time. Stop audio, unplug USB and power-cycle the console between modes. If you see **RPI-RP2**, eject it and start the ROM on the DSi first. This local test build does not expose cartridge storage or drive headphones directly. The screenshots come from a simulated DSpico. Live DSi USB audio still needs a hardware test.
