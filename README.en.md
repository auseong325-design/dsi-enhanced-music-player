# DSi Music · 0.53.0-dev.2

> Development preview · [Release source](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/public-preview/README.en.md) · [Earlier private build](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/9066e6ff51b5679bdb70ede50b7bea7e822f9ffd/README.en.md)
> This page describes the preview. The main branch retains the private build and its original dependencies.

**Development preview**　·　[한국어](README.md)　·　[English](README.en.md)　·　[Download](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev.2)　·　[Quick start](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/distribution/QuickStart.en.md)

Put lyrics or a spectrum on the upper screen and browse tracks on the lower one. DSi Music plays MP3 and FLAC on Nintendo DSi. Its Windows companion shares all 14 themes. The handheld also opens books, photos and short videos.
| Now playing | Lyrics | Spectrum |
| :---: | :---: | :---: |
| ![Now playing](docs/preview/crystal.png) | ![Lyrics](docs/preview/berry-lyrics.png) | ![Spectrum](docs/preview/metro-spectrum.png) |

## First run

1. Back up your card. Extract **DSi-Music-0.53.0-dev.2.zip** from the [release](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev.2). Copy the **contents** of `SD/` to the card root. For a handheld-only update, copy the contents of `-SD.zip` directly. Keep existing settings and music.
2. Open `roms/dsi_music.nds` in DSi mode with a homebrew launcher. Run `PC/DSi-Music.exe` on Windows x64. No firmware change is required.
3. Both interfaces support **Korean and English**. This preview was tested on a host and in emulation. Hardware audio, wireless association and USB enumeration still need device testing.

## Make the player yours

Press **X** in the browser for the menu. During playback, **Y** cycles through the upper screens you enabled. Adjust shortcuts and choose how the controls lock when you close the lid.

| Quick menu | Equalizer | Clock saver |
| :---: | :---: | :---: |
| ![Quick menu](docs/preview/en-ion-menu.png) | ![Equalizer](docs/preview/matrix-eq.png) | ![Clock saver](docs/preview/en-saver-clock.png) |

| Display | Y rotation | Button mapping |
| :---: | :---: | :---: |
| ![Display](docs/preview/display-en.png) | ![Y rotation](docs/preview/cycle-en.png) | ![Button mapping](docs/preview/buttons-en.png) |

## Read, bookmark and watch

Documents open read-only. Read TXT, Markdown and EPUB as text or browse CBZ pages. Rotate the reader and return to a bookmark. Convert complex PDFs to pages on the PC to preserve their layout.

| Markdown | Portrait reading | Reading tools |
| :---: | :---: | :---: |
| ![Markdown](docs/preview/en-read-md.png) | ![Portrait reading](docs/preview/en-read-portrait.png) | ![Reading tools](docs/preview/en-read-tools.png) |

| EPUB | CBZ | Converted pages |
| :---: | :---: | :---: |
| ![EPUB](docs/preview/read-epub.png) | ![CBZ](docs/preview/read-cbz.png) | ![Converted pages](docs/preview/en-read-pages.png) |

| JPEG photo | GIF | WebP |
| :---: | :---: | :---: |
| ![JPEG photo](docs/preview/en-photo-jpeg.png) | ![GIF](docs/preview/photo-gif.png) | ![WebP](docs/preview/photo-webp.png) |

| H.264 video | Playback menu | WebM |
| :---: | :---: | :---: |
| ![H.264 video](docs/preview/en-video-avc.png) | ![Playback menu](docs/preview/en-video-menu.png) | ![WebM](docs/preview/en-video-webm.png) |

Playback depends on codec, profile and resolution. **MPEG-4 Part 2 including Xvid and DivX is excluded even in forced mode.** Convert it to H.264 or MJPEG on the PC. The 320×240 H.264 test clip lagged at 12 fps. Try 256×192 or smaller if playback falls behind.

## Connect to a PC

Use advanced connection 4–6 for a 2.4 GHz WPA2-PSK (AES) network. WPS push-button setup is for registration. WEP and open networks are unsupported. Start listening on the PC with **F5**, then press **X → Y → A** in the handheld browser. Select DSpico USB audio separately at startup.

| PC link | Start Wi-Fi | DSpico startup |
| :---: | :---: | :---: |
| ![PC link](docs/preview/wifi-menu.png) | ![Start Wi-Fi](docs/preview/wifi-panel.png) | ![DSpico startup](docs/preview/usb-start.png) |

| F1 · Local music | Mini mode |
| :---: | :---: |
| ![F1 · Local music](docs/preview/pc-player.png) | ![Mini mode](docs/preview/pc-mini.png) |

| F2 · Send to DSi | F3 · Receive on PC |
| :---: | :---: |
| ![F2 · Send to DSi](docs/preview/pc-send.png) | ![F3 · Receive on PC](docs/preview/wifi-pc.png) |

| F4 · Convert | F5 · Connect |
| :---: | :---: |
| ![F4 · Convert](docs/preview/pc-convert.png) | ![F5 · Connect](docs/preview/pc-link.png) |

| USB audio | F6 · 14 themes |
| :---: | :---: |
| ![USB audio](docs/preview/pc-usb.png) | ![F6 · 14 themes](docs/preview/pc-themes-en.png) |

**Only F4 conversion** needs Python 3.12 x64 for Windows. Keep the entire `PC/` folder together in a writable location and run `PC/Install-Converter.cmd` once while online. F6 lets you apply the preview to the PC and linked handheld independently.

Handheld captures come from melonDS and desktop captures from the Windows app with test files. Some reader, video and connection screens were recorded during 0.53 development and may show earlier labels.

## Languages and resources

- Handheld graphics and audio use C and ARM assembly. Rust handles playback state, queues and parsing.
- The Windows app uses C# and .NET 10 WinForms. Python prepares assets and converts media. C++ drives emulator tests. Shell, PowerShell and Make run builds and validation.

[Handheld guide](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/Guide.en.md) · [Themes](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/Themes.md) · [Media](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/Media.md) · [Windows](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/Desktop.md) · [Wi-Fi](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/WiFi.md) · [USB](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/docs/DSi-Music/USB.md)

This is independent homebrew. Original handheld code is offered under RPSL 1.0. **Source.zip** on the same release contains the modified Helix sources and build instructions. The PC application, fonts and third-party components have separate notices.

[Build](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/BUILD.md) · [Credits](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/distribution/CREDITS.md) · [Notices](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/NOTICE.txt) · [RPSL 1.0](https://github.com/auseong325-design/dsi-enhanced-music-player/blob/v0.53.0-dev.2/LICENSE)

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
