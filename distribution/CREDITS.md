> **0.54.0-alpha.10 · 개발 중인 알파판 / Alpha build**
> Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
>
> 본체 소스와 수정 내역은 같은 릴리스의 `Source.zip`에 있습니다.
> Handheld source and modifications are in `Source.zip` under RPSL 1.0. See `NOTICE.txt` and the license text.

# DSi Music · 제작에 도움을 준 프로젝트와 사람들

음악을 고르는 두 화면부터 Windows의 미니 플레이어까지, DSi Music은 22개 테마의 그림과 효과음을 두 기기에서 함께 씁니다. 그 작업의 바탕이 된 홈브루 도구, 코덱, 글꼴과 장치 연구를 나눠 주신 분들께 감사드립니다.

DSi Music uses the same original artwork and sound cues for its 22 skins on the handheld and the Windows companion. Thanks to the authors and maintainers who made the homebrew tools, decoders, typefaces and hardware documentation available.

DS Music 경량판은 별도 DS 실행 파일입니다. BlocksDS, libnds와 FatFs, Rust 재생 목록, Helix MP3, dr_flac, Galmuri와 Noto 기반 12픽셀 글꼴을 함께 사용합니다. 네 가지 내장 색상과 정지 아이콘은 DS용으로 그렸습니다.

DS Music for original DS hardware ships as a separate executable. It uses BlocksDS, libnds and FatFs, the Rust queue, Helix MP3, dr_flac and a 12 px font based on Galmuri and Noto. Its four colors and static icon were drawn for DS mode.

## 본체와 연결 · Handheld and connectivity

| 역할 / Role | 프로젝트와 기여 / Project and contribution |
|---|---|
| 본체 빌드와 런타임 / SDK | [BlocksDS](https://blocksds.skylyrac.net/) and [Wonderful](https://wonderful.asie.pl/) toolchains, libnds, libteak, FatFs, picolibc, GCC and the Rust project. The player uses Rust core, miniz_oxide and adler2. |
| 카트리지 / Cartridge | The [LNH team’s DSpico USB examples](https://github.com/LNH-team/dspico-usb-examples/tree/651084bb756136e8740cef1ad73340005fd8d09c) document the cartridge commands and event format. DSi Music implements its own audio endpoints and playback controls. |
| 무선 / Wi-Fi | [DSWiFi](https://github.com/blocksds/dswifi), [lwIP](https://savannah.nongnu.org/projects/lwip/) and [Mbed TLS](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8). |
| 글꼴 / Fonts | [Galmuri](https://github.com/quiple/galmuri) by Lee Minseo and [Noto Sans CJK KR](https://github.com/notofonts/noto-cjk) by Adobe and the Noto CJK contributors. The adapted DSi Music Screen 12 and 16 tables, used on the handheld and in the Windows app, retain the SIL Open Font License 1.1. |
| 가상 본체 시험 / Emulator testing | The [melonDS](https://github.com/melonDS-emu/melonDS) project and contributors. The emulator is a test dependency. The packages contain no system firmware, keys or NAND images. |

## 소리와 화면 · Audio, images and video

- RealNetworks Helix DNA for MP3 and AAC-LC. The AAC port draws on [Gericom’s YoutubeDS](https://github.com/Gericom/YoutubeDS/tree/ce58f052e5eb2485a8459054402cb12fa8eaf775/arm9/source).
- David Reid and the [dr_libs contributors](https://github.com/mackron/dr_libs) for dr_flac.
- ChaN for TJpgDec. The [Wuffs project](https://github.com/google/wuffs) provides other still-image decoders.
- [PL_MPEG](https://github.com/phoboslab/pl_mpeg) by Dominic Szablewski and kjmp2 by Martin J. Fiedler for MPEG-1 and MP2.
- [h264bsd](https://github.com/oneam/h264bsd) for AVC and the WebM project’s [libvpx](https://github.com/webmproject/libvpx) for VP8.
- [Xiph.Org](https://xiph.org/) and contributors for libopus, Tremor and libogg.

## Windows 앱 · Windows companion

The full ZIP includes the Microsoft [.NET](https://github.com/dotnet/runtime) and [Windows Desktop](https://github.com/dotnet/wpf) runtimes with [Windows Forms](https://github.com/dotnet/winforms). Optional conversion uses separately installed CPython, Pillow, pillow-heif, pypdfium2, defusedxml and imageio-ffmpeg. Their binaries are downloaded on the PC by the optional installer. The public archives contain no FFmpeg, HEIF or PDFium binaries.

## 고지문 찾기 · Where to find the notices

두 설치 ZIP에는 `licenses/` 아래에 본체 글꼴·코덱·런타임·통신 구성 요소의 원문을 넣었습니다. Windows 관련 고지는 통합 ZIP에 있습니다. 각 구성 요소에는 해당 저작자의 조건이 적용됩니다. 이 문서는 각 권리자의 허락을 대신하지 않습니다.

The two packages include handheld notices under `licenses/`. The full ZIP also contains the desktop notices. Component notes in `licenses/codecs/` refer to paths in the source tree. The source snapshot retains the relevant headers, notices and descriptions of local changes. Each component keeps its own terms.

DSi Music은 독립적으로 만든 홈브루입니다. Nintendo 및 위 프로젝트의 공식 제품이 아닙니다. Nintendo DS, DSi and Nintendo 3DS are trademarks of Nintendo. This independent homebrew project has no endorsement from Nintendo or the upstream maintainers.
