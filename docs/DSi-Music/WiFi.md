# DSi Fliptune · Wi-Fi로 PC에 연결하기

[홈](../../README.ko.md) · [음악과 설정](Guide.md) · [Windows](Desktop.md) · [English](#english-quick-start)

카드를 처음 한 번 PC에 등록하면, 다음부터는 DSi에서 Wi-Fi를 열어 파일을 주고받거나 PC에서 재생을 조작할 수 있습니다. PC 도구는 Windows x64용이며 필요한 .NET 실행 환경이 포함되어 있습니다. Wi-Fi 연결과 파일 송수신에는 별도 설치가 필요 없습니다.

**설치와 카드 등록을 마쳤다면 2번부터 시작하세요.** DSi의 공유기 등록과 PC의 카드 등록은 각각 한 번씩 합니다. 카트리지 펌웨어를 바꿀 필요가 없습니다.

## 1. 처음 설치할 때

1. 통합본 `DSi-Music-1.0.0.zip`의 `SD/` 안에 있는 `roms/`와 `_dsimusic/`를 카드 루트에 합칩니다. 카드 전용 `DSi-Music-1.0.0-SD.zip`을 받았다면 같은 두 폴더를 합칩니다. 0.53에서 갱신한다면 `roms/dsi_music.nds`를 바꾸고 새 테마 폴더 `folder`, `soda`, `orbit`, `ipod`, `itunes`, `classicamp`, `luna`, `diner`를 추가합니다. 이전 판에서 등록한 카드와 PC는 같은 계정에서 그대로 연결합니다.
2. 처음 등록하는 PC에서는 `PC/DSi-Music.exe`를 열고 **연결(F5) → Wi-Fi 연결 → SD 등록 · 확인**에서 플레이어를 설치한 FAT32 이동식 카드의 루트를 선택합니다. DSpico라면 microSD를 리더에 꽂습니다. `RPI-RP2`는 DSpico의 부트로더 드라이브이므로 선택하거나 파일을 복사하지 않습니다.
3. 등록 완료 후 안전하게 제거하고 DSi에 넣습니다. 플레이어는 자신을 실행한 저장 장치에서 설정과 테마를 읽습니다. 본체 SD의 홈브루 메뉴에서 실행하면 본체 SD(`sd:/`)를, 카트리지에서 실행하면 카트리지(`fat:/`)를 먼저 쓰고, 열 수 없을 때만 다른 쪽을 씁니다. 두 카드가 모두 있다면 플레이어를 실행하는 카드에 등록해야 합니다.

PC 앱과 본체는 함께 갱신하는 것을 권장합니다. 새 PC 앱은 0.53 본체와도 연결되지만, 재생바와 음량을 끌면 10초 이동과 한 단계 음량 조절을 반복해 따라갑니다. 본체가 0.54 이후이면 원하는 위치와 음량으로 바로 옮깁니다. 서랍을 주고받거나 [PC와 맞추기](#pc와-맞추기)와 [PC 리모컨](#pc-리모컨)을 쓰려면 양쪽 모두 1.0 이상이어야 합니다. 0.52 Wi-Fi 전용판과 연결하면 테마 동기화는 꺼집니다.

## 2. DSi에서 공유기 등록

- 공유기의 **2.4 GHz · WPA2-PSK(AES)** 망과 같은 사설망에 PC를 연결합니다. PC는 같은 공유기의 LAN 단자에 연결해도 됩니다. DHCP가 필요합니다. 게스트망과 기기 간 통신 차단 설정은 피하세요.
- DSi 본체 설정에서 **인터넷 → 접속 설정 → 고급 설정 → 비어 있는 접속 4·5·6 중 하나 → WPS → 버튼 방식**을 선택합니다. 화면 안내에 따라 공유기의 WPS 버튼을 누르고 본체에서 접속을 시험합니다. 이미 등록되어 있으면 다시 할 필요가 없습니다. [Nintendo DSi 설명서의 고급 설정과 WPS 절차](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/DSi_English?_a=DATAg1AAZAA0#page=42)
- WPS는 공유기 정보를 본체에 저장하는 절차입니다. 플레이어는 저장된 WPA2-AES 설정으로 접속합니다. WPS와 수동 등록으로 저장된 같은 설정은 구분할 수 없습니다. 플레이어에서 공유기 암호나 WPS PIN을 입력하지 않습니다.
- 일반 접속 1~3, WEP, 개방망, TKIP, WPA1을 사용하지 않습니다. WPA3 전용 망에서는 연결할 수 없습니다. 혼합 모드에서 인증이 실패하면 별도의 WPA2-AES 망을 확인하세요.
- 공유기가 없다면 PC에서 [Windows 모바일 핫스팟](https://support.microsoft.com/en-us/windows/experience/connectivity-networking/use-your-windows-device-as-a-mobile-hotspot)을 열 수 있습니다. 2.4 GHz와 WPA2-AES를 지원하는 경우에만 사용합니다. WPS가 없는 핫스팟은 DSi 고급 설정에서 검색해 본체에 직접 등록합니다.

## 3. 연결하기

1. Windows에서 **연결 → Wi-Fi 연결 → 새로고침**을 누릅니다. 같은 공유기에 연결된 PC 주소를 골라 **대기 시작**을 누릅니다. 주소가 없으면 Wi-Fi 또는 모바일 핫스팟 설정을 확인합니다. 방화벽에서 묻는 경우 신뢰하는 개인 네트워크만 허용하세요. 공유기의 포트 포워딩은 필요하지 않습니다.
2. DSi에서 **`roms/dsi_music.nds`를 DSi(TWL) 모드로 실행**합니다. DSpico와 TWiLight Menu++ 등 DSi 모드 런처에서 쓸 수 있으며 DS 모드는 지원하지 않습니다. 로고가 잠깐 나온 뒤 파일 목록이 열립니다. 파일 목록이나 재생 화면에서 **X → Y → A**를 차례로 누릅니다. X 메뉴 위의 **Y PC 연결**을 터치해도 됩니다. 여러 망이 보이면 좌우로 고르고 A로 확정합니다.
3. 자동 검색 후 위쪽에 TLS 1.2가 표시되면 PC에서 보낼 파일을 고르거나 카드 목록을 엽니다. 닫을 때는 DSi에서 **B**, PC에서 **대기 중지**를 누릅니다. PC는 중지할 때까지 다음 연결을 기다립니다.

| X 메뉴 | Wi-Fi 시작 화면 |
|---|---|
| ![메뉴 위쪽의 PC 연결 단추](images/wifi-menu.png) | ![연결 안내와 A 단추](images/wifi-panel.png) |

연결되면 PC 상단의 Wi-Fi 표시등이 켜집니다. **파일 보내기**, **본체 둘러보기**, **테마 맞추기** 중에서 고르세요. 아래 화면의 주소와 곡은 설명용 예시입니다.

![Windows에서 DSi와 연결된 화면](images/pc-linked.png)

**자동 검색이 안 될 때** DSi의 ‘등록된 PC 찾는 중’ 화면에서 Y를 눌러 PC에 표시된 사설 IPv4 주소를 직접 입력합니다. 좌우로 자리를 선택하고 상하로 값을 바꿉니다. L과 R은 10씩 조절합니다. A로 연결하고 Y로 자동 검색에 돌아갑니다. 자신의 주소, 공인 IP, 다른 서브넷과 브로드캐스트 주소는 거부합니다.

## 4. 파일과 음악

![가상의 곡과 주소를 사용한 Windows 받기 탭 예시](images/wifi-pc.png)

| 하고 싶은 일 | 사용법 |
|---|---|
| PC → DSi | **보내기**에 파일을 끌어 놓거나 여러 파일을 추가합니다. 자동 분류 또는 보낼 폴더를 선택하고 **모두 보내기**나 **선택 보내기**를 누릅니다. |
| DSi → PC | **받기**에서 폴더를 두 번 눌러 열고 파일을 선택합니다. 여러 파일은 Ctrl이나 Shift로 선택합니다. **선택 받기**를 누르면 기본적으로 사용자 폴더 아래 `Downloads/DSi Music/`에 저장합니다. **바꾸기**로 저장할 곳을 지정할 수 있습니다. |
| PC에서 곡 선택 | **받기**에서 MP3 또는 FLAC 한 곡을 골라 **DSi에서 재생**을 누릅니다. 여러 곡은 **대기열 추가**를 사용합니다. 새로 보낸 곡도 선택할 수 있습니다. |
| PC에서 조작 | DS형의 아래 화면이나 실용형의 **재생 기기**에서 **Wi-Fi**를 고릅니다. 현재 곡과 진행 시간을 보면서 이전·다음 곡, 재생·일시 정지, 앞뒤 10초, 음량, 음소거, 반복, 셔플을 조작합니다. 재생바와 음량 막대를 누르거나 끌면 0.54 이후 본체는 그 위치와 음량으로 바로 옮기고, 0.53 본체는 10초·한 단계씩 따라갑니다. 소리는 DSi에서 납니다. |
| 테마 맞추기 | [PC 도구](Desktop.md)의 **테마(F6)**에서 **DSi에 적용**을 누르거나 **DSi에서 가져오기**로 현재 본체 테마를 PC에도 씁니다. 0.52 Wi-Fi판은 테마 전환을 지원하지 않습니다. 새 테마를 본체에 적용하려면 먼저 본체를 갱신하고 `_dsimusic/themes/`에 `folder`, `soda`, `orbit`, `ipod`, `itunes`, `classicamp`, `luna`, `diner`를 복사합니다. |
| DSi에서 조작 | 연결 중 A로 재생·일시 정지, L/R로 이전·다음 곡을 선택합니다. 파일 전송 중에는 A 또는 X로 취소하고 B로 연결을 닫습니다. PC에서 듣는 노래는 **X PC 리모컨**으로 조작합니다. |

- 공유되는 카드 폴더는 루트의 `music`, `photo`, `video`, `books`, `documents`, `inbox`입니다. 기존 하위 폴더도 열어 받을 수 있습니다. PC에서 보낼 때는 선택한 폴더 바로 아래에 새 파일을 만듭니다. 해당 폴더가 없으면 만듭니다. 자동 분류에서 모르는 확장자는 `inbox`로 갑니다.
- 1.0부터는 카드의 [`Drawer`](Drawer.md) 폴더도 열립니다. 받으면 PC에도 같은 폴더 모양으로 저장되고, 백업한 메모와 그림을 보내면 원래 달의 폴더로 들어갑니다. 이미 있는 달에 메모만 보내면 그때 듣던 노래의 기록은 옮겨지지 않습니다. 기록까지 되돌리려면 카드를 PC에 꽂고 [F7 · 서랍의 복원](Desktop.md#서랍)을 쓰세요. 휴지통은 공유하지 않습니다.
- LRC 가사와 음악은 파일명을 맞춰 함께 보냅니다. 사진과 같은 이름의 DSPG를 함께 선택하면 둘 다 `photo`로, PDF와 DSPG는 기본적으로 `books`로 보냅니다. 폴더 분류는 파일 확장자 기준입니다. 전송 중에 코덱을 변환하지 않습니다.
- 한 파일은 **2 GiB 미만**, 예약은 최대 512개입니다. 파일명은 UTF-8 240바이트, 카드 상대 경로는 460바이트까지입니다. 점으로 시작하는 이름과 Windows 예약 이름 등은 제외합니다.
- 전송하는 동안 음악이 잠시 멈추고, 전송 전 재생하던 곡은 다시 이어집니다. 양방향 모두 길이와 SHA-256을 검사합니다. 같은 이름은 덮어쓰지 않으며 PC에서 완료·실패 결과를 확인합니다. 전송 취소는 남은 대기열도 비웁니다. 중단된 파일은 처음부터 다시 보냅니다. 맞추기로 보내던 파일만 끊긴 곳부터 이어집니다.
- 카드를 꺼내거나 전원을 끄기 전에 전송이 끝났는지 확인하세요. 갑작스러운 전원 차단으로 `_dsimusic/wifi/`에 `.part` 파일이 남을 수 있습니다. 이름이 16자리인 것은 맞추기가 다음에 이어받을 파일이며 여덟 개까지만 둡니다. 기기를 끄고 카드를 백업한 뒤 미완료 파일인지 확인하세요. `pairing.dat`와 `random.dat`는 보존합니다.

![전송 중에는 창 아래에 진행률과 속도가 표시됩니다](images/pc-transfer.png)

### PC와 맞추기

PC 앱의 **연결(F5) → 맞추기**는 카드와 PC에서 달라진 것만 옮깁니다. 카드를 PC에 꽂아도 되고, Wi-Fi로 연결한 채로도 됩니다. 화면 설명은 [Windows 설명서](Desktop.md#맞추기)에 있습니다.

| 줄 | 하는 일 |
|---|---|
| **음악** | 고른 폴더와 재생 목록을 카드의 `music/`에 같은 모양으로 둡니다. 새 곡과 바뀐 곡만 보내고, 끊기면 다음에 이어서 합니다. |
| **이어 듣기** | PC에서 듣던 노래와 위치를 DSi로 넘기거나, DSi에서 듣던 곳부터 PC에서 듣습니다. |
| **서랍** | 새로 쓴 메모와 그림, 녹음만 PC로 복사합니다. |
| **들은 노래** | DSi와 PC에서 들은 횟수를 합칩니다. |

PC에서 넘긴 노래는 DSi의 Wi-Fi 화면에 **PC에서 듣던 곡**으로 나옵니다. **Y 이어 듣기**를 누르면 그 위치부터 나옵니다. 서랍 첫 화면에도 같은 단추가 있습니다. 일주일이 지나면 더 권하지 않습니다. 그 노래가 카드에 없으면 틀 수 없습니다.

맞추기는 카드에서 파일을 지우지 않습니다. **없앤 곡 빼기**를 켠 목록에서 뺀 곡과 바뀌기 전의 파일은 `_dsimusic/trash/`로 옮깁니다. 자리가 모자라면 PC에서 그 폴더를 비우세요. 서랍은 양쪽 모두에서 고친 것이 있으면 둘 다 남깁니다.

### PC 리모컨

![PC에서 듣는 노래를 DSi에서 조작하는 화면](images/wifi-remote.png)

PC에서 듣는 노래를 DSi에서 보고 넘깁니다. **소리는 PC에서 납니다.** DSi로 소리까지 들으려면 [USB](USB.md)를 쓰세요.

1. PC 앱의 **연결(F5) → 지금 듣는 곡**에서 **지금 듣는 곡을 DSi에 보내기**를 켭니다. 처음에는 꺼져 있습니다.
2. DSi를 Wi-Fi로 연결하고 **X PC 리모컨**을 누릅니다. 위 화면에 제목과 표지, 가사가 나옵니다.

| 버튼 | 하는 일 |
|---|---|
| **START** | PC에서 재생 / 멈춤 |
| **L / R** | 이전 곡 / 다음 곡 |
| **← / →** | 10초 뒤로 / 앞으로 |
| **↑ / ↓** | PC 음량. 한 번에 2%쯤 움직입니다. |
| **A** | PC 음소거 / 해제 |
| **Y** | 위 화면 바꾸기 |
| **X / B** | 서랍 / Wi-Fi 화면으로 돌아가기 |

곡 넘기기와 위치 옮기기는 PC의 음악 앱이 받아 줄 때만 됩니다. 파일을 보내는 동안에는 전송 화면이 나오고, 끝나면 리모컨으로 돌아옵니다. PC에서 붙인 쪽지가 오면 화면 위에 펼쳐지고 서랍에 들어갑니다. 리모컨을 연 동안에도 탁상, 메모, 장난감을 쓸 수 있습니다.

## 문제를 찾을 때

| 표시 | 먼저 확인할 것 |
|---|---|
| 등록 정보 없음, 인증서 또는 카드 인증 실패 | 플레이어가 읽는 카드와 Windows 계정이 등록 당시와 같은지 확인합니다. 대기를 멈추고 카드 등록 · 확인을 사용합니다. 다른 PC의 등록 정보는 자동으로 바꾸지 않습니다. |
| 무선 시작 또는 공유기 인증 실패 | DSi(TWL) 모드, 본체 무선 설정, 접속 4~6, WPA2-AES 및 본체 접속 시험을 확인합니다. 같은 이름의 오래된 저장망이 여러 개인지도 확인합니다. 공유기 접속 전에 실패했다면 PC 주소를 입력해도 해결되지 않습니다. |
| IP를 받지 못함 | 공유기의 DHCP와 접속 기기 수, 신호 상태를 확인합니다. |
| PC를 찾지 못함 | PC와 DSi의 사설망, 선택한 어댑터, PC 대기 시작과 방화벽을 확인합니다. PC는 UDP 47731로 주소를 알리고 DSi는 PC의 TCP 47731에 접속합니다. 검색만 차단된 경우 Y로 직접 연결할 수 있습니다. |
| 카드에 기록할 수 없음 | 카드 잠금, 남은 공간, 파일 시스템과 등록용 난수 파일을 확인합니다. 32바이트 난수 파일이 손상됐다면 임의의 값으로 채우지 마세요. |
| 연결이 끝남 | 재생이 멈추고 조작과 파일 전송이 없는 상태가 5분 지속되면 DSi에서 종료합니다. A를 눌러 다시 접속할 수 있습니다. |
| 재생바나 음량이 한 번에 옮겨지지 않음 | 본체가 0.53 이전 판이면 PC가 10초 이동과 한 단계 음량 조절을 반복합니다. 본체를 새 판으로 갱신합니다. |

Wi-Fi와 [DSpico USB 오디오](USB.md)는 함께 쓰지 않습니다. USB를 해제한 뒤 Wi-Fi를 엽니다. Wi-Fi를 쓴 뒤 USB에서 **본체 타이머가 사용 중**이 나오면 플레이어를 다시 실행합니다.

## 등록 정보와 시험 범위

카드의 `_dsimusic/wifi/`는 개인 등록 정보입니다. 타인과 공유하거나 다른 카드에 복제하지 마세요. Windows에서는 해당 계정으로 보호한 파일을 `%LOCALAPPDATA%\DSiMusic\WiFi\identity.bin`에 저장합니다. 카드가 분실되면 대기를 중지하세요. 등록을 교체하려면 대기를 끄고 도구를 종료한 후 기존 PC 등록 파일과 보유한 카드의 등록 폴더를 별도 안전한 위치로 옮겨 둡니다. 새로 등록하면 기존 등록을 공유하던 다른 카드도 다시 등록해야 합니다.

1.0.0에서 Windows와 가상 DSi(melonDS)의 연결에서는 무선 장치와 소켓을 시험용으로 대체했습니다. 암호화 연결, 파일 송수신 및 가상 카드 기록, 음악 제어와 재생바·음량 지정, 맞추기와 PC 리모컨을 시험했습니다. 이 문서의 화면도 그 모의 실행에서 찍었습니다. 실제 DSi와 공유기의 인증, 무선 처리량, 런처별 동작, 무선 사용 중 터치 화면 깜빡임은 확인하지 않았습니다. 3DS 계열에서는 Wi-Fi를 아직 써 보지 않았습니다.

## English quick start

[Home](../../README.md) · [Guide](Guide.en.md) · [Windows app](Desktop.en.md) · [USB audio](USB.md#english-quick-start)

| Start on the DSi | Receive on the PC |
|:---:|:---:|
| ![The Wi-Fi page of the DSi](images/en/pclink.png) | ![Folders and songs on the DSi](images/en/pc-receive.png) |

1. Extract `DSi-Music-1.0.0.zip` and copy the contents of `SD/` to the player's card, or use the card-only `DSi-Music-1.0.0-SD.zip`. When updating from 0.53, replace the ROM and add the `folder`, `soda`, `orbit`, `ipod`, `itunes`, `classicamp`, `luna` and `diner` theme folders. Open `PC/DSi-Music.exe` on Windows x64. Use **Connect → Wi-Fi link → Pair / check SD** with the FAT32 card root once. Never pick `RPI-RP2`, the DSpico bootloader. Keep your previous pairing if upgrading on the same Windows account. Eject the card safely and insert it in the console. Settings and pairing are read from the drive the player was launched from.
2. In DSi System Settings, use Internet → Connection Settings → Advanced Setup → an empty connection 4–6 → WPS push button. Use a 2.4 GHz WPA2-Personal AES network with DHCP. Connect the PC to the same private LAN.
3. Choose the PC address and **Start listener**. Launch `roms/dsi_music.nds` in DSi (TWL) mode from a DSpico or a launcher such as TWiLight Menu++, then press **X → Y → A** in Files. During discovery, Y lets you enter the PC address manually. B disconnects.
4. Use **Send** to upload and **Receive** to browse the six media folders and the drawer (1.0 or later on both ends). Select MP3 or FLAC to play or queue it on the DSi. Choose **Wi-Fi** as the **Playback source** to control playback. With a player from 0.54 on, the seek bar and volume jump straight to the chosen value. A 0.53 player follows in 10-second and single volume steps. Transfers pause music and preserve existing files. Keep each file under 2 GiB. A or X cancels a transfer. Use **Skins** to apply the selected look independently on either device. Finish with **Stop listener**.

### Sync with the PC

**Connect (F5) → Sync** in the Windows app moves only what changed between the card and the PC. It works with the card in a reader or over Wi-Fi, and needs 1.0 on both ends. The [Windows guide](Desktop.en.md#sync) shows the page.

| Row | What it does |
|---|---|
| **Music** | Keeps the folders and playlists you chose the same in `music/` on the card. Sends new and changed songs only, and goes on where it was cut off. |
| **Go on** | Hands the song you are hearing to the DSi with its position, or plays on the PC from where the DSi stopped. |
| **Drawer** | Copies only new notes, drawings and recordings to the PC. |
| **Heard** | Adds up the plays on the DSi and the PC. |

A song handed over by the PC shows up on the Wi-Fi page of the DSi as **From the PC**. Press **Y Go on** to play it from that position. The first page of the drawer has the same button. It is offered for a week, and it can only play if the song is on the card.

Sync never deletes a file from the card. Songs taken out by a list with **Remove gone songs**, and the old versions of changed files, move to `_dsimusic/trash/`. Empty that folder on the PC when space runs short. If a page of the drawer changed on both sides, both are kept.

### PC remote

See and control the song that plays on the PC. **The sound stays on the PC.** To hear it on the DSi, use [USB](USB.md#english-quick-start).

1. In the Windows app open **Connect (F5) → Now playing** and turn on **Send what I'm playing to the DSi**. It is off at first.
2. Connect the DSi over Wi-Fi and press **X PC remote**. The upper screen shows the title, cover and lyrics.

| Button | What it does |
|---|---|
| **START** | Play or pause on the PC |
| **L / R** | Previous / next song |
| **Left / Right** | Ten seconds back / forward |
| **Up / Down** | PC volume, about 2% a press |
| **A** | Mute and unmute the PC |
| **Y** | Another view on the upper screen |
| **X / B** | Drawer / back to the Wi-Fi page |

Skipping and seeking work only if the music app on the PC allows them. While a file is sent, the transfer page takes over and the remote comes back afterwards. A note sent from the PC opens on the screen and goes into the drawer. The desk, notes and toys work while the remote is open.

Wi-Fi and DSpico USB audio are not used together. Release USB before opening Wi-Fi. The DSi and Windows apps both support Korean and English. Keep pairing files private. The screenshots come from simulated wireless tests, and so do the results for sync and the PC remote. Radio association, real wireless throughput, Wi-Fi on the 3DS family and touch flicker during wireless use still need physical hardware testing.
