# DSi Music · Wi-Fi로 PC에 연결하기

카드를 처음 한 번 PC에 등록하면, 다음부터는 DSi에서 Wi-Fi를 열어 파일을 주고받거나 PC에서 재생을 조작할 수 있습니다. PC 도구는 Windows x64용이며 필요한 .NET 실행 환경이 포함되어 있습니다. Wi-Fi 연결과 파일 송수신에는 별도 설치가 필요 없습니다.

**설치와 카드 등록을 마쳤다면 2번부터 시작하세요.** DSi의 공유기 등록과 PC의 카드 등록은 각각 한 번씩 합니다. 카트리지 펌웨어를 바꿀 필요가 없습니다.

## 1. 처음 설치할 때

1. 통합본 `DSi-Music-0.53.0-dev.2.zip`의 `SD/` 안에 있는 `roms/`와 `_dsimusic/`를 카드 루트에 합칩니다. 카드 전용 `DSi-Music-0.53.0-dev.2-SD.zip`을 받았다면 같은 두 폴더를 합칩니다. 이전 0.52 기본 테마를 모두 사용한다면 `roms/dsi_music.nds`만 교체해도 됩니다. 이전 Wi-Fi판에서 등록한 카드와 PC는 같은 계정에서 그대로 연결합니다.
2. 처음 등록하는 PC에서는 `PC/DSi-Music.exe`를 열고 **연결(F5) → Wi-Fi 연결 → SD 등록 · 확인**에서 플레이어를 설치한 FAT32 이동식 카드의 루트를 선택합니다. DSpico라면 microSD를 리더에 꽂습니다. `RPI-RP2`는 카트리지 펌웨어용 드라이브입니다.
3. 등록 완료 후 안전하게 제거하고 DSi에 넣습니다. 플레이어는 사용 가능한 DSpico 카드(`fat:/`)를 우선하고, 없으면 본체 SD(`sd:/`)를 사용합니다. 두 카드가 모두 있다면 플레이어가 설정과 테마를 읽는 쪽에 등록해야 합니다.

## 2. DSi에서 공유기 등록

- 공유기의 **2.4 GHz · WPA2-PSK(AES)** 망과 같은 사설망에 PC를 연결합니다. PC는 같은 공유기의 LAN 단자에 연결해도 됩니다. DHCP가 필요합니다. 게스트망과 기기 간 통신 차단 설정은 피하세요.
- DSi 본체 설정에서 **인터넷 → 접속 설정 → 고급 설정 → 비어 있는 접속 4·5·6 중 하나 → WPS → 버튼 방식**을 선택합니다. 화면 안내에 따라 공유기의 WPS 버튼을 누르고 본체에서 접속을 시험합니다. 이미 등록되어 있으면 다시 할 필요가 없습니다. [Nintendo DSi 설명서의 고급 설정과 WPS 절차](https://csassets.nintendo.com/noaext/image/private/t_KA_PDF/DSi_English?_a=DATAg1AAZAA0#page=42)
- WPS는 공유기 정보를 본체에 저장하는 절차입니다. 플레이어는 저장된 WPA2-AES 설정으로 접속합니다. WPS와 수동 등록으로 저장된 같은 설정은 구분할 수 없습니다. 플레이어에서 공유기 암호나 WPS PIN을 입력하지 않습니다.
- 일반 접속 1~3, WEP, 개방망, TKIP, WPA1을 사용하지 않습니다. WPA3 전용 망에서는 연결할 수 없습니다. 혼합 모드에서 인증이 실패하면 별도의 WPA2-AES 망을 확인하세요.
- 공유기가 없다면 PC에서 [Windows 모바일 핫스팟](https://support.microsoft.com/en-us/windows/experience/connectivity-networking/use-your-windows-device-as-a-mobile-hotspot)을 열 수 있습니다. 2.4 GHz와 WPA2-AES를 지원하는 경우에만 사용합니다. WPS가 없는 핫스팟은 DSi 고급 설정에서 검색해 본체에 직접 등록합니다.

## 3. 연결하기

1. Windows에서 **연결 → Wi-Fi 연결 → 새로고침**을 누릅니다. 같은 공유기에 연결된 PC 주소를 골라 **대기 시작**을 누릅니다. 주소가 없으면 Wi-Fi 또는 모바일 핫스팟 설정을 확인합니다. 방화벽에서 묻는 경우 신뢰하는 개인 네트워크만 허용하세요. 공유기의 포트 포워딩은 필요하지 않습니다.
2. DSi에서 **`roms/dsi_music.nds`를 TWL 모드로 실행**합니다. DSpico에서는 B로 일반 재생을 선택하거나 잠시 기다립니다. 파일 목록이나 재생 화면에서 **X → Y → A**를 차례로 누릅니다. X 메뉴 위의 **Y PC 연결**을 터치해도 됩니다. 여러 망이 보이면 좌우로 고르고 A로 확정합니다.
3. 자동 검색 후 위쪽에 TLS 1.2가 표시되면 PC에서 보낼 파일을 고르거나 카드 목록을 엽니다. 닫을 때는 DSi에서 **B**, PC에서 **대기 중지**를 누릅니다. PC는 중지할 때까지 다음 연결을 기다립니다.

| X 메뉴 | Wi-Fi 시작 화면 |
|---|---|
| ![메뉴 위쪽의 Wi-Fi 단추](images/wifi-menu.png) | ![연결 안내와 A 단추](images/wifi-panel.png) |

**자동 검색이 안 될 때** DSi의 ‘등록된 PC 찾는 중’ 화면에서 Y를 눌러 PC에 표시된 사설 IPv4 주소를 직접 입력합니다. 좌우로 자리를 선택하고 상하로 값을 바꿉니다. L과 R은 10씩 조절합니다. A로 연결하고 Y로 자동 검색에 돌아갑니다. 자신의 주소, 공인 IP, 다른 서브넷과 브로드캐스트 주소는 거부합니다.

## 4. 파일과 음악

![가상의 곡과 주소를 사용한 Windows 받기 탭 예시](images/wifi-pc.png)

| 하고 싶은 일 | 사용법 |
|---|---|
| PC → DSi | **보내기**에 파일을 끌어 놓거나 여러 파일을 추가합니다. 자동 분류 또는 보낼 폴더를 선택하고 **모두 보내기**나 **선택 보내기**를 누릅니다. |
| DSi → PC | **받기**에서 폴더를 두 번 눌러 열고 파일을 선택합니다. 여러 파일은 Ctrl이나 Shift로 선택합니다. **선택 받기**를 누르면 기본적으로 사용자 폴더 아래 `Downloads/DSi Music/`에 저장합니다. **바꾸기**로 저장할 곳을 지정할 수 있습니다. |
| PC에서 곡 선택 | **받기**에서 MP3 또는 FLAC 한 곡을 골라 **DSi에서 재생**을 누릅니다. 여러 곡은 **대기열 추가**를 사용합니다. 새로 보낸 곡도 선택할 수 있습니다. |
| PC에서 조작 | 재생 패널에서 **Wi-Fi**를 고릅니다. 현재 곡과 진행 시간을 보면서 이전·다음 곡, 재생·일시 정지, 앞뒤 10초, 음량, 음소거, 반복, 셔플을 조작합니다. 소리는 DSi에서 납니다. |
| 테마 맞추기 | [PC 도구](Desktop.md)의 **테마(F6)**에서 **DSi에 적용**을 누르거나 **DSi에서 가져오기**로 현재 본체 테마를 PC에도 씁니다. 0.52 Wi-Fi판은 테마 전환을 지원하지 않습니다. |
| DSi에서 조작 | 연결 중 A로 재생·일시 정지, L/R로 이전·다음 곡을 선택합니다. 파일 전송 중에는 A 또는 X로 취소하고 B로 연결을 닫습니다. |

- 공유되는 카드 폴더는 루트의 `music`, `photo`, `video`, `books`, `documents`, `inbox`입니다. 기존 하위 폴더도 열어 받을 수 있습니다. PC에서 보낼 때는 선택한 폴더 바로 아래에 새 파일을 만듭니다. 해당 폴더가 없으면 만듭니다. 자동 분류에서 모르는 확장자는 `inbox`로 갑니다.
- LRC 가사와 음악은 파일명을 맞춰 함께 보냅니다. 사진과 같은 이름의 DSPG를 함께 선택하면 둘 다 `photo`로, PDF와 DSPG는 기본적으로 `books`로 보냅니다. 폴더 분류는 파일 확장자 기준입니다. 전송 중에 코덱을 변환하지 않습니다.
- 한 파일은 **2 GiB 미만**, 예약은 최대 512개입니다. 파일명은 UTF-8 240바이트, 카드 상대 경로는 460바이트까지입니다. 점으로 시작하는 이름과 Windows 예약 이름 등은 제외합니다.
- 전송하는 동안 음악이 잠시 멈추고, 전송 전 재생하던 곡은 다시 이어집니다. 양방향 모두 길이와 SHA-256을 검사합니다. 같은 이름은 덮어쓰지 않으며 PC에서 완료·실패 결과를 확인합니다. 전송 취소는 남은 대기열도 비웁니다. 중단된 파일은 처음부터 다시 보냅니다.
- 카드를 꺼내거나 전원을 끄기 전에 전송이 끝났는지 확인하세요. 갑작스러운 전원 차단으로 `_dsimusic/wifi/rxNN.part`가 남을 수 있습니다. 기기를 끄고 카드를 백업한 뒤 미완료 파일인지 확인하세요. `pairing.dat`와 `random.dat`는 보존합니다.

## 문제를 찾을 때

| 표시 | 먼저 확인할 것 |
|---|---|
| 등록 정보 없음, 인증서 또는 카드 인증 실패 | 플레이어가 읽는 카드와 Windows 계정이 등록 당시와 같은지 확인합니다. 대기를 멈추고 카드 등록 · 확인을 사용합니다. 다른 PC의 등록 정보는 자동으로 바꾸지 않습니다. |
| 무선 시작 또는 공유기 인증 실패 | TWL 모드, 본체 무선 설정, 접속 4~6, WPA2-AES 및 본체 접속 시험을 확인합니다. 같은 이름의 오래된 저장망이 여러 개인지도 확인합니다. 공유기 접속 전에 실패했다면 PC 주소를 입력해도 해결되지 않습니다. |
| IP를 받지 못함 | 공유기의 DHCP와 접속 기기 수, 신호 상태를 확인합니다. |
| PC를 찾지 못함 | PC와 DSi의 사설망, 선택한 어댑터, PC 대기 시작과 방화벽을 확인합니다. PC는 UDP 47731로 주소를 알리고 DSi는 PC의 TCP 47731에 접속합니다. 검색만 차단된 경우 Y로 직접 연결할 수 있습니다. |
| 카드에 기록할 수 없음 | 카드 잠금, 남은 공간, 파일 시스템과 등록용 난수 파일을 확인합니다. 32바이트 난수 파일이 손상됐다면 임의의 값으로 채우지 마세요. |
| 연결이 끝남 | 재생이 멈추고 조작과 파일 전송이 없는 상태가 5분 지속되면 DSi에서 종료합니다. A를 눌러 다시 접속할 수 있습니다. |

## 등록 정보와 시험 범위

카드의 `_dsimusic/wifi/`는 개인 등록 정보입니다. 타인과 공유하거나 다른 카드에 복제하지 마세요. Windows에서는 해당 계정으로 보호한 파일을 `%LOCALAPPDATA%\DSiMusic\WiFi\identity.bin`에 저장합니다. 카드가 분실되면 대기를 중지하세요. 등록을 교체하려면 대기를 끄고 도구를 종료한 후 기존 PC 등록 파일과 보유한 카드의 등록 폴더를 별도 안전한 위치로 옮겨 둡니다. 새로 등록하면 기존 등록을 공유하던 다른 카드도 다시 등록해야 합니다.

개발판입니다. Windows와 가상 DSi의 연결에서는 무선 장치와 소켓을 시험용으로 대체했습니다. 암호화 연결, 파일 송수신 및 가상 카드 기록, 음악 제어를 시험했습니다. 이 문서의 화면도 그 모의 실행에서 찍었으며 일부는 이전 개발판 화면일 수 있습니다. 실제 DSi와 공유기의 인증, 무선 처리량은 확인하지 않았습니다. 3DS에서도 DSi용 TWL 경로를 사용하며 별도 교차 시험은 하지 않았습니다.

## English quick start

1. Extract `DSi-Music-0.53.0-dev.2.zip` and copy the contents of `SD/` to the player's card, or use the card-only `DSi-Music-0.53.0-dev.2-SD.zip`. Open `PC/DSi-Music.exe` on Windows x64. Use **Connect → Wi-Fi link → Pair / check SD** with the FAT32 card root once. Keep your previous pairing if upgrading on the same Windows account. Eject the card safely and insert it in the console.
2. In DSi System Settings, use Internet → Connection Settings → Advanced Setup → an empty connection 4–6 → WPS push button. Use a 2.4 GHz WPA2-Personal AES network with DHCP. Connect the PC to the same private LAN.
3. Choose the PC address and **Start listener**. Launch `roms/dsi_music.nds` in TWL mode, use normal playback, then press **X → Y → A**. During discovery, Y lets you enter the PC address manually. B disconnects.
4. Use **Send** to upload and **Receive** to browse the six media folders. Select MP3 or FLAC to play or queue it on the DSi. Transfers pause music and preserve existing files. Keep each file under 2 GiB. A or X cancels a transfer. Use **Skins** to apply the selected look independently on either device. Finish with **Stop listener**.

The DSi and Windows apps both support Korean and English. Keep pairing files private. The screenshots come from simulated wireless tests and may show an earlier build. Radio association and real wireless throughput still need physical hardware testing.
