# 손안의 음악 기기

[홈](../../README.md) · [조작법](Guide.md) · [설계도](../../BUILD.md#구성--components) · [검증](../../BUILD.md)

재생 중 **START → X → A**를 누르면 첫 줄의 테마 선택창이 열린다. 방향키로 고른 뒤 A로 적용하거나 그림을 터치한다. B 또는 X는 취소다. 화면 탭의 테마 줄에서 좌우를 누르면 하나씩 바로 바꿀 수 있다.

| 선택창 첫 쪽 | 선택창 둘째 쪽 |
|---|---|
| ![테마 선택창 첫 쪽](images/grid.png) | ![테마 선택창 둘째 쪽](images/grid2.png) |

아래쪽 좌우 화살표를 터치하면 다른 쪽으로 이동한다. 커서를 옮기면 해당 테마의 표지와 색상, 이름과 번호가 위 화면에 표시된다. 기본 설정에서 재생을 멈추고 움직이면 각 테마의 이동음도 들린다. 하단의 테마 이름을 눌러 선택을 확정할 수도 있다.

## PC에서 테마 고르기

![Windows에서 Lagoon CD를 선택한 모습](images/pc-themes.png)

[Windows 앱](Desktop.md)의 **F6**에서 표지를 한 번 누르면 두 화면과 조작부, 탭의 모습이 함께 바뀐다. **Enter** 또는 더블클릭으로 PC에 저장하고, **Esc**로 미리보기를 취소한다. 연결된 통합판의 테마는 **DSi에 적용**과 **DSi에서 가져오기**로 각각 바꾼다. 미리보기만으로는 본체 설정을 바꾸지 않는다.

PC에서도 본체가 쓰는 14개 테마의 배경, 버튼, 표지와 조작음 56개의 원본을 쓴다. 가로로 넓은 창에서는 표지 14장을 두 줄로 펼치고, **Ctrl+M**으로 재생부만 남길 수 있다. 오프라인 갤러리에서 같은 테마의 본체와 PC를 비교할 수 있다.

## 본체에서 보는 화면

선택창은 설치 폴더 이름순이다. 아래 그림은 일반판 v0.51.0-dev를 melonDS에서 실행한 위·아래 화면 원본이다. 같은 시험곡에 표지가 없을 때 보이는 각 테마의 기본 그림을 비교할 수 있다. 표지가 있는 곡에서는 그 자리에 앨범 사진이 나온다.

## 2010년대 초의 다섯 가지 표정

2011~2013년의 휴대용 기기에서 보이던 활자와 색면, 발광 선, 둥근 아이콘, 실제 기기를 닮은 조작부, 반투명한 층을 각각 한 가지 테마의 출발점으로 삼았다. 각 테마의 표지와 버튼은 [픽셀 단위로 그린 원본](../../player/tools/pocket/era.py)이며 곡을 찾고 재생하는 조작 위치는 공유한다.

| Stride · `stride` | Ion Wave · `ion` |
|---|---|
| ![Stride](images/stride.png) | ![Ion Wave](images/ion.png) |
| 주홍색 레코드와 청록색 건반. 네모난 조각이 차례로 솟고 짧게 튕긴 현 소리가 난다. | 검은 바탕과 가는 청록색 눈금. 동심원이 퍼지고 전자음에 금속성 배음이 얹힌다. |

| Dot Pop · `pop` | Studio 11 · `studio` |
|---|---|
| ![Dot Pop](images/pop.png) | ![Studio 11](images/studio.png) |
| 둥근 헤드폰과 버튼. 사탕색 점이 튀어 오르며 아래로 꺾이는 짧은 음이 난다. | 나뭇결과 금속 스위치. 위 화면의 두 줄은 실제 좌우 음량에 반응하고 버튼에는 기계식 스위치 소리를 붙였다. |

| Prism Air · `prism` | 가사 보기 |
|---|---|
| ![Prism Air](images/prism.png) | ![Prism Air 가사](images/prism-lyrics.png) |
| 얇은 색면과 종이비행기. 작은 비행기가 지나가고 비슷한 높이의 두 음이 가볍게 울린다. | 반투명한 색층 위에서 현재 부르는 가사를 크게 보여 준다. |

당시 디자인 자료 중 [2011년 글자와 움직임에 관한 글](https://blogs.windows.com/windowsdeveloper/2011/02/17/from-transportation-to-pixels/), [Nokia N9 디자이너 인터뷰](https://blogs.windows.com/devices/2011/06/22/nokia-n9-the-designers-story/), [2012년 Android Holo](https://android-developers.googleblog.com/2012/01/holo-everywhere.html), [당시 휴대용 음악 기기](https://sony.mediaroom.com/2012-07-18-Sony-Unveils-Latest-Android-Powered-Walkman-Introduces-Thinnest-Walkman-To-Date), [2013년 iOS 7의 색과 깊이](https://www.apple.com/newsroom/2013/06/10Apple-Unveils-iOS-7/)를 참고했다.

## 2000년대 중후반의 다섯 가지 표정

| Lagoon CD · `lagoon` | Matrix MD · `matrix` |
|---|---|
| ![Lagoon CD](images/lagoon.png) | ![Matrix MD](images/matrix.png) |
| 투명한 버튼, 무지갯빛 CD와 물방울. 연두색 재생 버튼을 가운데 뒀다. | 휴대용 미니디스크의 녹색 액정, 점으로 찍은 헤드폰, 은색 금속과 조그 다이얼을 조합했다. |

| Berry Charm · `berry` | Bit Arcade · `arcade` |
|---|---|
| ![Berry Charm](images/berry.png) | ![Bit Arcade](images/arcade.png) |
| 분홍색 폴더폰에 걸던 하트 장식과 체크무늬를 넣었다. | 헤드폰을 쓴 픽셀 로봇, 파란 키캡과 노란색 버튼을 그렸다. |

| Metro FM · `metro` | 분석 화면 |
|---|---|
| ![Metro FM](images/metro.png) | ![Metro FM 분석](images/metro-spectrum.png) |
| 해 질 무렵 도시의 불빛을 주파수 눈금과 호박색 조명으로 연결했다. | 재생 중 Y로 분석 화면에 들어가면 테마에 맞춘 막대와 좌우 파형이 움직인다. |

## 나머지 네 가지

| Crystal · `crystal` | Matte Black · `matte` |
|---|---|
| ![Crystal](images/crystal.png) | ![Matte Black](images/matte.png) |
| 기본 테마. 파란 유리와 흰 음표. | 무광 검정과 주황색 조작부. |

| Pulse · `pulse` | Tape Deck · `tape` |
|---|---|
| ![Pulse](images/pulse.png) | ![Tape Deck](images/tape.png) |
| 남색 레코드와 민트색 조명. | 카세트테이프와 크림색 버튼. |

## 작은 움직임과 네 가지 소리

| 테마 | 재생 화면의 움직임 | 이동·열기·뒤로·적용 소리의 바탕 |
|---|---|---|
| Stride | 색 블록이 순서대로 솟음 | 현을 튕기는 소리 |
| Ion Wave | 동심원이 바깥으로 퍼짐 | 가는 금속성 전자음 |
| Dot Pop | 색색의 점이 튀어 오름 | 음높이가 내려가는 소리 |
| Studio 11 | 실제 좌우 신호에 맞춰 움직이는 눈금 | 기계식 스위치 |
| Prism Air | 종이비행기와 점선 궤적 | 높이가 조금 다른 두 음 |
| Lagoon CD | 떠오르는 물방울 | 높아지는 물방울 소리 |
| Matrix MD | LCD 눈금 | 짧은 디지털 확인음 |
| Berry Charm | 하트와 별 | 겹쳐 울리는 작은 방울 |
| Bit Arcade | 통통 튀는 음표 | 짧은 사각파 선율 |
| Metro FM | 움직이는 주파수 바늘 | 라디오 같은 잔향 |
| Crystal | 유리 위로 스치는 빛 | 맑은 유리 소리 |
| Matte Black | 주황색 표시등 | 짧고 낮은 키 클릭 |
| Pulse | 엇갈리는 두 파형 | 음높이가 꺾이는 신시사이저 |
| Tape Deck | 돌아가는 두 릴 | 카세트 버튼이 맞물리는 소리 |

**소리 → 효과음**에서 끔·대기·약·보통을 고른다. 기본값인 대기에서는 음악을 듣는 동안 효과음이 나지 않는다. **화면 → 움직임**에서 장식을 끌 수 있다. 절전 모드와 오디오 버퍼가 부족한 때도 장식은 멈춘다. 곡명과 표지는 그대로 유지한다.

## 다른 화면도 함께 바뀐다

설정의 **소리·화면·조작·기기**는 각 테마에서 값 선택에 쓰는 버튼을 공유한다. 네 모서리와 눌림·테두리·광택은 그대로 두고 가운데만 탭 너비에 맞춘다. 선택한 탭과 다른 탭은 같은 테마의 켜짐·꺼짐 그림을 쓴다. 한영 전환 뒤에도 누르는 위치는 같다.

| 설정 | EQ | 가사 |
|---|---|---|
| ![Lagoon 설정](images/lagoon-settings.png) | ![Matrix EQ](images/matrix-eq.png) | ![Berry 가사](images/berry-lyrics.png) |

**X 메뉴**의 제목과 닫기 버튼은 테마의 탭과 작은 버튼을, 나머지는 재생 화면의 큰 버튼을 쓴다. 폴더·대기열·보관함에서 열거나 문서와 영상을 골라 항목이 네 개로 줄어도 같은 테마를 유지한다. 재생 화면에서 X를 다른 기능으로 바꿨을 때는 오른쪽 위 ‘메뉴’를 누른다.

| Berry Charm | Ion Wave | Tape Deck |
|---|---|---|
| ![체크무늬와 광택](images/berry-menu.png) | ![짙은 바탕과 발광 선](images/ion-menu.png) | ![카세트 조작부](images/tape-menu.png) |

모든 조합은 프로젝트 루트의 `Theme-Gallery.html`에서 확인할 수 있다. 테마를 바꿔도 보고 있던 화면을 유지한다. 키보드로 버튼을 선택하고 방향키로 넘길 수 있다. 오른쪽의 **English**나 **한국어**를 누르면 설명과 실제 ROM 화면이 함께 바뀐다. 각 언어에 14개 테마별 재생·가사·분석·EQ·설정·X 메뉴 84장, 동작 프레임 84장, 선택창 두 쪽, 위 화면 순환을 포함한 설정과 조작 예시 12장이 있다. 두 언어를 합쳐 총 364장이다. **동작 재생**은 재생 화면의 0.6초 구간을 한 번 보여 준다. 가상 본체 SD 시험에서 녹음한 효과음 56개를 하나씩 들어 보거나 **4개 듣기**로 현재 테마의 이동·열기·뒤로·적용을 차례로 들어 볼 수 있다. 아래 그래프에서는 일반·절전·보호기·화면 끄기 상태의 화면 처리 시간과 버전별 분석 화면 표시 시간을 번갈아 볼 수 있다. 계정과 인터넷 연결은 필요 없다.

## 설치와 복원

- 테마마다 `_dsimusic/themes/<폴더명>/theme.ini`와 `theme.pak`이 한 쌍이다. 표준 설치본은 14쌍이다. 음악 파일을 다른 카드에서 골라도 테마와 설정은 시작 시 정해진 기준 카드에 남는다.
- 저장된 `theme_id`가 유효하면 폴더 순서가 달라져도 같은 테마를 고른다. 설정이 없을 때 `_dsimusic/theme.txt`의 첫 유효 행을 참고하고, 없으면 Crystal 또는 첫 테마로 시작한다.
- 한 쪽에 최대 9개, 전체 16개까지 표시한다. 사용자가 직접 고른 팩이 손상돼 교체에 실패하면 기존 화면을 유지한다. 설치된 팩이 없으면 내장 밝은 화면과 어두운 화면을 쓸 수 있다.
- 제작 원본은 [목록](../../player/tools/themes.txt), [생성기](../../player/tools/make_theme.py), [테마 그림 코드](../../player/tools/pocket/__init__.py), [음색 합성기](../../player/tools/chimes.py)에 있다. 새 그림을 만들 때는 한글 글자가 놓이는 위치, 눌린 버튼, 15비트 색 변환 결과와 다른 화면까지 함께 확인한다.
