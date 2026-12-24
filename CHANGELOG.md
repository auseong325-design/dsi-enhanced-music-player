# DSi Fliptune · DS Fliptune · Windows 1.0.0

A music player for the Nintendo DSi and the 3DS family, a smaller edition for the DS and DS Lite, and an app for Windows. [See what it does, with pictures](https://github.com/auseong325-design/fliptune/blob/main/README.md)

**Choose your download. / 기기에 맞는 파일 하나를 받으세요.**

| Device / 기기 | Download / 다운로드 |
|---|---|
| DSi · DSi XL · 3DS family / 3DS 계열 | [DSi-Music-1.0.0-SD.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/DSi-Music-1.0.0-SD.zip) |
| The same with the Windows app / Windows 앱 포함 | [DSi-Music-1.0.0.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/DSi-Music-1.0.0.zip) |
| DS · DS Lite · DS mode | [DS-Music-1.0.0-NTR.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/DS-Music-1.0.0-NTR.zip) |

On the 3DS family, start the DSi file through TWiLight Menu++. / 3DS 계열에서는 DSi용 파일을 TWiLight Menu++로 실행하세요.

**Guides:** [Quick start](https://github.com/auseong325-design/fliptune/blob/main/distribution/QuickStart.en.md) · [Player](https://github.com/auseong325-design/fliptune/blob/main/docs/DSi-Music/Guide.en.md) · [Themes](https://github.com/auseong325-design/fliptune/blob/main/docs/DSi-Music/Themes.en.md) · [Drawer](https://github.com/auseong325-design/fliptune/blob/main/docs/DSi-Music/Drawer.md#drawer) · [Toys](https://github.com/auseong325-design/fliptune/blob/main/docs/DSi-Music/Toys.md#toy-box) · [Books, photos and video](https://github.com/auseong325-design/fliptune/blob/main/docs/DSi-Music/Media.en.md) · [Windows app](https://github.com/auseong325-design/fliptune/blob/main/docs/DSi-Music/Desktop.en.md) · [USB audio](https://github.com/auseong325-design/fliptune/blob/main/docs/DSi-Music/USB.md#english-quick-start) · [DS and DS Lite](https://github.com/auseong325-design/fliptune/blob/main/docs/DSi-Music/DS.md#getting-started-on-a-ds-or-ds-lite) · [Theme gallery](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/Theme-Gallery.html)

<details>
<summary><b>한국어 설명 펼치기</b></summary>

[서랍](https://github.com/auseong325-design/fliptune/blob/v1.0.0/docs/DSi-Music/Drawer.md) · [장난감](https://github.com/auseong325-design/fliptune/blob/v1.0.0/docs/DSi-Music/Toys.md) · [USB](https://github.com/auseong325-design/fliptune/blob/v1.0.0/docs/DSi-Music/USB.md) · [Windows](https://github.com/auseong325-design/fliptune/blob/v1.0.0/docs/DSi-Music/Desktop.md) · [음악 형식](https://github.com/auseong325-design/fliptune/blob/v1.0.0/docs/DSi-Music/Formats.md) · [DS / Lite](https://github.com/auseong325-design/fliptune/blob/v1.0.0/docs/DSi-Music/DS.md) · [테마 갤러리](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/Theme-Gallery.html)

0.54에서 갱신할 때는 `roms/dsi_music.nds`와 PC 앱만 바꾸면 됩니다. DS·DS Lite는 `roms/ds_music.nds`를 바꾸고 `_dsmusic/codecs` 폴더를 카드에 합치세요. 테마와 설정은 그대로 씁니다. 카드는 먼저 백업하세요.

0.61부터 0.65까지는 개발하면서 시험만 하고 공개하지 않았습니다. 아래는 0.54.0-alpha.10에서 달라진 점입니다.

## 새 이름, DSi Fliptune

![오르골 상자가 흰 선으로 그려진 뒤 색이 입혀지는 시작 화면](docs/DSi-Music/images/opening.gif)

- **이름**　DSi판과 Windows 앱은 **DSi Fliptune**, DS판은 **DS Fliptune**입니다. DSi Music과 DS Music이 바뀐 이름입니다. 런처와 Windows에는 오르골 상자 아이콘이 나옵니다. 움직이는 아이콘을 지원하는 런처에서는 두 판 모두 상자가 여닫히고, 다른 런처에서는 멈춘 그림으로 보입니다.
- **시작 화면**　켜면 아이콘과 로고가 흰 선으로 그려지고 색이 입혀진 뒤 버전이 나옵니다. 선이 그려지는 동안 화음이 서서히 밝아지고, 그림이 완성되면 종소리 두 번이 울립니다. 그동안 뒤에서 카드를 읽습니다. 아무 버튼이나 누르면 소리까지 건너뜁니다. 소리 크기는 기기의 음량을 따르고, DSi는 **설정 → 소리 → 시작 소리**, DS는 **설정 → 시작 소리**에서 끕니다.
- **PC 로고 옆 아이콘**　창의 **메뉴 ▼ → 로고 아이콘**으로 숨기면 글자 로고만 남습니다.
- **그대로인 것**　`dsi_music.nds`, `ds_music.nds`, `DSi-Music.exe`와 카드의 `_dsimusic`, `_dsmusic` 폴더는 이름을 바꾸지 않았습니다. Windows에 보이는 USB 장치도 **DSi Music Speaker** 그대로라 다시 설정하지 않아도 됩니다.

## 서랍

노래를 들으며 쓰고 그린 것이 그 노래와 함께 남습니다. 나중에 꺼내 **A**를 누르면 그때 듣던 노래가 다시 나옵니다.

| 노래에 붙인 메모 | 오늘의 서랍 | 그림일기 |
|:---:|:---:|:---:|
| ![재생 화면의 스티커 메모](docs/DSi-Music/images/drawer-play.png) | ![서랍 첫 화면](docs/DSi-Music/images/drawer-home.png) | ![도장을 찍은 그림일기](docs/DSi-Music/images/drawer-diary.png) |

| 믹스테이프 | 플립북 | 스티커 사진 |
|:---:|:---:|:---:|
| ![테이프의 A면](docs/DSi-Music/images/drawer-tape.png) | ![여러 장으로 만든 플립북](docs/DSi-Music/images/drawer-flip.png) | ![네 컷 사진 꾸미기](docs/DSi-Music/images/drawer-photo.png) |

- **스티커 메모**　재생 화면의 연필을 누르면 듣는 노래에 붙습니다. 노래의 한순간, 사진과 책의 쪽에도 붙습니다.
- **메모장**　두벌식, 휴대폰, 영문 자판으로 씁니다. 카드의 TXT, MD, LRC, SRT, CSV, M3U8도 **X → 글 고치기**로 고칩니다.
- **그림판과 플립북**　되돌리기, 레이어 두 장, 도트 종이가 있고 그린 과정을 GIF로 저장합니다. 플립북은 300장까지 넘깁니다.
- **그림일기, 녹음, 스티커 사진**　날씨와 도장, 목소리 바꾸기, 네 컷 프레임이 있습니다. 사진은 카드에서 고르거나 카메라로 찍습니다.
- **믹스테이프**　A면이 끝나면 음악이 멈춥니다. **Y**로 뒤집어야 B면이 나옵니다.
- **가사 맞추기와 탁상**　노래를 들으며 LRC를 만들고, 달력, 할 일, D-day, 계산기와 알람을 씁니다. 알람은 플레이어가 켜져 있을 때만 울립니다.
- **카드에 남는 파일**　`Drawer` 폴더에 TXT, PNG, WAV, M3U8로 저장합니다. PC 앱에서는 **F7**로 보고 백업합니다. Wi-Fi로도 주고받습니다.
- **DS·DS Lite**　메모, 그림, 일기와 믹스테이프를 만들고 녹음, 사진과 플립북은 봅니다. 아래의 장난감, 카메라, QR 읽기와 이달의 노래는 DSi에만 있습니다.

## 맨 아래 칸의 장난감

| 맨 아래 칸 | 카세트테이프 | 접는 전화기 |
|:---:|:---:|:---:|
| ![장난감이 놓인 맨 아래 칸](docs/DSi-Music/images/toys-box.png) | ![연필로 감는 카세트테이프](docs/DSi-Music/images/toys-cassette.png) | ![펼친 전화기](docs/DSi-Music/images/toys-phone.png) |

| 눕는 전화기 | 종이비행기 | 무지개 스프링 |
|:---:|:---:|:---:|
| ![TENA에 접속한 눕는 전화기](docs/DSi-Music/images/toys-lying.png) | ![옥상 사이를 나는 종이비행기](docs/DSi-Music/images/toys-plane.png) | ![활 모양으로 선 무지개 스프링](docs/DSi-Music/images/toys-spring.png) |

- **열세 개**　카세트테이프, 접는 전화기, 눕는 전화기, 글쇠 고리, 캡슐 뽑기, 눈 유리구슬, 일회용 사진기, 오르골, 바람개비, 플로피 디스크, CD와 케이스, 물 고리 놀이, 무지개 스프링입니다. 점수나 끝은 없습니다.
- **노래와 함께**　카세트와 CD를 돌리면 듣는 노래가 감깁니다. 라벨에는 그 노래의 제목이, CD 속지에는 표지가 들어갑니다.
- **눕는 전화기와 종이비행기**　2004년 여름의 전화기입니다. 화면을 옆으로 눕히고, 가운데 글쇠를 잘못 누르면 TENA에 접속됩니다. 종료를 연타해 빠져나오거나 게임을 받습니다. 종이비행기가 나는 길은 듣는 노래마다 다르고 최고 기록도 노래마다 남습니다. 요금은 장난이라 실제로 내는 돈이 없고, 인터넷에 접속하지도 않습니다.
- **직접 만든 곡**　오르골의 원통에 핀을 꽂아 곡을 만듭니다. `Drawer/Musicbox`에 TXT로 남고 PC에서 써서 넣어도 됩니다.
- **놓인 그대로**　장난감의 자리와 상태를 기억합니다. 바닥 다섯 가지와 소리 크기를 START에서 고릅니다.

## 카메라, QR, 이달의 노래

| 사진 찍기 | QR 읽기 | 이달의 노래 |
|:---:|:---:|:---:|
| ![카메라 화면](docs/DSi-Music/images/drawer-camera.png) | ![코드를 읽은 화면](docs/DSi-Music/images/drawer-scan.png) | ![한 달 동안 들은 노래](docs/DSi-Music/images/drawer-month.png) |

- **카메라**　일기, 그림판, 플립북, 메모장과 스티커 메모에서 바로 찍어 붙입니다. 사진을 밑에 깔고 따라 그리거나, 오려서 도장으로 만들거나, 노래의 표지로 씁니다.
- **QR 읽기**　주소, 글, 연락처 등을 글로 보여 주고 메모로 저장합니다. 주소를 열거나 접속하지 않습니다. 와이파이 코드의 암호는 가려지고, **암호 보기**를 누르지 않고 저장하면 메모에 들어가지 않습니다.
- **이달의 노래**　**노래 세기**를 켠 뒤부터 많이 들은 다섯 곡을 달마다 보여 주고 믹스테이프로 만듭니다. 처음에는 세지 않습니다.

## PC 소리를 들을 때, DSi가 리모컨

DSpico를 USB로 꽂고 **PC 소리를 DSi로 듣기**를 고르면 됩니다. 리모컨과 음량은 PC에 따로 설치할 것이 없습니다.

| 고르기 | PC의 노래와 단추 | PC에서 붙인 쪽지 |
|:---:|:---:|:---:|
| ![USB 메뉴](docs/DSi-Music/images/usb-start.png) | ![PC의 노래와 조작 단추](docs/DSi-Music/images/usb-desk.png) | ![화면에 펼쳐진 쪽지](docs/DSi-Music/images/usb-desk-note.png) |

- **리모컨**　**L·R**로 이전 곡과 다음 곡, **START**로 재생과 멈춤. PC 음악이 멈춰 있어도, 덮개를 닫아도 동작합니다.
- **음량은 하나**　Windows의 음량 막대와 DSi의 위아래 버튼, 본체 음량 버튼이 함께 움직입니다. 처음에는 언제나 25% 이하로 시작합니다.
- **PC의 노래**　제목과 표지, 가사가 DSi에 나옵니다. PC 앱을 열고 **F5 → 지금 듣는 곡**에서 켭니다. 처음에는 꺼져 있고, 켜도 인터넷에는 보내지 않습니다. PC에서 쓴 쪽지는 그 노래의 스티커 메모로 남습니다.
- **음색과 지연**　PC 소리에 이퀄라이저와 음장을 겁니다. 지연은 **안정**과 **빠름** 가운데 고릅니다.
- **듣는 채로 서랍**　탁상, 메모와 장난감을 엽니다. 카트리지에서 켰을 때 쓴 메모는 연결을 끝낼 때 카드에 들어갑니다. 그 전에 전원을 끄면 없어집니다.
- **함께 쉬기**　PC가 절전에 들어가면 DSi 화면도 꺼집니다. Windows가 허용하면 **START**로 PC를 깨웁니다. 취침 예약은 PC의 재생도 멈춥니다.
- **Wi-Fi로도**　**PC 리모컨**에서 PC의 노래를 보고 넘깁니다. 이때 소리는 PC에서 납니다.
- **리모컨 끔**　USB 메뉴 셋째 줄입니다. 예전과 같은 스피커로 연결됩니다.

## 카드와 PC를 맞추기

| F5 · 맞추기 | F5 · 지금 듣는 곡 |
|:---:|:---:|
| ![카드와 PC를 비교한 맞추기 화면](docs/DSi-Music/images/pc-sync.png) | ![지금 듣는 곡 화면과 쪽지](docs/DSi-Music/images/pc-now.png) |

- **음악**　고른 폴더와 재생 목록에서 새로 생기거나 바뀐 곡만 보냅니다. 끊기면 다음에 이어서 합니다. 카드에서 뺀 곡은 지우지 않고 `_dsimusic/trash`로 옮깁니다.
- **이어 듣기**　DSi에서 멈춘 곳부터 PC에서 듣고, PC에서 듣던 곳부터 DSi에서 듣습니다.
- **서랍 백업**　새로 쓴 것만 PC로 가져옵니다. 양쪽에서 고친 것은 둘 다 남깁니다.
- **들은 노래**　DSi와 PC에서 들은 횟수를 합치고 **이달의 노래**를 그림으로 저장합니다. 기록을 지우면 카드에 합쳐 둔 것도 다음에 합칠 때 지웁니다.

카드를 PC에 꽂아도 되고 Wi-Fi로 연결해도 됩니다. Wi-Fi로 할 때는 본체와 PC 앱이 모두 1.0 이상이어야 합니다.

## 음악과 영상, 문서

| 영상 자막 | 한글 문서 | 표 계산 파일 |
|:---:|:---:|:---:|
| ![영상 위의 자막](docs/DSi-Music/images/drawer-subtitles.png) | ![HWP에서 읽은 순서표](docs/DSi-Music/images/drawer-hwp.png) | ![XLSX로 만든 여행 경비](docs/DSi-Music/images/drawer-xlsx.png) |

- **음악**　DSi에서 110가지, DS·DS Lite에서 107가지 확장자를 변환 없이 엽니다. AAC·HE-AAC, Opus, Vorbis, WMA(Pro·Lossless 포함), ALAC, APE, TTA, WavPack, MP1·MP2, AIFF·CAF, MIDI·RCP, 트래커 34종과 NSF·GBS·SPC·HES·KSS·VGM·SID, BRSTM·BCSTM·BFSTM, SDAT·2SF·NCSF·GSF·PSF가 새로 들어왔습니다.
- **여러 곡이 든 파일**　NSF, SID, SDAT 등을 열면 담긴 곡이 목록이 됩니다. 즐겨찾기와 이어 듣기도 곡마다 따로 기억합니다.
- **MIDI 음색**　`노래.mid` 옆의 `노래.sf2`나 카드의 `/_dsimusic/soundfont.sf2`로 바꿉니다.
- **영상**　DivX·Xvid·H.263 영상을 변환 없이 재생하고, 이름이 같은 SMI·SRT·ASS 자막을 함께 보여 줍니다.
- **문서**　한글(HWP), PPTX, XLSX를 열고 CSV와 Markdown의 표를 맞춰 보여 줍니다. PDF 1.5 이후의 압축된 문서와 일본어 텍스트도 읽습니다. 예전 `.ppm` 움직이는 메모도 봅니다.
- **사진**　큰 사진을 열 때 음악이 끊기던 문제를 고쳤습니다.
- **표지**　큰 표지가 든 곡에서 메뉴를 넘기거나 화면을 누르면 멈추거나 누름이 사라지던 문제를 고쳤습니다. 화면이 먼저 바뀌고 표지는 조금씩 이어서 채워집니다. 한 번 만든 작은 표지는 음악을 듣는 동안에도 카드에 남고, 같은 앨범의 곡은 하나를 함께 씁니다. 느린 탐색도 X·Y와 터치로 바로 멈춥니다.
- **안내**　재생할 수 없는 파일은 이유를 한국어와 영어로 알립니다. **설정 → 기기 → 읽기 검사**에서 카드의 속도도 잽니다.
- **FLAC**　탐색 표가 없는 파일도 바로 탐색하고, 다채널 파일은 스테레오로 섞습니다.

**개발 중에 고친 것**　서랍 첫 화면에 사진이 놓이는 날이면 서랍을 열거나 첫 화면으로 돌아올 때마다 1~2초쯤 멈추던 문제(이제 화면이 바로 나오고 사진은 뒤이어 채워집니다), 접는 전화기를 여닫을수록 조금씩 아래로 돌아가던 문제, 무지개 스프링의 끝을 눌러 넣거나 되돌릴 때 고리가 서로 끼던 문제, 플로피 드라이브의 밑과 뒤가 비어 디스크가 들여다보이던 문제, 바람개비가 마이크에 부는 바람을 잘 알아듣지 못하고 세게 불면 마이크가 꺼지던 문제(이제 꺼내면 늘 켜져 있고, **START → 마이크**에서 민감도를 고릅니다), 플레이어를 카트리지에서 켜면 PC 소리를 듣는 동안 장난감과 메모가 닫히던 문제, 그림판의 선이 긋는 도중에 끊기던 문제, 덮개를 펼 때 PC 소리가 끊기던 문제입니다.

**달라진 제한**　USB로 DSi 소리를 PC에 보낼 때 카트리지의 곡은 메모리에 담아 반복합니다. 담을 수 있는 크기가 한 곡에 10 MiB에서 약 7.5 MiB로 줄었습니다. 서랍과 장난감이 메모리를 함께 쓰기 때문입니다. 넘으면 담을 수 있는 크기를 화면에 알려 줍니다. 본체 SD의 곡에는 이 제한이 없습니다.

**아직 실기에서 확인하지 않은 것**　개발 중에 만든 0.61은 실제 DSi에서 대체로 잘 됐습니다. 그 뒤에 더한 것은 가상 기기와 PC에서만 시험했습니다. 장난감(전화기와 글쇠 고리는 시험판만 확인), 카메라로 붙이기와 QR 읽기, PC의 노래와 음색, 연결 중의 서랍, 맞추기와 PC 리모컨이 그렇습니다. 함께 쉬기와 PC 깨우기, 실제 공유기와의 Wi-Fi 접속, 덮개를 닫았을 때의 알람, DivX·Xvid의 실제 재생 속도도 확인이 필요합니다. 화면은 에뮬레이터와 PC에서 찍었습니다.

</details>

## English

| Player | Lyrics | Theme picker |
|:---:|:---:|:---:|
| ![Now playing in Wheel Classic](docs/DSi-Music/images/en/theme-ipod.png) | ![Synced lyrics in Berry Charm](docs/DSi-Music/images/en/lyrics.png) | ![Covers of the themes](docs/DSi-Music/images/en/themes1.png) |

**Updating from 0.54.** Replace `roms/dsi_music.nds` and the PC program. On the DS, replace `roms/ds_music.nds` and merge the `_dsmusic/codecs` folder onto the card. Themes and settings stay. Back up the card first. 0.61 to 0.65 were only used during development and never published, so this lists what changed since 0.54.0-alpha.10.

**A new name.** DSi Music and the Windows program are now **DSi Fliptune**, DS Music is **DS Fliptune**, and both have a music box as their icon. In launchers that play moving icons the box of either edition opens and closes; every other launcher shows it as a still picture. When the player starts, the icon and the name are drawn in white lines and then colored, with the version below, while the card is read in the background. A soft chord opens up with the lines and two bells ring when the picture is complete. Any button skips both. Turn the sound off under **Settings → Sound → Start sound**, or **Settings → Start sound** on the DS. **Menu ▼ → Logo icon** in the Windows program hides the icon beside its logo. The files `dsi_music.nds`, `ds_music.nds` and `DSi-Music.exe`, the folders on the card and the USB device **DSi Music Speaker** keep their names, so nothing has to be set up again.

**Drawer.** Write or draw while you listen, and the page remembers the song. Press **A** when you find it later and the song plays again. The drawer has sticky notes, a notepad, paint with undo and two layers, a picture diary, flipbooks, mixtapes with two sides, voice notes, a photo booth, a lyrics timer and a small desk with a calendar, to-do list and alarm. The alarm rings only while the player is running. Everything is saved in the `Drawer` folder as TXT, PNG, WAV and M3U8. **F7** in the PC program shows and backs it up. DS and DS Lite can make notes, drawings, diary pages and mixtapes, and open the rest. Toys, camera, QR codes and songs of the month are for the DSi only.

| Drawer | A note on a song | Notes |
|:---:|:---:|:---:|
| ![Drawer](docs/DSi-Music/images/en/drawer.png) | ![Drawing a sticky note for the song](docs/DSi-Music/images/en/sticky.png) | ![Typing a note](docs/DSi-Music/images/en-drawer-memo.png) |

**Toys in the bottom drawer.** A cassette, two phones, key ring, capsule machine, snow globe, film camera, music box, pinwheel, floppy disk, CD and its case, water rings and a rainbow spring. There is no score and no end. Turning the cassette or the CD winds the song you hear, and its title and cover are on them. Set pins in the music box to make tunes, saved as TXT in `Drawer/Musicbox`. The toys stay where you left them. START changes the floor and the volume of their sounds.

**A phone from the summer of 2004.** Its screen lies down sideways. Press the key in the middle by mistake and it connects to TENA. Hammer the end key to get out, or fetch a game. The paper plane has a different way to fly for every song you play, and a best score for each. The bill is a toy: nothing is ever paid, and nothing connects to the internet.

| Bottom drawer | Cassette | Folding phone |
|:---:|:---:|:---:|
| ![The bottom drawer with its toys](docs/DSi-Music/images/en-toys-box.png) | ![A cassette wound with a pencil](docs/DSi-Music/images/en-toys-cassette.png) | ![The phone, open](docs/DSi-Music/images/en-toys-phone.png) |

| Lying-screen phone | Paper plane | Rainbow spring |
|:---:|:---:|:---:|
| ![The phone connected to TENA](docs/DSi-Music/images/en-toys-lying.png) | ![A paper plane between the roofs](docs/DSi-Music/images/en-toys-plane.png) | ![The spring standing as a bow](docs/DSi-Music/images/en-toys-spring.png) |

**Camera, QR codes and songs of the month.** Take a photo right in the diary, paint, flipbooks, notes and sticky notes. Trace it, cut a stamp out of it, or use it as the cover of a song. **Read a QR code** shows addresses, text and contacts as text and saves them as a note. It opens and joins nothing. The password in a Wi-Fi code is hidden and stays out of the note unless you press **Show password** first. **Songs of the month** shows the five songs you played most and makes a mixtape of them. Nothing is counted until you turn on **Counting**.

| Camera | Reading a code | Songs of the month |
|:---:|:---:|:---:|
| ![The camera page](docs/DSi-Music/images/en-drawer-camera.png) | ![A code that was read](docs/DSi-Music/images/en-drawer-scan.png) | ![What was played in a month](docs/DSi-Music/images/en/month.png) |

**A remote for the PC.** With a DSpico on USB, choose **Play PC sound on the DSi**. **L** and **R** skip tracks on the PC, also with the lid closed, **START** plays or pauses, and the volume of Windows and the DSi move as one, starting at 25% or less. Nothing has to be installed for this. The screens go off when the PC sleeps, **START** wakes the PC if Windows allows it, and the sleep timer pauses the PC too. **Remote: off** in the USB menu brings back the plain speaker.

**The PC's song on the DSi.** Open the PC program and turn on **F5 → Now playing**, and the DSi shows title, cover and lyrics. It is off at first and sends nothing to the internet. A note written on the PC stays with the song as a sticky note. **Tone** has an equalizer and sound modes for the PC's sound, and a choice of **Steady** or **Quick** delay. Desk, notes and toys open while you listen. If the player was started from the cartridge, notes go onto the card when you end the connection, and are lost if you turn the power off before that. Over Wi-Fi, **PC remote** shows and skips the PC's songs while the sound stays on the PC.

| The PC's song | Tone and delay | A note from the PC |
|:---:|:---:|:---:|
| ![The PC's song and the buttons](docs/DSi-Music/images/en-usb-desk.png) | ![Equalizer, sound and delay](docs/DSi-Music/images/en-usb-desk-tone.png) | ![A note open on the screen](docs/DSi-Music/images/en-usb-desk-note.png) |

**Sync.** **F5 → Sync** sends only new and changed songs from the folders and playlists you choose, and goes on after an interruption. Songs taken off the card move to `_dsimusic/trash` and are not deleted. Go on with a song on the PC where the DSi stopped, or the other way round. Back up what is new in the drawer. What changed on both sides is kept twice. Merge the plays of both and save the songs of the month as a picture. If you delete the history, what was merged into the card goes at the next merge. It works with the card in the PC or over Wi-Fi, which needs 1.0 or later on both ends.

| Comparing the card and the PC | The songs of a month |
|:---:|:---:|
| ![Sync in the Windows app](docs/DSi-Music/images/en/pc-sync.png) | ![Five songs and the drawings of December](docs/DSi-Music/images/en/pc-month.png) |

**Music.** The DSi player opens 110 file extensions and the DS player 107, without conversion. [Music formats](https://github.com/auseong325-design/fliptune/blob/v1.0.0/docs/DSi-Music/Formats.md#english) lists what each one covers. Files with several songs open as a list, MIDI can use your own SoundFont, and FLAC seeks without a seek table. If a file cannot play, the screen says why. **Settings → Device → Read test** also measures the speed of the card.

**Video, pictures and documents.** DivX, Xvid and H.263 play as they are, with SMI, SRT or ASS subtitles of the same name. Opening a large photo no longer interrupts the music. Songs with large covers no longer hold up the menus or swallow a touch: the screen changes first and the cover fills in after it. Small copies of covers are now kept while music plays too, one for all songs with the same picture. HWP, PPTX and XLSX open as text and tables, and compressed PDF 1.5 files now work. TXT, MD, LRC, SRT, CSV and M3U8 can be edited on the DSi with **X → Edit text**.

| Video with subtitles | Book | Spreadsheet |
|:---:|:---:|:---:|
| ![A turning Earth with a subtitle](docs/DSi-Music/images/en/video.png) | ![Alice's Adventures in Wonderland](docs/DSi-Music/images/en/epub.png) | ![A table of trip costs](docs/DSi-Music/images/en/xlsx.png) |

**Fixed during development.** On days when a photo lay on the first page, the drawer stood still for a second or two each time it was opened or returned to. The page now comes at once and the photo follows. The folding phone turned a little further down each time it was opened and closed. The coils of the rainbow spring got stuck in each other when an end was pushed down or drawn back. The floppy drive had no underside or back, so the disk showed through. The pinwheel often missed blowing, and hard blowing shut the microphone off; it now listens whenever the toy is out, and **START → Microphone** sets how keenly. Toys and notes were shut while listening to the PC when the player was started from the cartridge. Lines in Paint broke off while drawing, and opening the lid interrupted the PC's sound.

**One limit is lower.** When the DSi sends its sound to the PC over USB, a song on the cartridge is held in memory and repeats. It can be about 7.5 MiB, down from 10 MiB, because the drawer and the toys share that memory. If a song is larger, the screen says how much fits. Songs on the internal SD have no such limit.

**Not tested on a real console yet.** The 0.61 builds made during development mostly worked well on a real DSi. What came after it was only tested on a virtual console and a PC: the toys (only trial versions of the phone and the key ring were tried), photos in the drawer and QR codes, the PC's song and tone, the drawer during a connection, sync and the PC remote. Resting with the PC and waking it, Wi-Fi with a real router and on the 3DS family, the alarm with the lid closed, and DivX or Xvid at full speed need a check too. Screens come from emulators and a PC build of the same screen code.

## Source and credits / 소스와 고지

같은 릴리스의 [Source.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/Source.zip)에 두 플레이어와 Windows 앱의 전체 소스, 수정한 구성 요소와 빌드 방법이 들어 있습니다. LGPL 구성 요소를 고쳐 다시 링크할 때도 이 소스를 씁니다. 받은 파일은 [SHA256SUMS.txt](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/SHA256SUMS.txt)로 확인하세요. 알파판에서 쓰던 저장소 이름은 `dsi-enhanced-music-player`이고, 예전 주소는 이곳으로 이어집니다.

[Source.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/Source.zip) holds the complete source of both players and the Windows app, the modified components and the build instructions. Use it to relink the players with modified LGPL components. Check your download against [SHA256SUMS.txt](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/SHA256SUMS.txt). The repository was called `dsi-enhanced-music-player` during the alpha releases, and its old address leads here.

[Credits](https://github.com/auseong325-design/fliptune/blob/v1.0.0/distribution/CREDITS.md) · [Notices](https://github.com/auseong325-design/fliptune/blob/v1.0.0/NOTICE.txt) · [Build](https://github.com/auseong325-design/fliptune/blob/v1.0.0/BUILD.md)

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved. Independent homebrew, not affiliated with Nintendo.

# DS Music · DSi Music · Windows 0.54.0-alpha.10

## DS · DS Lite · DSi · Windows x64

**기기에 맞는 파일 하나를 받으세요. / Choose your download.**

| 기기 / Device | 다운로드 / Download |
|---|---|
| DSi + Windows x64 | [DSi-Music-0.54.0-alpha.10.zip](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.10/DSi-Music-0.54.0-alpha.10.zip) |
| DSi 카드 전용 / SD only | [DSi-Music-0.54.0-alpha.10-SD.zip](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.10/DSi-Music-0.54.0-alpha.10-SD.zip) |
| DS · DS Lite · DS mode | [DS-Music-0.54.0-alpha.10-NTR.zip](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.10/DS-Music-0.54.0-alpha.10-NTR.zip) |

[테마 22종 오프라인 갤러리 / Theme gallery](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.10/Theme-Gallery.html) · [DSi 설명서](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.10/docs/DSi-Music/Guide.md) · [English guide](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.10/docs/DSi-Music/Guide.en.md) · [DS / Lite](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.10/docs/DSi-Music/DS.md)

먼저 카드를 백업하세요. 통합 ZIP은 SD 폴더 안의 roms와 _dsimusic를 카드 루트에 합치고 PC 폴더는 Windows에 둡니다. 기존 설정과 음악, 직접 만든 테마는 보존하세요. 이미 이번 게시물에서 DS용 alpha.10을 받았다면 NDS 실행 파일은 그대로 사용하셔도 됩니다.

## 무엇이 달라졌나요? · alpha.7 → alpha.10

DSi에서 같은 검색어 ‘여름’을 선택한 화면입니다. 곡을 고르면 테마의 표지와 가수 정보가 보이고 아래 화면에 곡 목록이 남습니다. 화면 설정에는 보호기 선택 화살표와 미리 보기를 배치했습니다. DS판은 기존의 파일 목록 위주 화면에 앨범 표지와 곡 정보를 더했습니다.

| DSi · alpha.7 | DSi · alpha.10 |
|:---:|:---:|
| ![DSi · alpha.7](docs/DSi-Music/images/a7-keys-result-ko.png) | ![DSi · alpha.10](docs/DSi-Music/images/keys-result-ko.png) |

| 화면 설정 · alpha.7 | 화면 설정 · alpha.10 |
|:---:|:---:|
| ![화면 설정 · alpha.7](docs/DSi-Music/images/a7-lagoon-settings.png) | ![화면 설정 · alpha.10](docs/DSi-Music/images/lagoon-settings.png) |

| 버튼 지정 · alpha.7 | 버튼 지정 · alpha.10 |
|:---:|:---:|
| ![버튼 지정 이전](docs/DSi-Music/images/a7-actions-ko.png) | ![버튼 지정 이후](docs/DSi-Music/images/actions-ko.png) |

| DS Lite · alpha.7 | DS Lite · alpha.10 |
|:---:|:---:|
| ![DS Lite · alpha.7](docs/DSi-Music/images/a7-ds-aqua.png) | ![DS Lite · alpha.10](docs/DSi-Music/images/ds-lagoon.png) |

*본체 화면은 가상 카드로 실행한 melonDS 캡처입니다. DS판은 각 버전의 시험곡이 다릅니다. / Emulator captures. DS examples use different test tracks.*

## DSi · 보관함과 검색

- 테마별 색상과 그림, 글자 배치를 검색 결과와 보관함에 적용했습니다. 가수·앨범·장르, 즐겨찾기와 최근 재생을 탐색할 때 위 화면이 선택한 항목에 맞춰 바뀝니다.
- 두벌식과 초성으로 곡을 찾고, 결과 목록과 선택한 곡의 정보를 오갈 수 있습니다. 재생목록 이름을 입력할 때 저장할 곡을 미리 보여 줍니다.
- 테마 선택, 버튼 지정, 조작 설정과 재생 메뉴의 선택 표시를 다듬었습니다.

| Luna XP · 검색 | Matrix MD · 초성 | Amp 98 · 곡 정보 |
|:---:|:---:|:---:|
| ![Luna XP · 검색](docs/DSi-Music/images/a10-luna.png) | ![Matrix MD · 초성](docs/DSi-Music/images/a10-matrix.png) | ![Amp 98 · 곡 정보](docs/DSi-Music/images/a10-classicamp.png) |

| Tape Deck · 보관함 | 목록 이름 입력 | 저장한 목록 |
|:---:|:---:|:---:|
| ![Tape Deck · 보관함](docs/DSi-Music/images/a10-tape.png) | ![목록 이름 입력](docs/DSi-Music/images/save-ko.png) | ![저장한 목록](docs/DSi-Music/images/library-saved.png) |

### 네 가지 새 화면 보호기 / Four new screen savers

설정 → 화면 → 화면 보호기에서 선택하고 미리 볼 수 있습니다. 기존 시계와 곡 정보도 유지했습니다.

| 바늘시계 / Analog | 턴테이블 / Vinyl |
|:---:|:---:|
| ![바늘시계 / Analog](docs/DSi-Music/images/saver-analog.png) | ![턴테이블 / Vinyl](docs/DSi-Music/images/saver-vinyl.png) |

| 호숫가 / Night | 카세트 / Cassette |
|:---:|:---:|
| ![호숫가 / Night](docs/DSi-Music/images/saver-night.png) | ![카세트 / Cassette](docs/DSi-Music/images/saver-cassette.png) |

## Windows x64

DSi alpha.10과 같은 테마 묶음으로 Windows 앱을 다시 빌드했습니다. 상태 표시줄에 이전 버전이 남아 있던 문제를 고쳤습니다. 음악 감상과 변환, Wi-Fi 전송, DSpico USB 오디오를 한 앱에서 사용하세요. 카드에 직접 넣을 DS용 영상은 별도 도구로 만들 수 있습니다. Python 3과 FFmpeg·ffprobe 설치 후 PC 폴더에서 실행하세요.

`python Converter/to_dpg.py input.mp4 output.dpg`

아래는 **같은 alpha.10**에서 F6 → 흐림을 바꾼 화면입니다. / Same Windows build, two blur settings.

| 흐림 켬 / Blur on | 흐림 끔 / Blur off |
|:---:|:---:|
| ![흐림 켬 / Blur on](docs/DSi-Music/images/a10-pc-soft.png) | ![흐림 끔 / Blur off](docs/DSi-Music/images/a10-pc-sharp.png) |

## DS · DS Lite

| 한글 검색 | 스펙트럼 | 책갈피 |
|:---:|:---:|:---:|
| ![한글 검색](docs/DSi-Music/images/ds-search.png) | ![스펙트럼](docs/DSi-Music/images/ds-scope.png) | ![책갈피](docs/DSi-Music/images/ds-mark.png) |

카드 백업 후 ZIP의 `roms/ds_music.nds`를 교체하세요. 테마 18개를 더 쓰려면 `_dsmusic/skins/`만 카드 최상위의 같은 경로에 합치세요. 설정과 즐겨찾기는 그대로 두세요. DLDI 지원 런처가 필요합니다.

### 공개 alpha.7 이후 변경 사항

- **재생 화면과 22가지 테마** — 96×96 표지, 가사 배경, 테마별 버튼과 목록 색상을 적용했습니다. Lagoon CD, Amp 98, Tape Deck, Luna XP는 내장입니다. SELECT + Y로 전환합니다.
- **음악과 가사** — 정수 PCM WAV, M3U·M3U8, 내장 JPEG와 cover.jpg, 시간에 맞춰 넘어가는 LRC 가사, 15·30·60분 취침 예약을 추가했습니다. SELECT로 가사, SELECT + ↓로 예약을 엽니다.
- **검색** — SELECT + ↑로 현재 목록의 파일명을 찾습니다. 한글 두벌식, 초성, 영문을 지원합니다. 달빛은 ㄷㅂ으로도 찾을 수 있습니다.
- **시각화와 보호기** — SELECT + →로 실제 음원의 16대역 스펙트럼을 엽니다. SELECT + ←로 벽시계·레코드·별밤을 고르고 SELECT + START로 미리 봅니다.
- **사진과 독서** — JPEG·BMP·PNG·GIF, 5초 슬라이드 쇼, TXT·MD와 문서 24개의 마지막 쪽 및 책갈피를 지원합니다. 문서에서 SELECT + X로 책갈피를 표시하고 SELECT + A로 돌아갑니다.
- **트래커와 칩 음악** — MOD·XM·S3M·NSF·GBS·VGM을 22.05 kHz로 합성합니다. 파일당 512 KiB, 트래커 16채널까지입니다. NSF는 기본 APU만 지원하며 NSF·GBS는 기본 곡을 재생합니다. 복잡한 곡과 일부 음원 칩에는 제한이 있습니다.
- **DPG 영상** — 최대 256×192 MPEG-1과 MP2 또는 무음 조합을 지원합니다. Python과 FFmpeg·ffprobe 설치 후 PC에서 `python tools/to_dpg.py input.mp4 output.dpg`로 192×144, 10fps 파일을 만드세요.
- **안정성** — 재생 버퍼를 우선 채우고 압축한 스킨을 VRAM에 직접 풉니다. NSF 채널 배열 초과 쓰기와 영상 재생 중 짧은 START 입력을 놓치는 문제를 고쳤습니다.

melonDS의 DS 모드에서 120개 판정과 덮개 시험을 통과했습니다. 실물 DS·DS Lite와 카트리지별 호환성은 아직 확인하지 못했습니다. 큰 폴더에서는 메모리가 부족할 수 있습니다.

### English · Changes since public alpha.7

This update covers DS, DS Lite, DSi and Windows x64. Back up your card. For the combined package merge the contents of SD into the card root and keep PC on Windows. Existing NTR alpha.10 users can keep their ROM.

- DSi search, library, playlist naming, button settings and playback menus now use the selected theme. Preview the analog clock, turntable, lakeside night and cassette in Display settings.
- The Windows companion was rebuilt with the matching theme set. The status bar now reads the version from the application. The package also includes a separate Python/FFmpeg converter for DS movies. The two desktop shots compare the existing blur option.
- DS and DS Lite use the NTR ZIP. Keep settings and favorites, replace `roms/ds_music.nds` and merge `_dsmusic/skins/` at the card root. A DLDI-compatible launcher is required.

- Four built-in themes and 18 optional skins, 96×96 cover art, timed LRC lyrics, PCM WAV, M3U/M3U8 and sleep timers.
- Search file names in the current list with SELECT + Up. The touch keyboard accepts Korean initials, Hangul and Latin letters.
- Live 16-band spectrum, analog clock, vinyl and night skyline savers. Read TXT/MD with bookmarks or browse JPEG/BMP/PNG/GIF with a slideshow.
- MOD/XM/S3M up to 16 channels, base-APU NSF, GBS and uncompressed VGM. Maximum 512 KiB each. NSF and GBS play the default song. Chip compatibility varies.
- DPG movies up to 256×192 with MPEG-1 and MP2 or silence. The included Python converter uses FFmpeg and ffprobe to produce 192×144 video at 10 fps.
- Passed 120 melonDS checks and lid tests. Physical consoles and cartridges remain unverified.

### Source and credits

Source.zip contains the tagged source. Relink.zip provides ARM objects and the Rust archive for relinking with modified Game_Music_Emu. See player/ntr/vendor/README.md. Thanks to Game_Music_Emu (LGPL 2.1), libxmp-lite (MIT), Helix, dr_flac, BlocksDS and the other projects credited in the package. Helix DNA Client technology included.

# DS Music · DSi Music 0.54.0-alpha.7

**공개 알파** · [English quick start](distribution/QuickStart.en.md) · English notes below

이제 아래 화면의 휠을 돌려 위 화면에서 노래를 고를 수 있습니다. PC에서는 앨범 표지를 넘겨 듣거나 **F6 → 흐림**으로 본체의 부드러운 질감과 선명한 그래픽을 전환할 수 있습니다. 직전 공개판 **alpha.2**에서 보관함이 비거나 DSpico USB 연결이 실패하던 문제도 고쳤습니다.

| Wheel Classic · 곡 고르기 | SilverMix 7 · 앨범 보관함 |
|:---:|:---:|
| ![휠로 곡을 고르는 화면](docs/DSi-Music/images/pc-ipod-songs.png) | ![앨범 표지를 넘겨 듣는 화면](docs/DSi-Music/images/pc-itunes.png) |

## 다운로드와 업데이트

| 실행 환경 | 받을 파일 | 설치 위치 |
|---|---|---|
| DS · DS Lite · DS 모드 | [DS Music 경량판](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.7/DS-Music-0.54.0-alpha.7-NTR.zip) | 카드의 `roms/ds_music.nds` |
| DSi 모드 | [DSi Music SD 전용](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.7/DSi-Music-0.54.0-alpha.7-SD.zip) | `roms/`와 `_dsimusic/`을 카드 최상위에 병합 |
| DSi 모드와 Windows x64 | [DSi Music 통합판](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.7/DSi-Music-0.54.0-alpha.7.zip) | `SD/` 안의 내용은 카드에, `PC/`는 컴퓨터에 |

**alpha.2에서 업데이트하는 경우** 먼저 카드와 PC 앱을 백업하세요. DSi판은 `roms/dsi_music.nds`를 교체하고 `_dsimusic/themes/`에 `ipod`, `itunes`, `classicamp`, `luna`, `diner` 폴더를 추가합니다. PC에서는 `PC/DSi-Music.exe`를 교체하세요. 음악과 설정, 직접 만든 테마, 보관함 기록, Wi-Fi 등록 정보는 보존하세요. 펌웨어를 바꿀 필요가 없습니다.

[한국어 설치 안내](distribution/QuickStart.ko.md) · [DS·DS Lite 안내](docs/DSi-Music/DS.md) · [오프라인 테마 갤러리](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.7/Theme-Gallery.html) · [파일 검증용 SHA-256](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.7/SHA256SUMS.txt)

## 새 테마 5종과 조작법

DSi와 Windows가 공유하는 테마가 17종에서 **22종**으로 늘었습니다. 각 테마에 전용 표지와 조작음 네 가지가 들어 있습니다. 본체에서는 재생 중 **START → X → A**로, PC에서는 **F6**으로 선택합니다.

| 테마 | 달라지는 화면과 조작 |
|---|---|
| **Wheel Classic** | 아래 화면의 휠을 돌려 항목을 고르고 가운데를 눌러 엽니다. **MENU**를 누르면 한 단계 돌아갑니다. 재생 화면에서 휠은 음량을 조절합니다. 가운데를 누르고 돌린 뒤 손을 떼면 곡 안에서 이동합니다. |
| **SilverMix 7** | 은색 재생기와 연녹색 표시창을 적용했습니다. Windows의 **F1**에서 표지와 스크롤바로 앨범을 넘기고, 가운데 표지를 눌러 재생하세요. 목록 보기로도 바꿀 수 있습니다. |
| **Amp 98** | 어두운 조작판에 숫자 시계와 녹색 분석기, 금빛 번개를 배치했습니다. |
| **Luna XP** | 직접 그린 언덕과 하늘, 파란 제목 표시줄, 밝은 색의 메뉴와 재생 버튼을 사용합니다. |
| **Diner 45** | 체커보드 무늬와 주크박스 조명에 맞춰 PC에서 앨범 표지가 레코드판 위에 돌아갑니다. |

**휠로 노래 찾기**　DSi는 **MENU → 음악 → 모든 곡**에서 곡을 고르거나 재생 대기열을 따라갈 수 있습니다. PC는 DS형 보기에서 **MENU → 노래**를 열거나 아티스트와 앨범별로 탐색하세요. 양쪽 모두 휠 좌우를 누르면 이전·다음 곡, 아래쪽을 누르면 재생·일시 정지입니다. PC에서 **Ctrl+L**로 보기 방식을 전환합니다.

## Windows 앱

| 흐림 ON · 기본값 | 흐림 OFF |
|:---:|:---:|
| ![본체 질감](docs/DSi-Music/images/pc-themes.png) | ![선명한 그림](docs/DSi-Music/images/pc-themes-sharp.png) |

- **F6 → 흐림** 한 번으로 22종을 함께 전환합니다. 기존 설정 파일에 이 옵션이 없으면 켜짐으로 시작합니다. 선택은 테마를 바꾸거나 앱을 다시 열어도 유지됩니다.
- **글꼴과 그림**　켰을 때는 본체의 비트맵 글꼴과 96픽셀 표지를 씁니다. 끄면 Windows 글꼴과 원화에서 다시 그린 384픽셀 표지, 최대 4배 해상도 버튼과 2배 해상도 배경을 씁니다. 도트 그림은 원래 격자를 유지합니다.
- **내 음악의 표지**　MP3·FLAC 내장 그림과 폴더 그림을 긴 변 기준 최대 192픽셀 또는 512픽셀로 읽습니다. 설정을 바꿔도 곡은 계속 재생됩니다. 재생 중인 표지와 앨범 목록만 다시 읽으며 원본 파일은 건드리지 않습니다.
- **단추와 막대**　이전·재생·다음 단추 주위의 흰 사각형과 여섯 탐색 타일의 잘린 가장자리를 고쳤습니다. 창 폭을 바꿔도 음량과 재생 막대의 눈금 간격이 유지됩니다.
- **가사**　**Ctrl+Y**로 가사를 보고 **Ctrl+Shift+Y**로 바탕화면 위에 띄웁니다. 곡 옆의 LRC와 파일에 든 가사를 읽습니다. 시간이 있는 줄을 누르면 그 위치로 이동합니다.
- **표시창과 시계**　표시창을 눌러 막대, 파형, 레벨 미터, 테마 그림을 순환합니다. 시계를 누르면 지난 시간과 남은 시간이 바뀝니다.
- **곡 알림과 취침 예약**　재생 메뉴에서 창이 뒤에 있을 때의 곡 알림을 켜거나 15·30·60·90분 뒤 멈추도록 예약합니다. 종료 전 10초 동안 소리가 줄어듭니다.

## DSi 본체와 DSpico USB

- **보관함과 검색**　처음 열 때 본체 SD와 카트리지의 음악을 자동으로 찾습니다. 이전에는 전체 다시 찾기를 누르기 전까지 0곡으로 보일 수 있었습니다. 다음 실행부터는 변경된 파일을 확인하고 읽을 수 없는 폴더는 건너뜁니다.
- **음장**　이퀄라이저에서 **Y**를 눌러 라디오, 카세트, 8비트, 노래방과 끔을 전환합니다. 기본은 끔입니다.
- **화면 보호기**　보호기에서 **X**를 누르면 원래 화면으로 돌아가며 다음부터 보호기가 뜨지 않습니다. **설정 → 화면 → 화면 보호기**에서 끔·시계·곡을 고를 수 있습니다.
- **멈춤 대비**　화면을 끈 뒤 짧은 소리가 반복되고 전원 버튼이 듣지 않던 제보에 대응했습니다. ARM9의 진행이 약 0.33초 동안 멎으면 ARM7이 반복음을 끊고 화면 조명을 켜도록 했습니다. 최초 증상의 원인은 재현하지 못했습니다.
- **USB 연결 복구**　양방향 모두 카트리지 응답 오류로 끝나고 파일명이 물음표로 보이던 문제를 고쳤습니다. 이전 버전에서 이 증상이 있었다면 케이블을 분리하고 전원을 완전히 껐다 켜세요. 파일이 계속 이상하면 삭제하지 말고 먼저 PC에서 백업하세요.
- **DSi → PC**　Windows 앱의 수신 버퍼를 줄이고 연결되면 자동으로 듣도록 했습니다. 연결 화면에서 자동 재생을 끌 수 있습니다. 본체와 PC에서 소리가 겹치지 않도록 송출 중 본체 스피커를 기본으로 끕니다. **Y**로 다시 켤 수 있습니다.
- **테스트 범위**　이전 수정판에서 실제 DSpico와 PC의 양방향, iPad → DSi 방향을 사용자 기기로 확인했습니다. 기존 모의 연결에서 약 113 ms였던 PC 수신 지연은 이번 시험에서 10 ms 주기 기준 60~63 ms, 3 ms 주기 기준 45~46 ms였습니다. PC 부하를 높인 모의 시험에서는 1~4회 끊김이 관측됐습니다. 실제 지연은 출력 장치에 따라 달라지며 이번 빌드의 실기 재측정과 장시간 재생 검증은 남아 있습니다.

## English

**Public alpha, changes since alpha.2.** DSi Music now shares 22 skins with the Windows player. The separate DS Music build for DS and DS Lite retains its lightweight interface and four built-in colors.

**Choose one download** from the table above. Use **NTR** for DS, DS Lite or DS mode, **SD** for a DSi in TWL mode, or the **combined package** for DSi and Windows x64. Back up your card first. From alpha.2, replace `roms/dsi_music.nds` and `PC/DSi-Music.exe`, then add `ipod`, `itunes`, `classicamp`, `luna` and `diner` under `_dsimusic/themes/`. Keep your music, settings, custom skins and Wi-Fi pairing. No firmware update is required.

- **Wheel Classic** brings the wheel to menus and song lists. On DSi, choose **MENU → Music → All tracks** or browse the queue. On Windows, use **MENU → Songs**, Artists or Albums in DS view. Turn to highlight, press the center to open and use MENU to go back. During playback, turn to adjust volume or tap the center and turn to seek.
- **SilverMix 7** adds a mirrored album shelf on Windows. Choose it with **F6**, open **F1**, browse the covers and click the center album to play. **Amp 98** adds a segmented clock and green analyzer. **Luna XP** uses original hill artwork and blue window trim. **Diner 45** pairs a jukebox with a spinning record.
- **F6 → Blur** defaults to the handheld look. Switch it off for native text, 384 px sleeves and higher-resolution buttons and backgrounds across all 22 skins. The current cover and album shelf reload at up to 512 px instead of 192 px while playback continues. Your preference survives a restart. The original files are untouched.
- **Windows controls** now have clean edges and fixed slider spacing. Open lyrics with **Ctrl+Y** or desktop lyrics with **Ctrl+Shift+Y**. Click a timed line to seek. Click the display to cycle through bars, waveform, meters and artwork. The player menu includes track notifications and a 15, 30, 60 or 90 minute sleep timer with a ten-second fade.
- **DSi** now scans the library automatically on first access. Press **Y** in the equalizer for Radio, Cassette, 8-bit and Karaoke effects. Press **X** in the screen saver to disable it. A watchdog can stop looping audio and restore the backlights if ARM9 stops responding. The original intermittent freeze has not been reproduced.
- **DSpico USB** fixes the connection failure and unreadable cartridge listing reported in alpha.2. The Windows app can start monitoring automatically. During DSi-to-PC streaming the console speaker starts muted, with **Y** to toggle it. Simulated monitoring delay fell from about 113 ms to 60–63 ms at a 10 ms processing interval and 45–46 ms at 3 ms. The simulated busy PC runs still showed one to four gaps. Earlier hardware feedback confirmed both directions with a PC and iPad-to-DSi playback. Latency and long sessions on this exact build still need hardware tests.

[English quick start](distribution/QuickStart.en.md) · [Desktop guide](docs/DSi-Music/Desktop.en.md) · [DSpico USB](docs/DSi-Music/USB.md) · [Credits](distribution/CREDITS.md)

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved. [Corresponding source and build instructions](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.7/Source.zip) · [RPSL 1.0](LICENSE) · [Notices](NOTICE.txt)

---

# DS Music · DSi Music 0.54.0-alpha.2

**개발 중인 알파판입니다.** DS·DS Lite에서 실행할 수 있는 경량판을 추가했습니다. DSi에서는 이제 음악 제목을 두벌식으로 검색하고, 듣고 있는 순서에 이름을 붙여 저장할 수 있습니다.

[DS·DS Lite 사용법](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.2/docs/DSi-Music/DS.md) · [DSi 자판 17종](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.2/docs/DSi-Music/Keyboard.md) · [설치 안내](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.2/distribution/QuickStart.ko.md) · [English guide](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.2/README.en.md)

| 기기 / Device | 다운로드 / Download | 실행 파일 / Run |
|---|---|---|
| DS · DS Lite · DS 모드 | [DS Music 경량판 / NTR](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.2/DS-Music-0.54.0-alpha.2-NTR.zip) | `roms/ds_music.nds` |
| DSi 모드 | [DSi Music 본체 / SD](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.2/DSi-Music-0.54.0-alpha.2-SD.zip) | `roms/dsi_music.nds` |
| DSi 모드 + Windows x64 | [본체와 PC 앱 / SD + PC](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.2/DSi-Music-0.54.0-alpha.2.zip) | `SD/roms/dsi_music.nds` · `PC/DSi-Music.exe` |

## DS와 DS Lite

| MP3 · Aqua | 즐겨찾기 · Graphite | FLAC · Lime |
|:---:|:---:|:---:|
| ![MP3](https://raw.githubusercontent.com/auseong325-design/fliptune/v0.54.0-alpha.2/docs/DSi-Music/images/ds-aqua.png) | ![Favorites](https://raw.githubusercontent.com/auseong325-design/fliptune/v0.54.0-alpha.2/docs/DSi-Music/images/ds-graphite.png) | ![FLAC](https://raw.githubusercontent.com/auseong325-design/fliptune/v0.54.0-alpha.2/docs/DSi-Music/images/ds-lime.png) |

카드를 백업하고 **NTR** 압축 파일의 `ds_music.nds` 한 개와 음악을 복사해 주세요. 글꼴과 네 가지 색상이 들어 있습니다. 카드 파일에 접근할 수 있는 **DLDI 드라이버**를 홈브루 런처가 제공해야 합니다. 카트리지별 실기 호환성은 확인 중입니다.

- 방향키와 **A**로 음악을 고르거나 선택한 줄을 한 번 더 터치하세요. **START**로 일시정지, **L·R**로 곡 이동, 길게 눌러 탐색, **X·Y**로 음량을 조절합니다.
- **SELECT + X**로 즐겨찾기를 지정하고 **SELECT + Y**로 색상을 바꿉니다. 셔플, 반복, 이어 듣기와 덮개 동작 설정을 지원합니다.
- DS 모드의 4 MiB 메모리에 맞춰 음악 재생에 집중했습니다. Wi-Fi, USB, 뷰어와 터치 자판은 DSi판에서 사용할 수 있습니다. 두 실행 파일은 같은 카드에서 각자의 설정과 이어 듣기 위치를 기억합니다.
- DS판은 한 폴더에 최대 4,096개까지 표시합니다. 수천 곡을 한곳에 넣으면 목록을 읽는 동안 조작이 늦어질 수 있습니다. 앨범 단위로 나눠 두는 것을 권합니다.

## DSi와 Windows

| 한글 검색 · Folder Sky | 영문 검색 · Soda Beach | 목록 저장 · Berry Charm |
|:---:|:---:|:---:|
| ![한글](https://raw.githubusercontent.com/auseong325-design/fliptune/v0.54.0-alpha.2/docs/DSi-Music/images/keys-folder.png) | ![English](https://raw.githubusercontent.com/auseong325-design/fliptune/v0.54.0-alpha.2/docs/DSi-Music/images/keys-soda.png) | ![Save](https://raw.githubusercontent.com/auseong325-design/fliptune/v0.54.0-alpha.2/docs/DSi-Music/images/keys-berry.png) |

- **X → 음악 보관함 → 전체 다시 찾기**로 곡을 등록하세요. **Y**를 누르고 ‘여름’이나 ‘ㅇㄹ’을 입력하면 위에 최대 네 곡이 표시됩니다. **START**로 전체 결과를 엽니다. 17개 테마마다 키 모양과 작은 표시등을 다르게 그렸습니다.
- 긴 파일명이 많은 폴더를 정렬하는 중에도 오디오 버퍼를 채웁니다. DSi에서 큰 폴더의 표지를 찾느라 첫 입력을 놓치던 문제도 수정했습니다. 큰 폴더 뒤쪽의 별도 표지는 기본 그림으로 보일 수 있습니다.
- 재생 중인 곡을 대기열에서 선택하면 제목과 재생 표시가 뚜렷하게 보입니다. 두 줄에 들어가는 긴 제목은 단어 사이에서 줄을 바꿉니다.
- PC 소리를 DSi로 받을 때 시작 직후 음정이 올라가던 문제를 줄였습니다. 전송 시작이나 재개가 늦어지면 앞부분이 최대 약 30 ms 짧아질 수 있습니다.
- **대기열 → X → M3U8 저장**에서 이름을 정하세요. 빈칸으로 두면 번호를 붙이고 같은 이름의 기존 파일은 보존합니다. **음악 보관함 → 저장한 목록**에서 다시 엽니다. 문서와 전자책은 읽기 전용입니다.
- DSi 모드로 실행하세요. TWiLight Menu++ 등은 시험 지원입니다. 파일 목록에서 **X → Y → A**는 Wi-Fi, DSpico가 감지된 경우 **X → Y → Y**는 USB 오디오입니다. USB는 방향 선택과 **A** 확인 후 안내가 뜰 때 데이터 케이블을 연결합니다. 종료는 **B**로 하고 해제 안내를 확인하세요. `RPI-RP2`는 펌웨어용 부트로더입니다.
- Windows 앱은 **Ctrl+L**로 두 화면과 넓은 보관함 사이를 전환합니다. 재생 위치와 음량은 클릭하거나 끌어 조절하세요. **F6**에서 테마를 고르면 바로 적용됩니다. 배율은 자동 또는 75~150%입니다.

업데이트 전에 카드를 백업하세요. 기존 설정, 보관함, Wi-Fi 등록 정보와 직접 수정한 테마를 보존하세요. DSi 0.54.0-alpha.1에서 올릴 때는 `dsi_music.nds`를 교체하면 새 자판을 사용할 수 있습니다. 0.53 사용자는 새 테마 세 폴더(`folder`, `soda`, `orbit`)와 Windows 앱도 함께 갱신하세요. 펌웨어 변경은 필요 없습니다.

**확인 범위**　PC와 melonDS로 시험했습니다. 위 그림은 테스트 음악으로 캡처한 에뮬레이터 화면입니다. 실제 기기에서의 장시간 재생, 카트리지와 런처별 동작, USB 인식과 청음, Wi-Fi 연결과 터치 깜빡임은 추가 확인이 필요합니다. PC 부하가 높으면 수천 곡을 불러오는 데 몇 초 더 걸릴 수 있습니다. 실시간 USB 입력은 탐색할 수 없습니다.

## English

**Public alpha.** Back up your card before installing. Choose the package for the mode your launcher uses. The DS and DSi players can share a card and keep independent settings and playback positions. DS Music lists up to 4,096 entries per folder. A large folder may take several seconds to open. Split collections into albums for faster browsing. No firmware update is needed.

- **DS / DS Lite** — Copy `roms/ds_music.nds` from the NTR package and add your MP3 and FLAC files. Use a launcher with working DLDI storage support. At the root open **설정** and press **A** on **언어** for English. The lightweight player includes touch and button controls, seeking, favorites, shuffle, repeat, resume, lid settings and four built-in colors. Wi-Fi, USB, media viewers and the keyboard are exclusive to the DSi edition.
- **DSi keyboard** — Open **X → Library → Rescan all**, press **Y**, then type in English or Korean. The top screen shows up to four matches. Press **START** for all results. Use **Queue → X → Save M3U8** to name a playlist or leave it blank for a number. Reopen it under **Library → Playlists**. All 17 skins include a matching keyboard.
- The player keeps refilling audio while it sorts long filenames. DSi checks folder artwork in a single, limited pass so it can respond to the first button press. A cover stored late in a very large directory may show a placeholder.
- The current track stays legible when selected in the queue. Titles keep words together when they fit on two lines.
- Delayed PC-to-DSi audio starts now use a bounded buffer to avoid a pitch rise. A late start or resume can trim up to about 30 ms from the beginning.
- **DSi connections** — Run in TWL mode. TWiLight Menu++ support is experimental. In Files press **X → Y → A** for Wi-Fi or **X → Y → Y** for USB audio on a detected DSpico. Choose the direction and press **A** before attaching the data cable when prompted. Exit with **B** before disconnecting. Do not install the player on the `RPI-RP2` bootloader.
- **Windows** — Press **Ctrl+L** to switch layouts. Click or drag to seek and change volume. Choose a theme in **F6** to apply it immediately. Use automatic or 75–150% zoom. Live USB audio cannot be scrubbed. Importing a large library can take a few extra seconds under heavy load.

Tested on the host and under melonDS with synthetic music. Physical cartridge compatibility, sustained playback, USB enumeration, audio, Wi-Fi and touch stability need hardware testing. Please include the console, launcher, version, steps and on-screen message when reporting a problem.

[Source.zip](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.2/Source.zip) · [SHA256SUMS.txt](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.2/SHA256SUMS.txt) · [오프라인 테마 갤러리 / Offline gallery](https://github.com/auseong325-design/fliptune/releases/download/v0.54.0-alpha.2/Theme-Gallery.html) · [Credits](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.2/distribution/CREDITS.md) · [RPSL 1.0](https://github.com/auseong325-design/fliptune/blob/v0.54.0-alpha.2/LICENSE)

Xvid·DivX는 PC에서 변환해 주세요. 선택 기능인 PC 변환에는 Python 3.12 x64와 `PC/Install-Converter.cmd` 설치가 필요합니다. Only optional PC conversion needs Python 3.12 x64 and a one-time online run of `PC/Install-Converter.cmd`. Convert Xvid or DivX on the PC first.

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
