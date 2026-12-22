# DS Music · DSi Music · Windows 0.54.0-alpha.10

[DS · DS Lite / DSi / Windows x64](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.54.0-alpha.10)

**Alpha · in development**　·　[한국어](README.md)　·　[English](README.en.md)　·　[Download](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.54.0-alpha.10)　·　[Quick start](distribution/QuickStart.en.md)

Put lyrics or a spectrum on the upper screen and browse tracks on the lower one. DSi Music plays MP3 and FLAC on Nintendo DSi. Its Windows companion shares all 22 themes. The handheld also opens books, photos and short videos. The [DS Music edition](docs/DSi-Music/DS.md) plays MP3 and FLAC on the original DS and DS Lite.

**[Changes since alpha.7](CHANGELOG.md)** · Search and playlists now follow the selected skin. Try four new screen savers or use the separate DS edition for tracker music and DPG movies.

| Now playing | Lyrics | Spectrum |
| :---: | :---: | :---: |
| ![Now playing](docs/DSi-Music/images/crystal.png) | ![Lyrics](docs/DSi-Music/images/berry-lyrics.png) | ![Spectrum](docs/DSi-Music/images/metro-spectrum.png) |

## Pick a download

| Hardware | Download | Launch |
|---|---|---|
| DS, DS Lite or DS mode | [**DS-Music-0.54.0-alpha.10-NTR.zip**](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.10/DS-Music-0.54.0-alpha.10-NTR.zip) · [DS guide](docs/DSi-Music/DS.md#getting-started-on-a-ds-or-ds-lite) | `roms/ds_music.nds` |
| DSi mode | [**DSi-Music-0.54.0-alpha.10-SD.zip**](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.10/DSi-Music-0.54.0-alpha.10-SD.zip) | `roms/dsi_music.nds` |
| DSi mode and Windows x64 | [**DSi-Music-0.54.0-alpha.10.zip**](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.10/DSi-Music-0.54.0-alpha.10.zip) | DSi player and `PC/DSi-Music.exe` |

**On a DS or DS Lite** back up your card, copy `roms/ds_music.nds` and your music, and launch through a homebrew loader with a working DLDI driver. Press **A** to play a file and **START** to pause or resume. The small edition includes favorites, shuffle, repeat, seeking, resume and 22 themes. Compatibility with individual cartridges still needs hardware tests. Merge `_dsmusic/skins/` at the card root for the 18 additional themes.

| Amp 98 | Tape Deck | Luna XP |
|:---:|:---:|:---:|
| ![Amp 98](docs/DSi-Music/images/ds-amp.png) | ![Tape Deck](docs/DSi-Music/images/ds-tape.png) | ![Luna XP](docs/DSi-Music/images/ds-luna.png) |

| DSi · alpha.7 | DSi · alpha.10 | DS Lite · alpha.10 |
|:---:|:---:|:---:|
| ![Folder Sky 0.54.0-alpha.7](docs/DSi-Music/images/a7-keys-result-ko.png) | ![Folder Sky 0.54.0-alpha.10](docs/DSi-Music/images/keys-result-ko.png) | ![Lagoon CD](docs/DSi-Music/images/ds-lagoon.png) |

## First run on DSi

1. Back up your card. Extract **DSi-Music-0.54.0-alpha.10.zip** from the [release](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.54.0-alpha.10). Copy the **contents** of `SD/` to the card root. For `-SD.zip`, merge just `roms/` and `_dsimusic/` into the root. Preserve your settings, music, custom skins and pairing data.
2. Open `roms/dsi_music.nds` in DSi mode with a homebrew launcher. Run `PC/DSi-Music.exe` on Windows x64. No firmware change is required.
3. Both interfaces support **Korean and English**. This alpha was mostly tested on a host and in emulation. USB audio is confirmed on a real DSpico. Wireless association and long playback still need device testing.

**Upgrading from alpha.2?** Back up your card and PC app. Replace `roms/dsi_music.nds` and `PC/DSi-Music.exe`. Add `ipod`, `itunes`, `classicamp`, `luna` and `diner` under `_dsimusic/themes/`. Keep music, settings and Wi-Fi pairing data.

**Upgrading from 0.53?** Update both the player and the PC app for precise Wi-Fi sliders. Add `folder/`, `soda/`, `orbit/`, `ipod/`, `itunes/`, `classicamp/`, `luna/` and `diner/` to `_dsimusic/themes/` for the new skins.

### Which setup do I need?

| Launch environment | Music, reader and Wi-Fi | USB audio |
|---|---|---|
| DSi mode with DSpico | Available | Select from PC Link with a supported DSpico |
| DSi mode via a launcher such as TWiLight Menu++ | Experimental. Requires storage access in TWL mode | Off without DSpico |
| DS, DS Lite or DS mode | MP3, FLAC, WAV and retro music via the separate `ds_music.nds` | Unsupported |

The DSi edition uses the extra memory and 134 MHz CPU mode of the DSi. Wi-Fi uses the advanced network profiles. USB audio is confirmed on a real DSpico with a PC. Launcher compatibility and wireless association still need hardware tests.

## Make the player yours

Press **X** in the browser for the menu. During playback, **Y** cycles through the upper screens you enabled. Adjust shortcuts and choose how the controls lock when you close the lid. On the EQ page, **Y** switches between Radio, Cassette, 8-bit and Karaoke sound. When the saver is showing, **X** turns it off.

| Quick menu | Equalizer | Clock saver |
| :---: | :---: | :---: |
| ![Quick menu](docs/DSi-Music/images/en-ion-menu.png) | ![Equalizer](docs/DSi-Music/images/matrix-eq.png) | ![Clock saver](docs/DSi-Music/images/en-saver-clock.png) |

| Display | Y rotation | Button mapping |
| :---: | :---: | :---: |
| ![Display](docs/DSi-Music/images/display-en.png) | ![Y rotation](docs/DSi-Music/images/cycle-en.png) | ![Button mapping](docs/DSi-Music/images/buttons-en.png) |

## Find music and name playlists on DSi

Open **X → Library** and the player looks for music on the card by itself. Then press **Y**. The upper screen shows matches as you type. Press **START** for the full list and **A** to play a song. To keep the current order, open **Queue → X → Save M3U8** and give it a name. [Keyboard controls and all 22 skins](docs/DSi-Music/Keyboard.md)

| Type on the touch screen | Choose a result | Name a playlist |
|:---:|:---:|:---:|
| ![Soda Beach keyboard](docs/DSi-Music/images/keys-soda.png) | ![Search results](docs/DSi-Music/images/keys-result-en.png) | ![Lagoon CD playlist name](docs/DSi-Music/images/keys-lagoon.png) |

## Read, bookmark and watch

Documents open read-only. Read TXT, Markdown and EPUB as text or browse CBZ pages. Rotate the reader and return to a bookmark. Convert complex PDFs to pages on the PC to preserve their layout.

| Markdown | Portrait reading | Reading tools |
| :---: | :---: | :---: |
| ![Markdown](docs/DSi-Music/images/en-read-md.png) | ![Portrait reading](docs/DSi-Music/images/en-read-portrait.png) | ![Reading tools](docs/DSi-Music/images/en-read-tools.png) |

| EPUB | CBZ | Converted pages |
| :---: | :---: | :---: |
| ![EPUB](docs/DSi-Music/images/read-epub.png) | ![CBZ](docs/DSi-Music/images/read-cbz.png) | ![Converted pages](docs/DSi-Music/images/en-read-pages.png) |

| JPEG photo | GIF | WebP |
| :---: | :---: | :---: |
| ![JPEG photo](docs/DSi-Music/images/en-photo-jpeg.png) | ![GIF](docs/DSi-Music/images/photo-gif.png) | ![WebP](docs/DSi-Music/images/photo-webp.png) |

| H.264 video | Playback menu | WebM |
| :---: | :---: | :---: |
| ![H.264 video](docs/DSi-Music/images/en-video-avc.png) | ![Playback menu](docs/DSi-Music/images/en-video-menu.png) | ![WebM](docs/DSi-Music/images/en-video-webm.png) |

Playback depends on codec, profile and resolution. **MPEG-4 Part 2 including Xvid and DivX is excluded even in forced mode.** Convert it to H.264 or MJPEG on the PC. The 320×240 H.264 test clip lagged at 12 fps. Try 256×192 or smaller if playback falls behind.

### From the click wheel to the jukebox

Tap **MENU** during playback. Spin the wheel to highlight an item on the upper screen and press the center to open it. Choose **Music → All tracks** or **Up Next**, turn to a song and press the center to play. MENU goes back one level. Use X for file actions and queue editing.

Press **START → X → A** during playback. Choose **Wheel Classic** and trace a circle on the wheel to change volume. Tap the center to switch to seeking, turn the wheel and lift the stylus. On Windows choose **SilverMix 7** with **F6** and open **F1** to [flip through your albums](docs/DSi-Music/images/pc-itunes-en.png).

| Wheel Classic | SilverMix 7 |
| --- | --- |
| ![Wheel Classic](docs/DSi-Music/images/en-ipod.png) | ![SilverMix 7](docs/DSi-Music/images/en-itunes.png) |

| Amp 98 | Luna XP | Diner 45 |
| --- | --- | --- |
| ![Amp 98](docs/DSi-Music/images/en-classicamp.png) | ![Luna XP](docs/DSi-Music/images/en-luna.png) | ![Diner 45](docs/DSi-Music/images/en-diner.png) |

### Three new phone-inspired skins

Folder Sky pairs a backlit keypad with a silver hinge. Soda Beach has a summer wallpaper and translucent keys. Orbit Black lights up a red touch wheel on smoked glass. Each includes its own motion and four button sounds.

| Folder Sky | Soda Beach | Orbit Black |
| :---: | :---: | :---: |
| ![Folder Sky](docs/DSi-Music/images/en-folder.png) | ![Soda Beach](docs/DSi-Music/images/en-soda.png) | ![Orbit Black](docs/DSi-Music/images/en-orbit.png) |

Open the [offline theme gallery](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/download/v0.54.0-alpha.10/Theme-Gallery.html) in a browser to switch between the 22 designs, play their sounds and compare the handheld and Windows screens.

## Connect to a PC

Use advanced connection 4–6 for a 2.4 GHz WPA2-PSK (AES) network. WPS push-button setup is for registration. WEP and open networks are unsupported. Start listening on the PC with **F5**, then press **X → Y → A** in the handheld browser. When a DSpico is detected, use **X → Y → Y** to open USB audio. Choose a direction with ↑↓ and press **A**. Wait for the prompt before attaching the USB data cable. To finish, press **B** and wait for the release confirmation before unplugging.

| PC link | Start Wi-Fi | DSpico USB options |
| :---: | :---: | :---: |
| ![PC link](docs/DSi-Music/images/wifi-menu.png) | ![Start Wi-Fi](docs/DSi-Music/images/wifi-panel.png) | ![DSpico USB options](docs/DSi-Music/images/usb-start.png) |

## Windows player and music library

Use **Ctrl+L** to switch between the DS view and the wide library. The music keeps playing. **Ctrl+M** opens the mini player. Choose **Auto** or a scale between 75% and 150% from the magnifier menu.

- Drag the playhead or volume slider. Both DS screens have a seek bar. Live USB input only has volume.
- Add a folder with **Ctrl+Shift+O**. Search titles, artists and albums with **Ctrl+F**. Click a column to sort, or **#** to restore the original order.
- **Ctrl+Y** shows lyrics and **Ctrl+Shift+Y** puts them on the desktop. Click the display for bars, waveform, level meters or the skin’s picture. **Menu ▼** has track notices and a sleep timer.
- Open M3U or M3U8 files, save a playlist with **Ctrl+S** and send selected tracks over Wi-Fi.

| Music library | Filtered tracks |
| :---: | :---: |
| ![Music library](docs/DSi-Music/images/pc-library-en.png) | ![Filtered tracks](docs/DSi-Music/images/pc-search-en.png) |

| F1 · Local music | Mini mode |
| :---: | :---: |
| ![F1 · Local music](docs/DSi-Music/images/pc-player.png) | ![Mini mode](docs/DSi-Music/images/pc-mini.png) |

| F2 · Send to DSi | F3 · Receive on PC |
| :---: | :---: |
| ![F2 · Send to DSi](docs/DSi-Music/images/pc-send.png) | ![F3 · Receive on PC](docs/DSi-Music/images/wifi-pc.png) |

| F4 · Convert | F5 · Connect |
| :---: | :---: |
| ![F4 · Convert](docs/DSi-Music/images/pc-convert.png) | ![F5 · Connect](docs/DSi-Music/images/pc-link.png) |

| USB audio | F6 · 22 themes |
| :---: | :---: |
| ![USB audio](docs/DSi-Music/images/pc-usb.png) | ![F6 · 22 themes](docs/DSi-Music/images/pc-themes-en.png) |

**Only F4 conversion** needs Python 3.12 x64 for Windows. Keep the entire `PC/` folder together in a writable location and run `PC/Install-Converter.cmd` once while online. Turn off **F6 → Blur** for crisp text, covers and controls across all 22 skins. Turn it back on for the original handheld look. Selecting a skin in **F6** saves it immediately on the PC. **Apply to DSi** sends it to the connected handheld.

Handheld captures come from melonDS and desktop captures from the Windows app with test files. Connection examples use simulated devices.

## Languages and resources

- Both handheld editions use C and ARM assembly for graphics and audio, and Rust for queue ordering. The DSi edition also uses Rust for playback state, library search and file parsing.
- The Windows app uses C# and .NET 10 WinForms. Python prepares assets and converts media. C++ drives emulator tests. Shell, PowerShell and Make run builds and validation.

[Handheld guide](docs/DSi-Music/Guide.en.md) · [Themes](docs/DSi-Music/Themes.md) · [Media](docs/DSi-Music/Media.md) · [Windows](docs/DSi-Music/Desktop.md) · [Wi-Fi](docs/DSi-Music/WiFi.md) · [USB](docs/DSi-Music/USB.md)

This is independent homebrew. Original handheld code is offered under RPSL 1.0. **Source.zip** on the same release contains the modified Helix sources and build instructions. The PC application, fonts and third-party components have separate notices.

[Build](BUILD.md) · [Credits](distribution/CREDITS.md) · [Notices](NOTICE.txt) · [RPSL 1.0](LICENSE)

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
