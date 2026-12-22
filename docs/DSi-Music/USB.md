# DSi Music · DSpico USB 오디오

**USB-C 이어폰은 PC에 꽂고 DSpico의 USB 단자는 PC와 연결한다.** DSi의 곡을 PC에서 듣거나 PC 소리를 DSi에서 들을 수 있다. 한 번에 한 방향을 쓴다. 카트리지의 microSD는 PC에 드라이브로 노출되지 않는다.

0.54부터는 일반 **PC 연결** 메뉴에서 USB 오디오를 켠다. 시작할 때 묻는 화면, 대기 시간, 버튼 조합은 없다. 플레이어를 쓰다가 필요할 때 열고, 끝나면 B로 해제한 뒤 같은 메뉴에서 다른 방향을 고를 수 있다.

## 바로 듣기

1. microSD와 카트리지를 PC에 따로 연결했다면 작업을 끝낸 뒤 각각 안전하게 제거하고 케이블을 분리한다. 전원이 꺼진 상태에서 카트리지에 microSD를 넣고 DSi에 장착한다.
2. DSpico에서 DSi(TWL) 모드로 **roms/dsi_music.nds**를 연다. 바로 파일 목록이 열린다.
3. **DSi 소리를 PC로 보내려면 먼저 곡을 재생한다.** 문서나 영상은 닫는다.
4. 파일 목록에서 **X → Y**를 눌러 PC 연결을 연다. DSpico DLDI가 확인되면 아래쪽에 **Y USB**가 보인다. **Y**를 누른다.
5. **↑↓**로 방향을 고르고 **A**를 누른다. 터치로는 줄을 고른 뒤 같은 줄을 한 번 더 누른다. 선택 시간 제한은 없다.
6. **PC 연결을 기다리는 중 · DSpico의 USB 단자를 PC에 연결**이 보이면 USB 데이터 케이블로 PC와 연결한다. 케이블을 늦게 꽂아도 된다.
7. 작은 음량으로 시작한다. DSi 소리를 PC에서 들을 때는 이어폰을 PC에 연결한 뒤 **PC/DSi-Music.exe → 연결(F5) → USB 오디오**에서 출력을 고르고 **PC로 듣기**를 누른다. **연결되면 바로 듣기**가 켜져 있으면(기본값) 앱을 열어 두기만 해도 저절로 시작한다. PC 소리를 DSi로 들을 때는 이 앱이 필요 없다.
8. 끝낼 때는 PC에서 듣기를 멈추고 DSi에서 **B**를 누른다. **USB 해제 중**에는 케이블을 그대로 두고, **해제 완료 · 케이블을 뽑아도 됩니다**가 나오면 케이블을 뽑는다.

| 메뉴 | 음악과 소리의 방향 | 준비와 조작 |
|---|---|---|
| **DSi 소리를 PC로 보내기** · 본체 SD의 곡 | DSi 본체 SD → PC | 재생 중인 곡과 재생 목록을 그대로 보낸다. A 재생·일시 정지, 위아래 음량, 좌우 10초 이동, L·R 이전·다음 곡, Y 본체 소리. |
| **DSi 소리를 PC로 보내기** · 카트리지의 곡 | 카트리지 한 곡 → PC | 재생 중인 한 곡을 메모리에 담은 뒤 그 곡만 반복한다. 최대 10 MiB다. 담는 동안에도 음악은 계속되며 B로 취소한다. A, 위아래, 좌우, Y는 같고 L·R 곡 이동은 없다. |
| **PC 소리를 DSi로 듣기** | PC → DSi | Windows 소리 출력에서 **DSi Music Speaker**를 고른다. DSi 스피커 또는 본체의 3.5 mm 이어폰으로 듣는다. 듣던 음악은 멈춘 자리에서 기다린다. 시작 음량은 25%, 위아래로 5%씩 조절하고 A로 음소거한다. |

| PC 연결의 USB 선택 | 카트리지 곡을 보내는 중 | PC 소리를 받는 중 |
|---|---|---|
| ![USB 방향 선택](images/usb-start.png) | ![카트리지 한 곡](images/usb-cart.png) | ![PC에서 DSi로](images/usb-speaker.png) |

세 화면은 가상 DSpico를 연결한 ROM의 모의 실행 예다. 실제 DSi와 DSpico에서 찍은 사진이나 전송 시간 측정값이 아니다.

**PC 소리의 첫 부분**　PC에서 DSi로 보낼 때 소리를 잠깐 모아서 재생을 시작한다. PC가 전송을 시작하거나 재개하는 시점에 본체 처리까지 늦어지면 앞부분이 최대 약 30 ms 짧아질 수 있다. 화면이 바뀌면서 처음 몇 초간 음이 높아지는 문제를 줄이기 위한 처리다. 짧은 효과음의 첫 순간이 중요하면 USB 연결부터 마치고 PC에서 재생을 시작한다.

### 시작하지 못할 때 메뉴에 나오는 문구

| 문구 | 뜻 |
|---|---|
| 먼저 곡을 재생하세요 | 보낼 곡이 없다. 곡을 연 뒤 다시 고른다. |
| 문서·영상을 닫고 시작하세요 | 독서나 동영상 화면이 소리를 쓰고 있다. |
| 소리 출력을 넘길 수 없습니다 | 다른 출력 방식이 사용 중이다. 일반 재생 화면으로 돌아가 다시 시도한다. |
| 카트리지 곡은 10 MiB까지 | 곡이 너무 크다. 본체 SD로 옮기거나 더 작은 파일을 쓴다. |
| 메모리가 부족합니다 | 곡을 담을 메모리가 없다. 더 작은 곡을 쓰거나 플레이어를 다시 실행한다. |
| DSpico가 응답하지 않습니다 | 카트리지가 USB 명령에 답하지 않는다. 장착 상태를 확인한다. |

| 파일이 너무 클 때 | 안전하게 분리할 때 |
| --- | --- |
| ![카트리지에서 10 MiB를 넘는 곡 선택](images/usb-busy.png) | ![본체의 USB 해제 완료 표시](images/usb-released.png) |

### 세션 중 주의

- USB를 쓰는 동안에는 PC 연결 화면이 그대로 남는다. 보내기 모드의 재생 조작은 이 화면에서 한다. 위쪽 상태 표시줄에는 `USB 48k`, `USB PC` 같은 상태가 나온다.
- 해제할 때까지 카트리지의 파일을 열지 않고, 카트리지에 있는 설정과 재생 위치도 저장하지 않는다. 해제하면 다시 저장한다. 본체 SD의 음악과 설정은 영향을 받지 않는다.
- 카드에서 곡을 담는 동안 카트리지를 뽑지 않는다. 세션 중에도 카트리지를 빼지 않는다.
- 방향을 바꾸려면 B로 해제하고 **해제 완료**를 본 뒤 다른 줄을 고른다. 전원을 껐다 켤 필요는 없다.
- Wi-Fi와 함께 쓰지 않는다. USB를 해제한 뒤 Y로 Wi-Fi 화면에 돌아간다.

### Windows 이어폰 모니터

[통합 PC 도구](Desktop.md)는 Windows x64에서 별도 런타임 설치 없이 동작한다. DSi가 보내는 48 kHz, 16비트 스테레오 신호가 **DSi Music USB Audio Lab**이라는 입력으로 보일 수 있다. DS 본체의 마이크와 UI 효과음은 이 신호에 섞지 않는다. 보내는 동안 본체는 소리를 내지 않는다. 본체에서도 함께 들으려면 **Y 본체 소리**를 누른다. 이때는 두 소리가 조금 어긋나 들린다.

![PC의 USB 오디오 탭](images/pc-usb.png)

- 이어폰을 PC에 연결해 Windows 출력 목록에 나타나는지 확인한다. 무선 헤드셋, USB DAC, 내장 사운드 출력도 선택할 수 있다. USB-C 아날로그 전용 제품은 PC 단자가 이를 지원해야 한다.
- 모니터는 DSpico 오디오 입력과 직접 고른 출력만 연다. 기본 25%로 시작한다. 시작 전까지 소리를 받지 않고 녹음 파일을 만들지 않는다. 장치 분리 시 다른 마이크나 출력으로 자동 전환하지 않는다.
- 출력을 바꾸려면 **듣기 중지 → PC 출력 선택 → PC로 듣기** 순서로 조작한다. 앱은 Windows의 기본 출력을 변경하지 않는다. PC 소리를 DSi로 듣는 사용이 끝나면 Windows의 출력을 원래 장치로 바꾼다.
- **연결되면 바로 듣기**는 처음부터 켜져 있다. DSi 입력이 나타나면 마지막으로 고른 출력, 고른 적이 없으면 Windows의 기본 출력으로 듣기를 시작한다. 단추를 눌러 끌 수 있다. **듣기 중지**를 누르면 다음에 다시 연결할 때까지 저절로 시작하지 않는다.
- 듣는 동안 **지연 약 … ms**가 보인다. USB와 Windows의 버퍼에 쌓인 양으로 계산한 값이며 출력 장치 자체의 지연은 빠져 있다. 블루투스 이어폰은 보통 100 ms 이상이 더해지므로 지연이 거슬리면 유선 이어폰을 쓴다.
- PC 앱의 재생바는 USB 실시간 입력에서 탐색하지 않는다. 음량만 조절한다.

## 연결이 되지 않을 때

| 증상 | 조치 |
|---|---|
| PC 연결 화면에 **Y USB**가 없다 | DSpico에서 DSi 모드로 실행했는지 확인한다. USB 메뉴는 DSpico DLDI로 실행했을 때만 보인다. TWiLight Menu++ 등 다른 런처나 본체 SD에서 실행하면 숨겨진다. 이 경우에도 음악·독서·Wi-Fi는 쓸 수 있다. |
| **PC 연결을 기다리는 중** | 충전 전용 케이블을 피하고 데이터 통신이 되는 케이블과 PC의 다른 포트를 확인한다. |
| **PC에 다시 연결하는 중 · 자동 재시도 n / 3** | 인식이 멈추면 플레이어가 최대 세 번 저절로 다시 연결한다. 그대로 기다린다. |
| **PC가 인식하지 못했습니다** | 세 번 모두 실패했다. 케이블을 뽑았다 다시 꽂거나 다른 USB 단자와 데이터 케이블을 쓴다. |
| **PC 절전 또는 케이블 분리** | PC를 깨우거나 케이블을 다시 꽂으면 이어진다. |
| Windows에 연결되었지만 입력이 없다 | PC 소리를 DSi로 듣는 방향은 출력 장치로만 보인다. 보내기 방향인지, Windows 소리 설정에서 DSi 입력이 활성 상태인지 확인한다. 앱에서 입력을 열 수 없으면 데스크톱 앱의 마이크 액세스 설정과 다른 앱의 독점 점유도 확인한다. |
| **USB 연결이 끊겼습니다** | A로 같은 방향을 다시 시도하거나 B로 해제한다. 해제 전까지 카트리지 파일은 쉰다. **본체 타이머가 사용 중**은 Wi-Fi를 쓴 뒤 나올 수 있다. B로 해제하고 플레이어를 다시 실행한다. |
| **USB를 더 시작할 수 없습니다** | DSpico 펌웨어는 전원을 켠 뒤 USB를 세 번까지만 시작할 수 있다. 플레이어를 다시 실행할 때마다 한 번씩 쓴다. **B**로 해제하고 케이블을 뽑은 다음 본체 전원을 껐다 켠다. 플레이어를 끄지 않고 방향만 바꾸는 것은 횟수에 들지 않는다. 다른 USB 홈브루도 같은 횟수를 쓰지만 플레이어는 이를 알 수 없다. 그런 프로그램을 쓴 뒤에는 먼저 전원을 껐다 켠다. |
| **카트리지가 응답하지 않습니다** | **USB 케이블을 먼저 뽑고** 본체 전원을 껐다 켠다. 케이블이 꽂혀 있으면 카트리지의 전원이 남아 멈춘 상태가 이어질 수 있다. 그때까지 본체 SD 음악은 계속 들을 수 있다. [LNH의 USB 예제와 재시작 주의 사항](https://github.com/LNH-team/dspico-usb-examples)도 참고한다. |
| 카트리지의 파일이 모두 **?**로 보인다 | alpha.2 이하에서 USB 연결이 실패한 뒤 생길 수 있다. 본체 전원을 끄고 케이블을 뽑은 뒤 다시 켜면 돌아온다. 파일을 옮기거나 지우지 말고, 다시 켠 뒤에도 이상하면 PC에서 microSD를 백업하고 오류 검사를 한다. 지금은 카드를 다시 읽어 같은 카드인지 확인한 뒤에만 파일 목록을 돌려준다. |
| PC에 RPI-RP2가 보인다 | DSpico의 RP2040 부트로더다. 카트리지만 PC에 연결하면 이렇게 보일 수 있다. 이 드라이브에 ROM이나 앱을 복사하지 않는다. 안전하게 제거하고 케이블을 분리한 뒤 DSi에서 플레이어를 실행하고 USB를 선택한다. 다른 RP2040이 연결되어도 같은 안내가 나올 수 있다. |

![Windows 앱에 RP2040 부트로더 상태를 모의 입력한 예시](images/usb-boot.png)

## 설치와 범위

통합본 `DSi-Music-0.54.0-alpha.10.zip`의 **SD** 폴더 안에 있는 **roms**와 **_dsimusic**을 카트리지 microSD 루트에 합치고, **PC** 폴더는 PC에 둔다. 카드 전용 `DSi-Music-0.54.0-alpha.10-SD.zip`에서는 두 폴더만 합친다. 0.53에서 갱신할 때는 `roms/dsi_music.nds`를 바꾸고 새 테마 폴더 `folder`, `soda`, `orbit`, `ipod`, `itunes`, `classicamp`, `luna`, `diner`를 추가한다. 플레이어는 실행한 카드에서 설정과 테마를 읽으므로 DSpico에서 실행한다면 `_dsimusic/`을 카트리지 microSD에 둔다. 테마 파일이 없으면 내장 화면을 쓴다. USB 전용 구판은 보관해도 된다.

이 시험판은 [DSpico 펌웨어의 USB 장치 명령](https://github.com/LNH-team/dspico-firmware/blob/472c9d8e9957ad18df367f14b9cc337b9b887e65/src/ntrCardRomGameUsb.cpp)을 사용한다. 카트리지 펌웨어 파일은 패키지에 포함하지 않는다. [공식 V1.3 회로도](https://github.com/LNH-team/dspico-hardware/blob/develop/dspico-pcb/docs/v1.3/DSpico-Schematics_V1-3.PDF)는 Micro-USB를 기준으로 한다. USB-C 변형판의 커넥터 모양만으로는 5 V 공급과 [USB-C 역할 감지](https://developerhelp.microchip.com/xwiki/bin/view/applications/usb/typec-features/cc-vconn-signals/) 회로 유무를 판단할 수 없다. **카트리지에 USB-C 이어폰을 직접 꽂아 듣는 기능과 USB 저장 장치 기능은 지원하지 않는다.**

**alpha.2에서 연결되지 않던 이유**　alpha.2는 실제 DSpico에서 연결되지 않았다. 두 방향 모두 **카트리지가 응답하지 않았습니다**가 나오고 Windows에는 인식 실패가 표시됐으며, 이후 카트리지의 파일을 읽지 못했다. 카트리지는 명령 하나를 처리하는 동안 다음 명령을 하나까지만 기다리게 할 수 있다. alpha.2는 USB를 시작한 직후 명령을 너무 빨리 이어 보내서 일부가 사라졌다. 또 Windows가 장치를 인식할 때 읽는 100바이트짜리 구성 정보를 한 번에 넘겼는데, 펌웨어는 이 통로로 한 번에 64바이트까지만 보내므로 인식이 끝나지 않았다. 이제 구성 정보를 나누어 보내고 명령마다 처리 시간을 두며, 해제할 때 카트리지를 끄는 대신 연결만 내린다. 파일을 다시 열기 전에 카트리지 번호와 카드 내용을 확인한다.

**확인한 것**　실제 DSpico에서 PC와 양방향으로 소리를 주고받았고, iPad에서는 iPad 소리를 DSi로 듣는 방향이 동작했다. iPad에는 듣기용 앱이 없어 반대 방향은 쓰지 못한다.

**PC로 듣기의 지연**　펌웨어의 처리 시간을 흉내 낸 모의 연결에서 DSi의 소리가 PC 출력에 닿기까지 평균 약 113 ms였고, 지금은 약 61 ms다. Windows가 더 짧은 주기를 허용하는 출력에서는 약 46 ms까지 줄었다. USB로 보내는 묶음과 PC의 출력 대기열이 함께 필요해 0으로 만들 수는 없다. 실제 기기의 새 지연은 아직 재지 못했다. 본체 소리 끄기와 바로 듣기도 실제 기기에서 확인이 남아 있다.

문제를 제보할 때 본체·카트리지 모델과 실행 방법, 연결한 시점, 본체와 Windows에 나온 문구를 함께 적어 주세요.

## English quick start

1. Back up the microSD first. From `DSi-Music-0.54.0-alpha.10.zip`, merge the `roms/` and `_dsimusic/` folders inside **SD/** into the card root, or use the card-only `DSi-Music-0.54.0-alpha.10-SD.zip`. When updating from 0.53, also add the `folder`, `soda`, `orbit`, `ipod`, `itunes`, `classicamp`, `luna` and `diner` theme folders. Keep the **PC** folder with **DSi-Music.exe** on the Windows x64 PC. Eject the card and any RP2 boot drive, disconnect USB, then fit the microSD in DSpico and insert the cartridge while the DSi is off.
2. Start **roms/dsi_music.nds** from the DSpico in DSi (TWL) mode. The file list opens right away. There is no USB question, timer or button chord at launch.
3. To send DSi sound to the PC, start a track first and close any document or video. Press **X → Y** in Files to open PC Link. **Y USB** appears only when the DSpico DLDI is identified. Press **Y**, choose a direction with **↑↓** and press **A**. When the DSi shows **Waiting for the PC**, connect the DSpico to the PC with a USB data cable.
4. **Send DSi sound to the PC** keeps an internal SD queue playing, with L and R to skip. A cartridge track is buffered in memory first, up to 10 MiB, and repeats. Music keeps playing while it loads and B cancels. Plug USB-C headphones into the **PC**. Open **DSi-Music.exe → Connect → USB audio**, choose your headphones and press **Monitor on PC**. **Play on connect** is on by default, so the app starts by itself when the DSi appears. On the DSi, A plays or pauses, Up/Down adjusts volume and Left/Right seeks ten seconds. The console stays quiet while it sends. Press **Y** to hear it there as well.
5. **Play PC sound on the DSi** makes the DSi an output. Select **DSi Music Speaker** in Windows. Your music waits where it stopped. Volume starts at 25%. Use Up/Down for volume and A for mute. No monitor app is needed.
6. To finish, stop audio on the PC and press **B**. Keep the cable in during **Releasing USB** and unplug after **Released. Safe to unplug.** You can then choose the other direction without a power cycle. Cartridge files are not opened and settings stored on the cartridge are not saved until you release.
7. The player retries recognition up to three times. If **The PC did not recognize it** appears, replug the cable or try another port and data cable. After **USB session lost**, A retries and B releases. If **A console timer is in use** appears after Wi-Fi, release and relaunch the player. If **The cartridge is silent** appears, unplug the USB cable first, then turn the console off and on. The DSpico firmware can start USB three times per power-on, once for each launch of the player. After that, **No more USB starts** asks for the same power cycle. Switching direction without leaving the player does not count. Other USB homebrew uses up the same starts without the player knowing, so power-cycle after running any. Wi-Fi and USB audio are not used together.
8. If you see **RPI-RP2**, it is the DSpico bootloader. Copy nothing to it, eject it and start the ROM on the DSi first. This build does not expose cartridge storage or drive headphones directly. The screenshots come from a simulated DSpico. Audio in both directions is confirmed on a real DSpico with a PC, and from an iPad to the DSi.

When streaming PC sound to the DSi, a delayed start or resume can trim roughly the first 30 ms of incoming audio. This avoids a pitch rise while the playback clock settles. For short sounds, connect the USB session before starting playback on the PC.

Alpha.2 did not connect on a physical DSpico. Both directions ended in **The cartridge did not answer**, Windows reported a recognition failure and cartridge files could not be read until a power cycle. The cartridge can hold only one more command while it handles the current one, and alpha.2 sent commands too quickly right after starting USB. It also handed over the 100-byte configuration Windows reads as one transfer, while the firmware sends at most 64 bytes at a time on that channel, so recognition could not finish. The player now splits it into packets, waits for each command, keeps the controller running when you release USB and compares the cartridge and card before it opens files again.

**Delay when listening on the PC.** On a simulated link that follows the firmware timing, sound reached the PC output after about 113 ms before and about 61 ms now. Outputs that allow shorter periods came down to about 46 ms. Some buffering is always needed. The app shows an estimate while it plays, without the delay of the output device itself. Bluetooth headphones usually add 100 ms or more, so use a wired pair if the delay bothers you. The new delay, the quiet console speaker and automatic start have not been checked on hardware yet.
