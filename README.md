# DSi Fliptune

![DSi Fliptune: the music box and the name](docs/DSi-Music/images/opening.gif)

**English** · [한국어](README.ko.md) | [Download 1.0.0](https://github.com/auseong325-design/fliptune/releases/tag/v1.0.0) · [Quick start](distribution/QuickStart.en.md) · [Guide](docs/DSi-Music/Guide.en.md) · [Film on YouTube](https://youtu.be/5ibWKmLX3-8)

A music player for the Nintendo DSi. It opens [110 file extensions](docs/DSi-Music/Formats.md#english) without conversion, from MP3 and FLAC to AAC, Opus, WMA, MIDI, trackers and console sound chips. The upper screen shows the cover, synced lyrics or a spectrum while you pick the next song on the lower one.

Two more programs come with it. **DS Fliptune** is a smaller edition for the DS and DS Lite. The **Windows app** has the same 22 themes, plays the music on your PC and keeps it in sync with the card.

| Player | Lyrics | Spectrum |
| :---: | :---: | :---: |
| ![Now playing in Lagoon CD](docs/DSi-Music/images/en/theme-lagoon.png) | ![Synced lyrics in Berry Charm](docs/DSi-Music/images/en/lyrics.png) | ![Spectrum in Metro FM](docs/DSi-Music/images/en/spectrum.png) |

## Download

| Your console | File | Open this |
|---|---|---|
| **DSi, DSi XL** | [DSi-Music-1.0.0-SD.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/DSi-Music-1.0.0-SD.zip) (8 MB) | `roms/dsi_music.nds` in DSi mode |
| **3DS family** | the same DSi file | through TWiLight Menu++ |
| **DS, DS Lite** | [DS-Music-1.0.0-NTR.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/DS-Music-1.0.0-NTR.zip) (4 MB) | `roms/ds_music.nds` |
| **DSi with the Windows app** | [DSi-Music-1.0.0.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/DSi-Music-1.0.0.zip) (96 MB) | also `PC/DSi-Music.exe` |

The console has to be able to run homebrew already. Fliptune does not change its firmware.

1. Back up your card.
2. Copy `roms/` and `_dsimusic/` from the ZIP to the root of the card. In the big ZIP they are inside `SD/`. The DS edition has `roms/` and `_dsmusic/`.
3. Put music in any folder and open the player.
4. On the DSi, press **START, X, X, A** to change the language from Korean to English. On the DS, open **설정** at the root of the card and press **A** on **언어**. In the Windows app, click **English** in the title bar.

**A** plays or pauses, **B** opens the files, **X** opens the menu and **Y** changes the upper screen. The [quick start](distribution/QuickStart.en.md) has the rest.

<details>
<summary>Updating from an alpha</summary>

Your music, settings and pairing data stay where they are. The files kept their old names.

- **From 0.54.0-alpha.7 or later:** replace `roms/dsi_music.nds` and `PC/DSi-Music.exe`. On the DS, replace `roms/ds_music.nds` and merge `_dsmusic/codecs` onto the card.
- **From 0.54.0-alpha.2:** also add `ipod`, `itunes`, `classicamp`, `luna` and `diner` to `_dsimusic/themes/`.
- **From 0.53:** also add `folder`, `soda` and `orbit`.

</details>

### What works where

| | DSi, DSi XL | 3DS family | DS, DS Lite |
|---|---|---|---|
| Music | 110 extensions | 110 extensions | 107 extensions |
| Books, photos and video | Yes | Yes | Text, pictures and DPG video |
| Drawer | Yes | Yes | Yes, without recording, camera and backdrop |
| Toys | Yes | Yes | No |
| Wi-Fi link to the PC | Yes | Not tried | No |
| USB audio | With a DSpico | No | No |

The launcher has to start the DSi edition in DSi mode with access to the card. On the 3DS side it was tried with TWiLight Menu++ on a New 3DS XL. DS cartridges need a working DLDI driver. They have not been tried one by one.

## 22 themes

Every theme has its own buttons, cover, motion and sounds. Press **START → X → A** to choose one. The [theme page](docs/DSi-Music/Themes.en.md) shows them all, and the [offline gallery](https://github.com/auseong325-design/fliptune/releases/download/v1.0.0/Theme-Gallery.html) lets you hear them in a browser.

| Wheel Classic | Studio 11 | Luna XP |
| :---: | :---: | :---: |
| ![A click wheel on the lower screen](docs/DSi-Music/images/en/theme-ipod.png) | ![Wood, brass and level meters](docs/DSi-Music/images/en/theme-studio.png) | ![Green hill and blue sky](docs/DSi-Music/images/en/theme-luna.png) |

| Amp 98 | Diner 45 | Bit Arcade |
| :---: | :---: | :---: |
| ![Green digits on black](docs/DSi-Music/images/en/theme-classicamp.png) | ![Red buttons and a checkered counter](docs/DSi-Music/images/en/theme-diner.png) | ![Pixel art with a yellow play button](docs/DSi-Music/images/en/theme-arcade.png) |

There is a ten-band equalizer with Radio, Cassette, 8-bit and Karaoke modes. You can remap the buttons, choose which upper screens **Y** steps through, and lock the controls when the lid is closed.

| Menu | Equalizer | Search |
| :---: | :---: | :---: |
| ![The X menu in Tape Deck](docs/DSi-Music/images/en/menu-tape.png) | ![Ten bands and presets](docs/DSi-Music/images/en/eq.png) | ![Results appear while you type](docs/DSi-Music/images/keys-soda.png) |

Open **X → Library** and the player finds the music on the card by itself. Press **Y** there to [search by typing](docs/DSi-Music/Keyboard.md#find-a-song-and-save-the-queue).

## A drawer that remembers the song

Tap the pencil on the player to stick a note on the song you hear. The drawer also has a notepad, paint, a picture diary, flipbooks, voice notes and a small desk with a calendar. Whatever you make is kept with the song that was playing. Find it months later, press **A**, and that song plays again.

| Sticky note | Mixtape | Desk |
| :---: | :---: | :---: |
| ![A drawing stuck on the song](docs/DSi-Music/images/en/sticky.png) | ![Side A of a 60 minute tape](docs/DSi-Music/images/en/mixtape.png) | ![Calendar and to-do list](docs/DSi-Music/images/en/desk.png) |

A mixtape really has two sides. The music stops at the end of side A until you press **Y** to turn the tape over.

| Paint | Camera | Songs of the month |
| :---: | :---: | :---: |
| ![A cat drawn with the stylus](docs/DSi-Music/images/en/paint.png) | ![Taking a photo for the diary](docs/DSi-Music/images/en-drawer-camera.png) | ![The five songs played most](docs/DSi-Music/images/en/month.png) |

Everything is saved in the `Drawer` folder as TXT, PNG, GIF, WAV and M3U8, so any computer can open it. [Drawer guide](docs/DSi-Music/Drawer.md#drawer)

### Toys in the bottom drawer

Thirteen things to fiddle with while a song plays. There is no score to beat and no end to reach. Turn a hub of the cassette with the stylus and the song winds along. Set pins in the music box to make your own tune. On the phone from 2004 you can fly a paper plane, and every song gives it a different route. DSi edition only. [Toy guide](docs/DSi-Music/Toys.md#toy-box)

| Cassette | Folding phone | Paper plane |
| :---: | :---: | :---: |
| ![Winding a cassette with a pencil](docs/DSi-Music/images/en/cassette.png) | ![The phone, open](docs/DSi-Music/images/en-toys-phone.png) | ![A paper plane between the roofs](docs/DSi-Music/images/en-toys-plane.png) |

## Read and watch

Music keeps playing while you read a book or look at photos. EPUB, comics, PDF text, DOCX, PPTX and XLSX open on the console, and you can turn it sideways and hold it like a book. Old DivX and Xvid files play as they are, with subtitles from an SRT, ASS or SMI file of the same name.

| EPUB | Photo | Video with subtitles |
| :---: | :---: | :---: |
| ![Alice's Adventures in Wonderland](docs/DSi-Music/images/en/epub.png) | ![Earth from Apollo 17](docs/DSi-Music/images/en/photo.png) | ![A turning Earth with a subtitle](docs/DSi-Music/images/en/video.png) |

Keep video small. 256×192 ran at 25 fps in an emulator, and larger or newer files need the converter in the Windows app. The [media page](docs/DSi-Music/Media.en.md) lists every format and its limits.

## With a PC

### USB audio through a DSpico

Connect a DSi with a [DSpico](https://github.com/LNH-team/dspico) to the PC by USB. Listen to the DSi on the PC, or let the DSi be the speaker of the PC. While it plays the PC's sound it is a remote control too, with the title, cover and lyrics of the song on its screens. [USB guide](docs/DSi-Music/USB.md#english-quick-start)

| Choose a direction | The PC's song on the DSi | A note sent from the PC |
| :---: | :---: | :---: |
| ![The USB menu](docs/DSi-Music/images/en/usb.png) | ![Title, cover, lyrics and buttons](docs/DSi-Music/images/en/usb-song.png) | ![A note open on the screen](docs/DSi-Music/images/en-usb-desk-note.png) |

### Windows app

A player for the music on your PC with the look of the console. It also sends files over Wi-Fi, converts video and books, and opens the drawer of the card.

![The music library](docs/DSi-Music/images/en/pc-library.png)

| Album flow in SilverMix 7 | Sync |
| :---: | :---: |
| ![Covers in a row above the song list](docs/DSi-Music/images/en/pc-flow.png) | ![Comparing the card and the PC](docs/DSi-Music/images/en/pc-sync.png) |

| Lyrics | The drawer on the PC |
| :---: | :---: |
| ![Lyrics on the DS style player](docs/DSi-Music/images/en/pc-lyrics.png) | ![A mixtape with side A and side B](docs/DSi-Music/images/en/pc-drawer.png) |

**Sync** copies only new and changed songs, picks up a song where the other side stopped, and backs up the drawer. It works with the card in the PC or over Wi-Fi. For Wi-Fi the DSi needs a 2.4 GHz network with WPA2 in advanced connection 4–6. [Windows guide](docs/DSi-Music/Desktop.en.md) · [Wi-Fi guide](docs/DSi-Music/WiFi.md#english-quick-start)

## DS Fliptune

The DS has 4 MB of memory, so this edition is built around playing music. It keeps the 22 themes, synced lyrics, favorites, search and resume, and shares the pages of the drawer with the DSi. [DS guide](docs/DSi-Music/DS.md#getting-started-on-a-ds-or-ds-lite)

| Amp 98 | Tape Deck | Metro FM |
| :---: | :---: | :---: |
| ![DS Fliptune in Amp 98](docs/DSi-Music/images/en/ds-classicamp.png) | ![DS Fliptune in Tape Deck](docs/DSi-Music/images/en/ds-tape.png) | ![DS Fliptune in Metro FM](docs/DSi-Music/images/en/ds-metro.png) |

## What has been tested on real hardware

Builds up to 0.61 mostly worked well on a real DSi with a DSpico, and USB audio in both directions is confirmed there. What came later has only run in an emulator and on a PC: most of the toys, camera pictures in the drawer, QR codes, sync and the PC's song on the DSi. Wi-Fi with a real router and the speed of DivX video on a real card are open too. The [release notes](CHANGELOG.md#english) have the full list.

If something breaks, please [open an issue](https://github.com/auseong325-design/fliptune/issues) with your console, launcher, version and what the screen said. English and Korean are both fine.

## Guides

| Topic | |
|---|---|
| Start | [Quick start](distribution/QuickStart.en.md) · [Guide to the DSi player](docs/DSi-Music/Guide.en.md) · [DS and DS Lite](docs/DSi-Music/DS.md#getting-started-on-a-ds-or-ds-lite) |
| Music | [Music formats](docs/DSi-Music/Formats.md#english) · [Search and playlists](docs/DSi-Music/Keyboard.md#find-a-song-and-save-the-queue) · [Themes](docs/DSi-Music/Themes.en.md) |
| While you listen | [Drawer](docs/DSi-Music/Drawer.md#drawer) · [Toys](docs/DSi-Music/Toys.md#toy-box) · [Books, photos and video](docs/DSi-Music/Media.en.md) |
| With a PC | [Windows app](docs/DSi-Music/Desktop.en.md) · [Wi-Fi](docs/DSi-Music/WiFi.md#english-quick-start) · [USB audio](docs/DSi-Music/USB.md#english-quick-start) |
| Source | [Build and test](BUILD.md) · [Changes](CHANGELOG.md#english) · [Credits](distribution/CREDITS.md) |

## Source and licenses

The console players are written in C, ARM assembly and Rust, the Windows app in C#. The handheld code is offered under the [RPSL 1.0](LICENSE). The Windows app, fonts and third-party parts have [notices of their own](NOTICE.txt). `Source.zip` in the release holds the complete source with the modified components and build instructions.

The pictures come from the 1.0.0 programs running in an emulator and on Windows, some of them from the console's screen code on a PC. Connected devices are simulated.

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.

Independent homebrew, not affiliated with Nintendo.
