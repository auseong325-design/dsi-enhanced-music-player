> **1.0.0**
> Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
>
> 본체 소스와 수정 내역은 같은 릴리스의 `Source.zip`에 있습니다.
> Handheld source and modifications are in `Source.zip` under RPSL 1.0. See `NOTICE.txt` and the license text.

# DSi Fliptune · 제작에 도움을 준 프로젝트와 사람들

음악을 고르는 두 화면부터 Windows의 미니 플레이어까지, DSi Fliptune은 22개 테마의 그림과 효과음을 두 기기에서 함께 씁니다. 그 작업의 바탕이 된 홈브루 도구, 코덱, 글꼴과 장치 연구를 나눠 주신 분들께 감사드립니다.

DSi Fliptune uses the same original artwork and sound cues for its 22 skins on the handheld and the Windows companion. Thanks to the authors and maintainers who made the homebrew tools, decoders, typefaces and hardware documentation available.

DS Fliptune 경량판은 별도 DS 실행 파일입니다. BlocksDS, libnds와 FatFs, Rust 재생 목록, Galmuri와 Noto 기반 12픽셀 글꼴을 함께 사용합니다. 음악 디코더도 PlayStation용을 빼고 DSi판과 같은 소스에서 만들며, 곡을 열 때 필요한 것만 메모리로 읽습니다. 네 가지 내장 색상과 정지 아이콘은 DS용으로 그렸습니다.

DS Fliptune for original DS hardware ships as a separate executable. It uses BlocksDS, libnds and FatFs, the Rust queue and a 12 px font based on Galmuri and Noto. Its music decoders come from the same source as those of the DSi build, except for PlayStation music, and are read into memory only while a song needs them. Its four colors and static icon were drawn for DS mode.

## 본체와 연결 · Handheld and connectivity

| 역할 / Role | 프로젝트와 기여 / Project and contribution |
|---|---|
| 본체 빌드와 런타임 / SDK | [BlocksDS](https://blocksds.skylyrac.net/) and [Wonderful](https://wonderful.asie.pl/) toolchains, libnds, libteak, FatFs, picolibc, GCC and the Rust project. The player uses Rust core, miniz_oxide and adler2. |
| 카트리지 / Cartridge | The [LNH team’s DSpico USB examples](https://github.com/LNH-team/dspico-usb-examples/tree/651084bb756136e8740cef1ad73340005fd8d09c) document the cartridge commands and event format. DSi Fliptune implements its own audio endpoints and playback controls. |
| 무선 / Wi-Fi | [DSWiFi](https://github.com/blocksds/dswifi), [lwIP](https://savannah.nongnu.org/projects/lwip/) and [Mbed TLS](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8). |
| 글꼴 / Fonts | [Galmuri](https://github.com/quiple/galmuri) by Lee Minseo and [Noto Sans CJK KR](https://github.com/notofonts/noto-cjk) by Adobe and the Noto CJK contributors. The adapted DSi Music Screen 12 and 16 tables, used on the handheld and in the Windows app, retain the SIL Open Font License 1.1. The letters on the toys are Galmuri11 and Nanum Pen Script, Copyright (c) 2010, NHN Corporation (both SIL OFL 1.1). |
| 가상 본체 시험 / Emulator testing | The [melonDS](https://github.com/melonDS-emu/melonDS) project and contributors. The emulator is a test dependency. The packages contain no system firmware, keys or NAND images. |

## 소리와 화면 · Audio, images and video

- RealNetworks Helix DNA for MP3 and AAC-LC. The AAC port draws on [Gericom’s YoutubeDS](https://github.com/Gericom/YoutubeDS/tree/ce58f052e5eb2485a8459054402cb12fa8eaf775/arm9/source).
- David Reid and the [dr_libs contributors](https://github.com/mackron/dr_libs) for dr_flac.
- ChaN for TJpgDec. The [Wuffs project](https://github.com/google/wuffs) provides other still-image decoders.
- [PL_MPEG](https://github.com/phoboslab/pl_mpeg) by Dominic Szablewski and kjmp2 by Martin J. Fiedler for MPEG-1 and MP2.
- [h264bsd](https://github.com/oneam/h264bsd) for AVC and the WebM project’s [libvpx](https://github.com/webmproject/libvpx) for VP8.
- The MPEG-4 Part 2 and H.263 decoder is our own. The code tables and rules of its DivX 3 part come from [FFmpeg](https://ffmpeg.org/), Copyright (c) 2001 Fabrice Bellard and 2002–2013 Michael Niedermayer (LGPL 2.1 or later, `player/arm9/source/movie_div3.twl.c`).
- [Xiph.Org](https://xiph.org/) and contributors for libopus, Tremor and libogg.
- [FFmpeg](https://ffmpeg.org/) contributors for the WMA 1, 2, Pro and Lossless decoders, on which the ones here are based (LGPL 2.1 or later, changes in `player/formats.twl/wma/README.md`).
- Apple for the [ALAC reference decoder](https://github.com/macosforge/alac) (Apache 2.0), David Bryant for [WavPack](https://www.wavpack.com/) and Matthew T. Ashland for [Monkey’s Audio](https://www.monkeysaudio.com/) (BSD). The decoders here were written after them for the ARM9.
- [libxmp](https://github.com/libxmp/libxmp) by Claudio Matsuoka, Hipolito Carraro Jr, Alice Rowan and contributors (MIT) for the tracker loaders and players, with details from [OpenMPT](https://openmpt.org/) and [MilkyTracker](https://milkytracker.org/) (BSD).
- [Game_Music_Emu](https://github.com/libgme/game-music-emu) by Shay Green and contributors (LGPL 2.1 or later) for the processors of the NSF, GBS, SPC, HES, KSS, AY and SAP players and the sound chip of the SNES, and [ymfm](https://github.com/aaronsgiles/ymfm) by Aaron Giles (BSD) for the FM tables.
- The SID player is our own. The rule for combined waves and its four constants follow [jsSID](https://github.com/og2t/jsSID) 0.9.1 by Mihaly Horvath (Hermit), the counter of the envelope Kevin Horton's notes on the die, and the file header the description by the [High Voltage SID Collection](https://www.hvsc.c64.org/).
- [MuseScore_General](https://musescore.org/) by S. Christian Collins, after FluidR3 by Frank Wen and FluidR3Mono by Michael Cowgill (MIT), for the instruments of the MIDI player.
- The authors of [vgmstream](https://github.com/vgmstream/vgmstream), GBATEK, psx-spx, Valley Bell’s Recomposer notes and the PSF, 2SF and NCSF descriptions, whose documentation made the console formats possible.
- [libnds](https://github.com/blocksds/libnds) by Adrian "asie" Siekierka, Epicpkmn11 and Dave Murphy (WinterMute) for the start-up sequence of the cameras (zlib license, altered in `player/arm7/source/camera.c` and `player/arm9/source/studio/camera.twl.c`).

## 장난감의 소리와 곡 · Sounds and tunes of the toys

- Keyboard sounds from Mechvibes (https://mechvibes.com), Hai Nguyen, CC BY 4.0, changed. 글쇠 고리의 누르는 소리와 돌아오는 소리입니다. The key ring's clicks, cut from the recordings, changed in pitch and tone and packed again. [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- 그 밖의 녹음은 [Freesound](https://freesound.org/)의 CC0 녹음 스무 개와 [Wikimedia Commons](https://commons.wikimedia.org/)의 공유 저작물 두 개입니다. The other recordings are twenty CC0 recordings from Freesound and two in the public domain from Wikimedia Commons.
- 녹음마다 이름, 만든 이, 쓴 곳은 `Source.zip`의 `player/tools/toys/SOURCES.md`에 적었습니다. `player/tools/toys/SOURCES.md` in `Source.zip` lists each recording with its author and use.
- 오르골과 유리구슬의 곡은 보호 기간이 끝난 가락을 손으로 옮겨 적었습니다. ‘맨 아래 서랍’과 두 전화기의 벨소리는 이 플레이어를 위해 만들었습니다. The tunes were written down by hand from melodies whose protection has ended. “The Bottom Drawer” and the ringing melodies of the phone were made for this player.

## 눕는 전화기 · The lying-screen phone

- 전화기의 모양, TENA 화면, 종이비행기의 그림과 규칙은 이 플레이어를 위해 새로 만들었습니다. 실제 제품이나 서비스의 그림과 소리는 쓰지 않았습니다. 이 부분의 코드와 그림(`player/pocket/`)은 따로 떼어 쓸 수 있게 MIT 조건으로 둡니다. The phone, its TENA pages and the paper plane were made for this player, with no picture or sound of a real product or service. That part (`player/pocket/`) is also available on its own under the MIT licence.

## 문서 · Documents

- 본 제품은 한글과컴퓨터의 한글 문서 파일(.hwp) 공개 문서를 참고하여 개발하였습니다. This product was developed with reference to Hancom's published HWP document format.
- The names of characters in PDF files come from the [Adobe Glyph List](https://github.com/adobe-type-tools/agl-aglfn) (BSD, `licenses/AdobeGlyphList.txt`).

## Windows 앱 · Windows companion

The full ZIP includes the Microsoft [.NET](https://github.com/dotnet/runtime) and [Windows Desktop](https://github.com/dotnet/wpf) runtimes with [Windows Forms](https://github.com/dotnet/winforms). Optional conversion uses separately installed CPython, Pillow, pillow-heif, pypdfium2, defusedxml and imageio-ffmpeg. Their binaries are downloaded on the PC by the optional installer. The public archives contain no FFmpeg, HEIF or PDFium programs or libraries. Only the WMA decoder and the DivX 3 tables of the handheld are derived from FFmpeg source.

## 고지문 찾기 · Where to find the notices

두 설치 ZIP에는 `licenses/` 아래에 본체 글꼴·코덱·런타임·통신 구성 요소의 원문을 넣었습니다. Windows 관련 고지는 통합 ZIP에 있습니다. 각 구성 요소에는 해당 저작자의 조건이 적용됩니다. 이 문서는 각 권리자의 허락을 대신하지 않습니다.

The two packages include handheld notices under `licenses/`. The full ZIP also contains the desktop notices. Component notes in `licenses/codecs/` refer to paths in the source tree. The source snapshot retains the relevant headers, notices and descriptions of local changes. Each component keeps its own terms.

DSi Fliptune은 독립적으로 만든 홈브루입니다. Nintendo 및 위 프로젝트의 공식 제품이 아닙니다. Nintendo DS, DSi and Nintendo 3DS are trademarks of Nintendo. This independent homebrew project has no endorsement from Nintendo or the upstream maintainers.
