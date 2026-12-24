# DSi Fliptune · DSpico USB 오디오

[홈](../../README.ko.md) · [음악과 설정](Guide.md) · [Windows](Desktop.md) · [English](#english-quick-start)

**USB-C 이어폰은 PC에 꽂고 DSpico의 USB 단자는 PC와 연결한다.** DSi의 곡을 PC에서 듣거나 PC 소리를 DSi에서 들을 수 있다. 한 번에 한 방향을 쓴다. 카트리지의 microSD는 PC에 드라이브로 노출되지 않는다.

0.54부터는 일반 **PC 연결** 메뉴에서 USB 오디오를 켠다. 시작할 때 USB를 묻는 화면이나 버튼 조합은 없다. 플레이어를 쓰다가 필요할 때 열고, 끝나면 B로 해제한 뒤 같은 메뉴에서 다른 방향을 고를 수 있다.

## 바로 듣기

1. microSD와 카트리지를 PC에 따로 연결했다면 작업을 끝낸 뒤 각각 안전하게 제거하고 케이블을 분리한다. 전원이 꺼진 상태에서 카트리지에 microSD를 넣고 DSi에 장착한다.
2. DSpico에서 DSi(TWL) 모드로 **roms/dsi_music.nds**를 연다. 로고가 잠깐 나온 뒤 파일 목록이 열린다.
3. **DSi 소리를 PC로 보내려면 먼저 곡을 재생한다.** 문서나 영상은 닫는다.
4. 파일 목록에서 **X → Y**를 눌러 PC 연결을 연다. DSpico DLDI가 확인되면 아래쪽에 **Y USB**가 보인다. **Y**를 누른다.
5. **↑↓**로 방향을 고르고 **A**를 누른다. 터치로는 줄을 고른 뒤 같은 줄을 한 번 더 누른다. 선택 시간 제한은 없다. 마지막에 쓴 방향이 다음에도 골라져 있다. 셋째 줄에서 A를 누르면 **리모컨과 곡 정보 → 리모컨만 → 리모컨 끔**으로 바뀐다. PC 소리를 들을 때 [DSi를 리모컨으로 쓸지](#pc-리모컨과-음량), [노래 제목과 가사도 받을지](#pc의-노래를-dsi에서-보기)를 정한다.
6. **PC 연결을 기다리는 중 · DSpico의 USB 단자를 PC에 연결**이 보이면 USB 데이터 케이블로 PC와 연결한다. 케이블을 늦게 꽂아도 된다.
7. 작은 음량으로 시작한다. DSi 소리를 PC에서 들을 때는 이어폰을 PC에 연결한 뒤 **PC/DSi-Music.exe → 연결(F5) → USB 오디오**에서 출력을 고르고 **PC로 듣기**를 누른다. **연결되면 바로 듣기**가 켜져 있으면(기본값) 앱을 열어 두기만 해도 저절로 시작한다. PC 소리를 DSi로 들을 때는 이 앱이 없어도 된다. 노래 제목과 표지, 가사를 DSi에서 보고 싶을 때만 연다.
8. 끝낼 때는 PC에서 듣기를 멈추고 DSi에서 **B**를 누른다. **USB 해제 중**에는 케이블을 그대로 두고, **해제 완료 · 케이블을 뽑아도 됩니다**가 나오면 케이블을 뽑는다.

| 메뉴 | 음악과 소리의 방향 | 준비와 조작 |
|---|---|---|
| **DSi 소리를 PC로 보내기** · 본체 SD의 곡 | DSi 본체 SD → PC | 재생 중인 곡과 재생 목록을 그대로 보낸다. A 재생·일시 정지, 위아래 음량, 좌우 10초 이동, L·R 이전·다음 곡, Y 본체 소리. |
| **DSi 소리를 PC로 보내기** · 카트리지의 곡 | 카트리지 한 곡 → PC | 재생 중인 한 곡을 메모리에 담은 뒤 그 곡만 반복한다. 남은 메모리에 따라 약 7.5 MiB까지다. 담는 동안에도 음악은 계속되며 B로 취소한다. A, 위아래, 좌우, Y는 같고 L·R 곡 이동은 없다. |
| **PC 소리를 DSi로 듣기** | PC → DSi | Windows 소리 출력에서 **DSi Music Speaker**를 고른다. DSi 스피커 또는 본체의 3.5 mm 이어폰으로 듣는다. 듣던 음악은 멈춘 자리에서 기다린다. 시작 음량은 25%다. L·R 이전·다음 곡, START 재생·멈춤, 위아래 PC 음량, A 음소거. 위 화면에는 시계와 스펙트럼, 또는 [PC의 노래](#pc의-노래를-dsi에서-보기)가 나온다. |

| PC 연결의 USB 선택 | 카트리지 곡을 보내는 중 | PC 소리를 받는 중 |
|---|---|---|
| ![USB 방향 선택](images/usb-start.png) | ![카트리지 한 곡](images/usb-cart.png) | ![PC에서 DSi로](images/usb-speaker.png) |

세 화면은 가상 DSpico를 연결한 ROM의 모의 실행 예다. 실제 DSi와 DSpico에서 찍은 사진이나 전송 시간 측정값이 아니다.

**PC 소리의 첫 부분**　PC에서 DSi로 보낼 때 소리를 잠깐 모아서 재생을 시작한다. PC가 전송을 시작하거나 재개하는 시점에 본체 처리까지 늦어지면 앞부분이 최대 약 30 ms 짧아질 수 있다. 화면이 바뀌면서 처음 몇 초간 음이 높아지는 문제를 줄이기 위한 처리다. 짧은 효과음의 첫 순간이 중요하면 USB 연결부터 마치고 PC에서 재생을 시작한다.

### PC 리모컨과 음량

PC 소리를 DSi로 듣는 동안 DSi가 PC의 리모컨이 된다. PC에 따로 설치할 것은 없다. 키보드의 미디어 키와 같은 신호를 보내므로, 미디어 키를 받는 음악 앱과 브라우저에서 동작한다.

| DSi 버튼 | 하는 일 |
|---|---|
| **L / R** | PC에서 이전 곡 / 다음 곡. 덮개를 닫은 채로도 듣는다. |
| **START** | PC에서 재생 / 멈춤. PC가 절전 중이고 깨우기를 허용했으면 PC를 깨운다. |
| **↑ / ↓** | PC 음량을 올리고 내린다. DSi도 그 값을 따라간다. |
| **본체 음량 버튼** | ↑ / ↓와 같다. 누를 때마다 PC 음량이 한 번 바뀐다. |
| **← / →** | PC에서 10초 뒤로 / 앞으로. 곡 정보를 받을 때만 된다. |
| **A** | 음소거 / 해제 |
| **Y / X** | 위 화면 바꾸기 / 서랍 |
| **B** | 연결 해제 |

- **음량은 하나다.** Windows의 음량 막대를 움직이면 DSi의 소리도 바뀌고, DSi에서 버튼을 누르면 Windows의 막대가 움직인다. 두 번 줄어들지 않는다.
- **항상 작게 시작한다.** Windows가 기억하던 음량이 100%여도 DSi는 25%로 시작한다. 그보다 작은 값이면 그 값을 쓴다. 이때는 DSi에 표시된 숫자가 Windows의 막대보다 작다. 올릴 때마다 DSi가 5%씩 따라잡아 같아지면 그때부터 함께 움직인다. 내릴 때는 같은 비율로 함께 줄어든다. 큰 소리로 갑자기 뛰지 않는다.
- **본체 음량 버튼도 PC 음량이다.** DSi 옆면의 버튼을 누르면 Windows의 막대가 함께 움직이고, 본체 앰프는 연결할 때의 크기에 머문다. Windows가 이미 100%이면 위 버튼이 본체 앰프를 더 키운다. 해제하면 본체 음량은 연결하기 전으로 돌아간다. DSi와 DSi XL에서만 되고, 리모컨을 껐거나 다른 방향으로 연결했을 때는 버튼이 예전처럼 본체 소리만 바꾼다.
- **덮개를 닫아도** 소리는 이어지고 L / R로 곡을 넘길 수 있다. 가방 속에서 눌리는 것이 싫으면 설정의 **덮개 잠금**을 켠다. 다시 펼 때 화면을 그리는 동안에도 소리를 끊지 않는다.
- **PC가 답하지 않으면** 0.3초쯤 뒤에 DSi가 자기 음량을 직접 바꾼다. 음량 신호를 무시하는 기기에서도 조절할 수 있다.
- PC에서 재생을 멈춰도 리모컨은 계속 동작한다. **PC 소리가 멈춤**이 보일 때 START를 누르면 이어서 재생한다.
- 스펙트럼은 소리를 받는 일보다 뒤에 한다. 받은 소리가 모자라면 그림을 먼저 쉰다.

**함께 쉬기**　PC가 절전에 들어가면 약 2초 뒤 DSi의 두 화면이 꺼지고, PC가 깨어나면 다시 켜진다. 케이블을 뽑았을 때도 같다. 아무 버튼이나 누르면 화면이 켜지고, 그대로 두면 30초 뒤 다시 꺼진다. 화면에 **START로 PC 깨우기**가 보이면 START로 PC를 깨울 수 있다. Windows가 이 장치에 절전 해제를 허용했을 때만 나온다.

**취침 예약**　설정 → 소리의 취침 예약과 탁상의 타이머는 시간이 되면 PC의 재생도 멈춘다. 리모컨을 켜 두었을 때다.

**리모컨 끄기**　USB 메뉴의 셋째 줄에서 A를 눌러 셋 중 하나를 고른다. 선택은 기억된다.

| 셋째 줄 | 하는 일 |
|---|---|
| **리모컨과 곡 정보** | 처음 값. 리모컨에 더해 PC 앱이 보내는 제목, 표지, 가사와 쪽지를 받는다. |
| **리모컨만** | 소리와 리모컨만 있는 장치다. 곡 정보는 받지 않는다. |
| **리모컨 끔** | 0.60까지와 같은 단순한 스피커다. PC는 버튼을 받지 않고 음량은 DSi에서만 바뀐다. PC가 새 장치를 이상하게 다루면 이것으로 돌아간다. |

**처음 연결할 때**　리모컨을 켠 장치는 Windows에 새 장치로 보인다. 이름은 똑같이 **DSi Music Speaker**지만 처음 한 번 장치를 준비하고, 소리 출력에서 다시 골라야 할 수 있다. 셋째 줄의 세 가지는 Windows에 서로 다른 장치라서 음량과 기본 출력도 따로 기억한다.

**실제 기기에서 확인한 것.** ↑ / ↓와 Windows 음량이 서로 따라가는 것, L / R로 곡을 넘기는 것, 덮개를 닫아도 소리가 이어지는 것은 0.61.0-alpha.1을 실제 DSi에서 써서 확인했다. 본체 음량 버튼 연동과 덮개를 펼 때의 끊김을 고친 0.61.0-alpha.2도 실제 DSi에서 대체로 잘 됐다. 함께 쉬기와 PC 깨우기, 그 뒤에 더한 곡 정보, 음색과 연결 중의 서랍은 가상 기기에서만 시험했다.

### PC의 노래를 DSi에서 보기

| PC 소리와 큰 단추 | 음색 | PC에서 붙인 쪽지 |
|:---:|:---:|:---:|
| ![PC의 노래와 조작 단추](images/usb-desk.png) | ![이퀄라이저, 음장, 지연](images/usb-desk-tone.png) | ![화면에 펼쳐진 쪽지](images/usb-desk-note.png) |

PC 소리를 듣는 동안 DSi에 PC에서 나오는 노래의 제목과 표지, 가사가 나온다. **처음에는 PC 앱에서 꺼져 있다.**

1. PC에서 `PC/DSi-Music.exe`를 열고 **연결(F5) → 지금 듣는 곡 → 지금 듣는 곡을 DSi에 보내기**를 켠다. 앱은 최소화해도 된다.
2. DSi의 USB 메뉴 셋째 줄이 **리모컨과 곡 정보**인지 본 뒤 **PC 소리를 DSi로 듣기**를 시작한다.
3. PC에서 노래를 튼다. 이 앱의 노래뿐 아니라 Windows의 미디어 조작에 나오는 다른 음악 앱과 브라우저의 노래도 된다.

위 화면은 본체의 노래를 들을 때와 같은 재생 화면이다. **Y**로 표지, 가사, 분석을 바꾼다. 노래를 모르면 시계와 스펙트럼이 나온다. 아래 화면에는 재생바와 큰 단추가 있다. 재생바는 PC의 음악 앱이 위치 이동을 허용할 때만 움직인다. 맨 위의 네 칸으로 **PC 소리, 탁상, 메모, 장난감**을 오간다.

PC 앱에서 **쪽지 붙이기**로 보낸 글은 DSi 화면에 펼쳐진다. 아무 버튼이나 누르면 접히고, 그 노래의 스티커 메모로 서랍에 남는다. DSi에서 그 노래에 붙여 둔 메모도 제목과 가수가 같으면 함께 나온다.

곡 정보는 USB 케이블이나 짝지은 Wi-Fi 연결로만 오가고 인터넷에는 나가지 않는다. 양쪽 모두 제목을 기록으로 남기지 않는다. 예외는 직접 켠 [이달의 노래](Drawer.md#이달의-노래)와 [PC에서 들은 곡 기록](Desktop.md#지금-듣는-곡)이다. 둘을 모두 켜면 PC 노래는 PC만 세므로 두 번 세지 않는다. **기록 합치기**를 누르면 본체의 이달의 노래에도 들어간다.

### 받는 소리의 음색과 지연

**음색**을 누르면 PC 소리에만 적용되는 설정이 나온다.

| 줄 | 고를 것 |
|---|---|
| **이퀄라이저** | 끔 또는 플레이어의 프리셋 |
| **음장** | 끔, 라디오, 카세트, 8비트, 노래방 |
| **지연** | **안정**은 소리를 약 52 ms, **빠름**은 약 31 ms 모아 두고 재생한다. 빠름에서 소리가 끊기면 안정으로 바꾼다. |

숫자는 DSi 안에서 기다리는 양이다. Windows가 소리를 넘겨주는 데 걸리는 시간은 빠져 있다.

### 연결한 채로 서랍 쓰기

**X**를 누르면 [서랍](Drawer.md)이 열린다. 플레이어를 어디서 켰는지에 따라 다르다.

| | 본체 SD에서 켰을 때 | 카트리지에서 켰을 때 |
|---|---|---|
| 서랍의 글과 그림 | 그대로 쓴다 | 연결을 끝낸 뒤에 연다 |
| 스티커 메모 | 그대로 쓴다 | 새로 쓴 16장까지 메모리에서 기다렸다가 연결을 끝낼 때 서랍에 들어간다 |
| 탁상 | 그대로 쓴다 | 쓴다. 할 일과 D-day는 보기만 한다 |
| 장난감 | 그대로 쓴다 | 메모리에 담은 것만 쓴다 |
| 녹음, 가사 맞추기, 믹스테이프 | 연결을 끝낸 뒤에 연다 | 연결을 끝낸 뒤에 연다 |

카트리지에서 켰으면 연결하기 전에 **장난감을 챙기는 중**이 잠깐 나온다. 노래에 붙인 메모와 할 일, 장난감을 메모리에 담는 시간이다. **카드에 들어가지 않은 메모가 있을 때 전원을 끄면 그 메모는 없어진다.** B로 해제하고 **메모 n장을 서랍에 넣었어요**를 본 뒤에 끈다.

### 시작하지 못할 때 메뉴에 나오는 문구

| 문구 | 뜻 |
|---|---|
| 먼저 곡을 재생하세요 | 보낼 곡이 없다. 곡을 연 뒤 다시 고른다. |
| 문서·영상을 닫고 시작하세요 | 독서나 동영상 화면이 소리를 쓰고 있다. |
| 소리 출력을 넘길 수 없습니다 | 다른 출력 방식이 사용 중이다. 일반 재생 화면으로 돌아가 다시 시도한다. |
| 지금은 … MiB까지 담을 수 있습니다 | 곡이 너무 크다. 본체 SD로 옮기거나 더 작은 파일을 쓴다. |
| 메모리가 부족합니다 | 곡을 담을 메모리가 없다. 더 작은 곡을 쓰거나 플레이어를 다시 실행한다. |
| DSpico가 응답하지 않습니다 | 카트리지가 USB 명령에 답하지 않는다. 장착 상태를 확인한다. |

| 파일이 너무 클 때 | 안전하게 분리할 때 |
| --- | --- |
| ![카트리지에서 너무 큰 곡 선택](images/usb-busy.png) | ![본체의 USB 해제 완료 표시](images/usb-released.png) |

### 세션 중 주의

- DSi 소리를 PC로 보내는 동안에는 PC 연결 화면이 그대로 남고, 재생 조작도 이 화면에서 한다. PC 소리를 듣는 동안에는 [서랍과 탁상](#연결한-채로-서랍-쓰기)을 열 수 있다. 위쪽 상태 표시줄에는 `USB 48k`, `USB PC` 같은 상태가 나온다.
- 해제할 때까지 카트리지의 파일을 열지 않고, 카트리지에 있는 설정과 재생 위치도 저장하지 않는다. 해제하면 다시 저장한다. 그동안 쓴 스티커 메모도 이때 들어간다. 본체 SD의 음악과 설정은 영향을 받지 않는다.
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
| **PC 절전 또는 케이블 분리** | PC를 깨우거나 케이블을 다시 꽂으면 이어진다. 화면이 꺼져 있으면 아무 버튼이나 눌러 켠다. |
| 소리는 나는데 L·R·START가 듣지 않는다 | USB 메뉴 셋째 줄이 **리모컨 끔**이 아닌지 확인한다. 미디어 키를 받는 앱이 PC에서 열려 있어야 한다. PC 키보드의 미디어 키로도 안 되면 그 앱이 받지 않는 것이다. |
| 소리와 리모컨은 되는데 제목과 가사가 안 나온다 | USB 메뉴 셋째 줄이 **리모컨과 곡 정보**인지, PC 앱의 **지금 듣는 곡**에서 보내기가 켜져 있는지 본다. PC 앱의 오른쪽에 지금 상태가 나온다. **전송이 자꾸 끊김**이면 케이블을 다시 꽂는다. |
| 제목은 나오는데 가사가 없다 | PC 앱은 보관함의 노래와 직접 고른 **가사 파일** 폴더의 `.lrc`에서만 가사를 찾는다. 인터넷에서 찾지 않는다. |
| **장난감을 담을 메모리가 없어요** | 카트리지에서 켜고 연결했을 때 남은 메모리가 적은 것이다. 연결을 끝내고 플레이어를 다시 실행한 뒤 연결한다. |
| DSi와 Windows의 음량 숫자가 다르다 | 작은 소리로 시작했기 때문이다. DSi에서 ↑를 누르면 따라잡는다. [음량 설명](#pc-리모컨과-음량)을 참고한다. |
| Windows에 연결되었지만 입력이 없다 | PC 소리를 DSi로 듣는 방향은 출력 장치로만 보인다. 보내기 방향인지, Windows 소리 설정에서 DSi 입력이 활성 상태인지 확인한다. 앱에서 입력을 열 수 없으면 데스크톱 앱의 마이크 액세스 설정과 다른 앱의 독점 점유도 확인한다. |
| **USB 연결이 끊겼습니다** | A로 같은 방향을 다시 시도하거나 B로 해제한다. 해제 전까지 카트리지 파일은 쉰다. **본체 타이머가 사용 중**은 Wi-Fi를 쓴 뒤 나올 수 있다. B로 해제하고 플레이어를 다시 실행한다. |
| **USB를 더 시작할 수 없습니다** | DSpico 펌웨어는 전원을 켠 뒤 USB를 세 번까지만 시작할 수 있다. 플레이어를 다시 실행할 때마다 한 번씩 쓴다. **B**로 해제하고 케이블을 뽑은 다음 본체 전원을 껐다 켠다. 플레이어를 끄지 않고 방향만 바꾸는 것은 횟수에 들지 않는다. 다른 USB 홈브루도 같은 횟수를 쓰지만 플레이어는 이를 알 수 없다. 그런 프로그램을 쓴 뒤에는 먼저 전원을 껐다 켠다. |
| **카트리지가 응답하지 않습니다** | **USB 케이블을 먼저 뽑고** 본체 전원을 껐다 켠다. 케이블이 꽂혀 있으면 카트리지의 전원이 남아 멈춘 상태가 이어질 수 있다. 그때까지 본체 SD 음악은 계속 들을 수 있다. [LNH의 USB 예제와 재시작 주의 사항](https://github.com/LNH-team/dspico-usb-examples)도 참고한다. |
| 카트리지의 파일이 모두 **?**로 보인다 | alpha.2 이하에서 USB 연결이 실패한 뒤 생길 수 있다. 본체 전원을 끄고 케이블을 뽑은 뒤 다시 켜면 돌아온다. 파일을 옮기거나 지우지 말고, 다시 켠 뒤에도 이상하면 PC에서 microSD를 백업하고 오류 검사를 한다. 지금은 카드를 다시 읽어 같은 카드인지 확인한 뒤에만 파일 목록을 돌려준다. |
| PC에 RPI-RP2가 보인다 | DSpico의 RP2040 부트로더다. 카트리지만 PC에 연결하면 이렇게 보일 수 있다. 이 드라이브에 ROM이나 앱을 복사하지 않는다. 안전하게 제거하고 케이블을 분리한 뒤 DSi에서 플레이어를 실행하고 USB를 선택한다. 다른 RP2040이 연결되어도 같은 안내가 나올 수 있다. |

![Windows 앱에 RP2040 부트로더 상태를 모의 입력한 예시](images/usb-boot.png)

## 설치와 범위

통합본 `DSi-Music-1.0.0.zip`의 **SD** 폴더 안에 있는 **roms**와 **_dsimusic**을 카트리지 microSD 루트에 합치고, **PC** 폴더는 PC에 둔다. 카드 전용 `DSi-Music-1.0.0-SD.zip`에서는 두 폴더만 합친다. 0.53에서 갱신할 때는 `roms/dsi_music.nds`를 바꾸고 새 테마 폴더 `folder`, `soda`, `orbit`, `ipod`, `itunes`, `classicamp`, `luna`, `diner`를 추가한다. 플레이어는 실행한 카드에서 설정과 테마를 읽으므로 DSpico에서 실행한다면 `_dsimusic/`을 카트리지 microSD에 둔다. 테마 파일이 없으면 내장 화면을 쓴다. USB 전용 구판은 보관해도 된다.

이 버전은 [DSpico 펌웨어의 USB 장치 명령](https://github.com/LNH-team/dspico-firmware/blob/472c9d8e9957ad18df367f14b9cc337b9b887e65/src/ntrCardRomGameUsb.cpp)을 사용한다. 카트리지 펌웨어 파일은 패키지에 포함하지 않는다. [공식 V1.3 회로도](https://github.com/LNH-team/dspico-hardware/blob/develop/dspico-pcb/docs/v1.3/DSpico-Schematics_V1-3.PDF)는 Micro-USB를 기준으로 한다. USB-C 변형판의 커넥터 모양만으로는 5 V 공급과 [USB-C 역할 감지](https://developerhelp.microchip.com/xwiki/bin/view/applications/usb/typec-features/cc-vconn-signals/) 회로 유무를 판단할 수 없다. **카트리지에 USB-C 이어폰을 직접 꽂아 듣는 기능과 USB 저장 장치 기능은 지원하지 않는다.**

**alpha.2에서 연결되지 않던 이유**　alpha.2는 실제 DSpico에서 연결되지 않았다. 두 방향 모두 **카트리지가 응답하지 않았습니다**가 나오고 Windows에는 인식 실패가 표시됐으며, 이후 카트리지의 파일을 읽지 못했다. 카트리지는 명령 하나를 처리하는 동안 다음 명령을 하나까지만 기다리게 할 수 있다. alpha.2는 USB를 시작한 직후 명령을 너무 빨리 이어 보내서 일부가 사라졌다. 또 Windows가 장치를 인식할 때 읽는 100바이트짜리 구성 정보를 한 번에 넘겼는데, 펌웨어는 이 통로로 한 번에 64바이트까지만 보내므로 인식이 끝나지 않았다. 이제 구성 정보를 나누어 보내고 명령마다 처리 시간을 두며, 해제할 때 카트리지를 끄는 대신 연결만 내린다. 파일을 다시 열기 전에 카트리지 번호와 카드 내용을 확인한다.

**확인한 것**　실제 DSpico에서 PC와 양방향으로 소리를 주고받았고, iPad에서는 iPad 소리를 DSi로 듣는 방향이 동작했다. iPad에는 듣기용 앱이 없어 반대 방향은 쓰지 못한다.

**PC로 듣기의 지연**　펌웨어의 처리 시간을 흉내 낸 모의 연결에서 DSi의 소리가 PC 출력에 닿기까지 평균 약 113 ms였고, 지금은 약 61 ms다. Windows가 더 짧은 주기를 허용하는 출력에서는 약 46 ms까지 줄었다. USB로 보내는 묶음과 PC의 출력 대기열이 함께 필요해 0으로 만들 수는 없다. 실제 기기의 새 지연은 아직 재지 못했다. 본체 소리 끄기와 바로 듣기도 실제 기기에서 확인이 남아 있다.

문제를 제보할 때 본체·카트리지 모델과 실행 방법, 연결한 시점, 본체와 Windows에 나온 문구를 함께 적어 주세요.

## English quick start

[Home](../../README.md) · [Guide](Guide.en.md) · [Windows app](Desktop.en.md#usb-audio) · [Wi-Fi](WiFi.md#english-quick-start) · [DSpico](https://github.com/LNH-team/dspico)

| Choose the direction on the DSi | Listen on the PC |
|:---:|:---:|
| ![The USB menu](images/en/usb.png) | ![The USB audio page of the Windows app](images/en/pc-usb.png) |

1. Back up the microSD first. From `DSi-Music-1.0.0.zip`, merge the `roms/` and `_dsimusic/` folders inside **SD/** into the card root, or use the card-only `DSi-Music-1.0.0-SD.zip`. When updating from 0.53, also add the `folder`, `soda`, `orbit`, `ipod`, `itunes`, `classicamp`, `luna` and `diner` theme folders. Keep the **PC** folder with **DSi-Music.exe** on the Windows x64 PC. Eject the card and any RP2 boot drive, disconnect USB, then fit the microSD in DSpico and insert the cartridge while the DSi is off.
2. Start **roms/dsi_music.nds** from the DSpico in DSi (TWL) mode. The file list opens after a short logo. There is no USB question or button chord at launch.
3. To send DSi sound to the PC, start a track first and close any document or video. Press **X → Y** in Files to open PC Link. **Y USB** appears only when the DSpico DLDI is identified. Press **Y**, choose a direction with **↑↓** and press **A**. The direction you used last is already selected. Press A on the third row to step through **Remote and song info**, **Remote only** and **Remote: off**. It decides whether the DSi also [controls the PC](#pc-remote-and-volume) and [shows its song](#the-pcs-song-on-the-dsi). When the DSi shows **Waiting for the PC**, connect the DSpico to the PC with a USB data cable.
4. **Send DSi sound to the PC** keeps an internal SD queue playing, with L and R to skip. A cartridge track is buffered in memory first and repeats. Depending on free memory it can be up to about 7.5 MiB. Music keeps playing while it loads and B cancels. Plug USB-C headphones into the **PC**. Open **DSi-Music.exe → Connect → USB audio**, choose your headphones and press **Monitor on PC**. **Play on connect** is on by default, so the app starts by itself when the DSi appears. On the DSi, A plays or pauses, Up/Down adjusts volume and Left/Right seeks ten seconds. The console stays quiet while it sends. Press **Y** to hear it there as well.
5. **Play PC sound on the DSi** makes the DSi an output. Select **DSi Music Speaker** in Windows. Your music waits where it stopped. Volume starts at 25%. L and R skip, START plays or pauses, Up/Down changes the PC volume and A mutes. The upper screen shows a clock and a spectrum, or the song of the PC. No app is needed for the sound.
6. To finish, stop audio on the PC and press **B**. Keep the cable in during **Releasing USB** and unplug after **Released. Safe to unplug.** You can then choose the other direction without a power cycle. Cartridge files are not opened and settings stored on the cartridge are not saved until you release. Sticky notes you wrote meanwhile go into the drawer then.
7. The player retries recognition up to three times. If **The PC did not recognize it** appears, replug the cable or try another port and data cable. After **USB session lost**, A retries and B releases. If **A console timer is in use** appears after Wi-Fi, release and relaunch the player. If **The cartridge is silent** appears, unplug the USB cable first, then turn the console off and on. The DSpico firmware can start USB three times per power-on, once for each launch of the player. After that, **No more USB starts** asks for the same power cycle. Switching direction without leaving the player does not count. Other USB homebrew uses up the same starts without the player knowing, so power-cycle after running any. Wi-Fi and USB audio are not used together.
8. If you see **RPI-RP2**, it is the DSpico bootloader. Copy nothing to it, eject it and start the ROM on the DSi first. This build does not expose cartridge storage or drive headphones directly. The screenshots come from a simulated DSpico. Audio in both directions is confirmed on a real DSpico with a PC, and from an iPad to the DSi.

### PC remote and volume

While the DSi plays PC sound it is also a remote control for the PC. There is nothing to install. It sends the same signals as the media keys of a keyboard, so it works with music apps and browsers that listen to those.

| DSi button | What it does |
|---|---|
| **L / R** | Previous / next track on the PC, also with the lid closed |
| **START** | Play or pause on the PC. Wakes a sleeping PC that allows it. |
| **Up / Down** | PC volume. The DSi follows. |
| **Volume buttons** | Same as Up / Down. Each press moves the PC volume once. |
| **Left / Right** | Ten seconds back / forward on the PC, only with song info |
| **A** | Mute and unmute |
| **Y / X** | Another view on the upper screen / Drawer |
| **B** | Release |

- **There is one volume.** Moving the slider in Windows changes the DSi, and the buttons of the DSi move the slider. The sound is never turned down twice.
- **It always starts quietly.** Even when Windows remembers 100%, the DSi starts at 25%, or at the Windows value if that is lower. The number on the DSi is then smaller than the slider. Every step up brings the DSi 5% closer until both match, and from there they move together. Turning down lowers both in proportion. It never jumps to loud.
- **The volume buttons set the PC volume too.** Press the buttons on the side of the DSi and the Windows slider moves, while the console's own amplifier stays where it was when you connected. With Windows already at 100%, the louder button raises the amplifier instead. Releasing USB restores the console volume you started with. This works on DSi and DSi XL. With the remote off, or in the other direction, the buttons change only the console as before.
- **With the lid closed** the sound goes on and L / R still skip tracks. Turn on **Lid lock** in Settings if they get pressed in a bag. Opening the lid no longer interrupts the sound while the screens are redrawn.
- **If the PC does not answer** within about 0.3 seconds, the DSi changes its own volume. Devices that ignore volume keys can still be used.
- The remote keeps working while the PC is paused. When you see **PC sound is paused**, START goes on.
- Drawing the spectrum comes after receiving the sound. When little sound is waiting, the picture pauses first.

**Resting together.** About two seconds after the PC goes to sleep, both DSi screens turn off, and they come back when the PC wakes. Unplugging the cable looks the same to the DSi. Any button lights the screens, for 30 seconds if you leave it alone. **START wakes the PC** appears only when Windows has allowed this device to wake it.

**Sleep.** The sleep timer under Settings → Sound and the timer on the desk pause the PC as well when their time is up. The remote has to be on for that.

**Turning the remote off.** Press A on the third row of the USB menu to choose one of three. The choice is remembered.

| Third row | What it does |
|---|---|
| **Remote and song info** | The first setting. The remote, and the title, cover, lyrics and notes the PC app sends. |
| **Remote only** | Sound and the remote, without song info. |
| **Remote: off** | The plain speaker of 0.60 and earlier. The PC receives no buttons and the volume changes on the DSi only. Use this if a PC has trouble with the new device. |

**First connection.** With the remote on, Windows sees a new device. The name is still **DSi Music Speaker**, but Windows sets it up once and you may have to choose it as the output again. The three settings are different devices to Windows, with their own volume and default output.

**Checked on hardware.** Up / Down and the Windows volume following each other, L / R skipping tracks and sound with the lid closed were confirmed on a real DSi with 0.61.0-alpha.1. Version 0.61.0-alpha.2, with the volume buttons and the lid-opening fix, mostly worked well on a real DSi too. Resting with the PC, waking it, and everything added after that, meaning song info, tone and the drawer during a connection, have only been tested on a virtual console.

### The PC's song on the DSi

| PC sound and its large buttons | Tone | A note from the PC |
|:---:|:---:|:---:|
| ![The song of the PC and its controls](images/en-usb-desk.png) | ![EQ, mode and delay](images/en-usb-desk-tone.png) | ![A note open on the screen](images/en-usb-desk-note.png) |

While the DSi plays PC sound, it can show the title, cover and lyrics of the song on the PC. **This is off in the PC app at first.**

1. On the PC open `PC/DSi-Music.exe` and turn on **Connect (F5) → Now playing → Send what I'm playing to the DSi**. You can minimize the app.
2. Check that the third row of the USB menu says **Remote and song info**, then start **Play PC sound on the DSi**.
3. Play something on the PC. It can be this app, or another music app or browser that shows up in the media controls of Windows.

The upper screen is the same play page as for songs of the DSi. **Y** changes between cover, lyrics and analyzer. Without a song there is a clock and a spectrum. The lower screen has the seek bar and large buttons. The seek bar moves only if the music app on the PC allows it. The four tabs at the top lead to **PC sound, Desk, Note and Toys**.

Text sent with **Stick a note** in the PC app opens on the DSi. Any button folds it away, and it stays in the drawer as a sticky note on that song. Notes you once stuck to a song on the DSi appear too, if title and artist match.

Song info travels over the USB cable or the paired Wi-Fi link only, never to the internet. Neither side writes titles down. The exceptions are [Songs of the month](Drawer.md#songs-of-the-month) and the [history of PC songs](Desktop.en.md#now-playing), if you turned them on yourself. With both on, only the PC counts its songs, so nothing is counted twice. **Merge** brings them into the songs of the month on the console.

### Tone and delay of the PC's sound

**Tone** opens settings for the sound of the PC only.

| Row | Choices |
|---|---|
| **EQ** | Off, or a preset of the player |
| **Mode** | Off, Radio, Cassette, 8-bit, Karaoke |
| **Delay** | **Steady** collects about 52 ms of sound before playing it, **Quick** about 31 ms. Choose Steady if the sound breaks up. |

These numbers are what waits inside the DSi. The time Windows takes to hand over the sound is not in them.

### The drawer during a connection

**X** opens the [drawer](Drawer.md#drawer). What works depends on where the player was started.

| | Started from the internal SD | Started from the cartridge |
|---|---|---|
| Notes and drawings | Work as usual | Open after the connection |
| Sticky notes | Work as usual | Up to 16 new ones wait in memory and go into the drawer when the connection ends |
| Desk | Works as usual | Works. The to-do list and countdown days are read-only |
| Toys | Work as usual | Those that were taken into memory |
| Voice, Lyrics, Mixtape | Open after the connection | Open after the connection |

Started from the cartridge, the player shows **Packing the toys** for a moment before it connects. It takes the notes on your songs, the to-do list and the toys into memory. **Notes that have not reached the card are lost if you turn the console off.** Release with B and wait for **Notes put into the drawer** first.

**No title or lyrics.** If sound and remote work but no title appears, check the third row of the USB menu and the switch under **Now playing** in the PC app, which also shows what is going on. If it says **Transfer keeps failing**, plug the cable in again. Lyrics come only from songs in the library of the PC app and from the `.lrc` folder you chose, never from the internet. **No memory for the toys now** means that little memory was left. End the connection, start the player again and connect.

When streaming PC sound to the DSi, a delayed start or resume can trim roughly the first 30 ms of incoming audio. This avoids a pitch rise while the playback clock settles. For short sounds, connect the USB session before starting playback on the PC.

Alpha.2 did not connect on a physical DSpico. Both directions ended in **The cartridge did not answer**, Windows reported a recognition failure and cartridge files could not be read until a power cycle. The cartridge can hold only one more command while it handles the current one, and alpha.2 sent commands too quickly right after starting USB. It also handed over the 100-byte configuration Windows reads as one transfer, while the firmware sends at most 64 bytes at a time on that channel, so recognition could not finish. The player now splits it into packets, waits for each command, keeps the controller running when you release USB and compares the cartridge and card before it opens files again.

**Delay when listening on the PC.** On a simulated link that follows the firmware timing, sound reached the PC output after about 113 ms before and about 61 ms now. Outputs that allow shorter periods came down to about 46 ms. Some buffering is always needed. The app shows an estimate while it plays, without the delay of the output device itself. Bluetooth headphones usually add 100 ms or more, so use a wired pair if the delay bothers you. The new delay, the quiet console speaker and automatic start have not been checked on hardware yet.

## 곡 정보의 형식 · Song messages

프로그램을 만드는 사람을 위한 설명이다. PC 앱과 DSi가 노래 정보를 주고받는 형식의 1판이며, 숫자는 모두 리틀 엔디언이다. 받는 쪽은 모든 값을 검사하고 모르는 것은 무시한다.

This part is for programmers. It describes version 1 of the messages that carry the song between the PC app and the DSi. All numbers are little endian. The receiver checks everything and ignores what it does not know.

**USB.** 제품 번호 `5D1D`는 리모컨 스피커 `5D1C`에 앱용 HID 모음을 더한 장치다. 보고서 1은 미디어 키, 2와 3이 아래의 메시지다. / Product number `5D1D` is the speaker with remote, `5D1C`, plus an HID collection for the app. Report 1 carries the media keys, 2 and 3 the messages below.

| Report | Usage page / usage | Way | Bytes after the ID |
|---|---|---|---|
| 1 | `0x0C` / `0x01` | DSi → PC | 1 |
| 2 | `0xFF44` / `0x01` | PC → DSi, SET_REPORT | 63 |
| 3 | `0xFF44` / `0x01` | DSi → PC, interrupt | 15 |

앱은 보고서 2를 4 ms에 하나까지만 보낸다. / The app sends at most one report 2 every 4 ms.

### 조각 · Pieces (report 2)

| Byte | 뜻 | Meaning |
|---|---|---|
| 0 | 종류 | kind |
| 1 | 번호 1~255. 같은 종류의 새 내용마다 바뀐다 | serial, a new one for each new object of the kind |
| 2–3 | 전체 바이트 수. 0은 ‘없음’ | bytes of the whole object, 0 = there is none |
| 4–5 | 이 조각의 위치 | offset of this piece |
| 6 | 이 조각의 바이트 수, 0~56 | bytes in this piece, 0 to 56 |
| 7–62 | 내용 | data |

조각은 순서대로 온다. 위치가 맞지 않으면 버리고 RETRY로 답한다. 번호가 바뀌면 처음부터 다시 받는다. 노래가 바뀌면 STATE, SONG, 그다음 LYRICS와 COVER를 조금씩 보내고, 상태가 바뀌면 그 사이에 STATE를 넣는다.

Pieces come in order. One with an unexpected offset is dropped and answered with RETRY. A new serial starts over. After a new song come STATE and SONG, then LYRICS and COVER in small portions, with STATE in between when something changes.

| Kind | 내용 | Contents |
|---|---|---|
| 1 HELLO | `u8 1`, `u8 flags`(1 쪽지, 2 탐색, 4 PC가 들은 횟수를 셈), 이름 32바이트까지. 답이 올 때까지 1초마다, 그 뒤 5초마다 | `u8 1`, `u8 flags` (1 notes, 2 seeking, 4 the PC counts plays itself), a name of up to 32 bytes. Every second until answered, then every 5 s |
| 2 STATE | 16바이트: `u8` 상태(0 없음, 1 재생, 2 일시정지, 3 정지), `u8` 할 수 있는 일(1 탐색, 2 다음, 4 이전, 8 일시정지), `u8` SONG의 번호, `u8 0`, `u32` 위치 ms, `u32` 길이 ms(0 모름), `u32` 2000년부터의 현지 시각(초) | 16 bytes: `u8` status (0 nothing, 1 playing, 2 paused, 3 stopped), `u8` what can be done (1 seek, 2 next, 4 previous, 8 pause), `u8` serial of SONG, `u8 0`, `u32` position ms, `u32` length ms (0 unknown), `u32` local time in seconds since 2000 |
| 3 SONG | 제목, 가수, 앨범, 앱 이름. UTF-8, 하나마다 0으로 끝남. 480바이트까지 | title, artist, album, player in UTF-8, each ended by 0. Up to 480 bytes |
| 4 COVER | `u16 96`, `u16 96`, 96×96픽셀 BGR555(15번 비트 1). 모두 18,436바이트 | `u16 96`, `u16 96`, 96×96 pixels in BGR555 with bit 15 set. 18,436 bytes in all |
| 5 LYRICS | 줄마다 `u32 ms`, `u8 n`, UTF-8 n바이트. `0xFFFFFFFF`는 시각 없음. 24,000바이트까지 | each line `u32 ms`, `u8 n`, n bytes of UTF-8. `0xFFFFFFFF` = not timed. Up to 24,000 bytes |
| 6 NOTE | `u8` 색 0~4, `u8 0`, UTF-8 400바이트까지 | `u8` colour 0 to 4, `u8 0`, up to 400 bytes of UTF-8 |
| 7 BYE | 앱을 닫음 | the app closes |

DSi는 12초 동안 아무것도 오지 않으면 노래를 잊는다. / The DSi forgets the song after 12 s without a message.

### 답 · Answers (report 3)

`u8` 종류, `u8` 번호, 내용이다. / `u8` kind, `u8` serial, data.

| Kind | 내용 | Contents |
|---|---|---|
| 1 HELLO | `u8 1`, `u8`(1 = 쪽지를 저장할 수 있음) | `u8 1`, `u8` (1 = notes can be kept) |
| 2 RETRY | `u8` 종류, `u8 0`, `u16` 다시 보낼 위치 | `u8` kind, `u8 0`, `u16` offset to go on from |
| 3 SEEK | `u32` ms | `u32` ms |
| 4 PAUSE, 5 PLAY | 미디어 키와 달리 번갈아 바뀌지 않는다 | unlike the media key they never toggle |
| 6 NOTE_DONE | `u8`: 0 저장, 1 보여 주기만 함, 2 거절. 번호는 그 NOTE의 것 | `u8`: 0 saved, 1 only shown, 2 refused. Its serial is that of the NOTE |
| 7 WANT | `u8` 다시 받고 싶은 종류 | `u8` kind that is wanted again |
| 8 NEXT, 9 PREVIOUS | 곡 넘기기 | skip |
| 10 VOLUME | `i8` 단계. 한 단계는 PC의 음량 키 한 번이고 50까지 | `i8` steps. One is a press of a volume key on the PC, 50 at most |
| 11 MUTE | 음소거 키와 같다 | the same as the mute key |

**Wi-Fi.** 등록된 [Wi-Fi 연결](WiFi.md)의 요청 23이 63바이트 보고서를 여러 개 이어서 싣고, 답에는 15바이트 답이 있는 대로 이어진다. TLS로 암호화되고 순서가 지켜져 RETRY는 쓰이지 않는다. VOLUME과 MUTE는 Wi-Fi에서만 쓴다. 케이블이 있으면 Wi-Fi 쪽은 BYE를 받고 쉰다.

**Wi-Fi.** Request 23 of the paired [Wi-Fi link](WiFi.md#pc-remote) carries any number of the 63-byte reports one after the other, and is answered with all waiting answers of 15 bytes. TLS keeps them private and in order, so RETRY does not occur. VOLUME and MUTE are used over Wi-Fi only. While there is a cable, Wi-Fi gets BYE and stays quiet.
