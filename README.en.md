# DSi Music

A two-screen MP3 and FLAC player for Nintendo DSi. Pick a song with the D-pad, follow the lyrics on the upper screen and keep the playback controls under your thumb. Turn the system sideways to read a book while the album plays.

[Downloads and samples](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev) · [Quick start](distribution/QuickStart.en.md) · [Full manual](docs/DSi-Music/Guide.en.md) · [한국어](README.md)

| Stride | Ion Wave | Prism Air |
|:---:|:---:|:---:|
| ![Stride playback controls](docs/DSi-Music/images/en-stride.png) | ![Ion Wave action menu](docs/DSi-Music/images/en-ion-menu.png) | ![Prism Air with timed lyrics](docs/DSi-Music/images/en-prism-lyrics.png) |

## Play your first song

**0.53.0-dev is a preview.** You need a FAT32 card and a launcher that runs DSi homebrew in TWL mode. The Windows app is optional.

1. Back up your card and choose a ZIP from [Releases](https://github.com/auseong325-design/dsi-enhanced-music-player/releases/tag/v0.53.0-dev).

   | Package | Download | Copy to the card root |
   |---|---|---|
   | Handheld and Windows x64 | `DSi-Music-0.53.0-dev.zip` | `roms/` and `_dsimusic/` inside `SD/` |
   | Handheld only | `DSi-Music-0.53.0-dev-SD.zip` | Top-level `roms/` and `_dsimusic/` |

2. Merge those folders. Add music to any folder on the card. If you use the 14 stock skins from 0.52, replace **only `roms/dsi_music.nds`**. Keep `_dsimusic.cfg` and the entire `_dsimusic/wifi/` directory.
3. Safely eject the card and launch `roms/dsi_music.nds` in TWL mode. Press **B** at the DSpico prompt for normal playback. Select a file and press **A**.
4. On a fresh setup, press **START → X → X → A** to switch from Korean to English. You can also use **설정 → 조작 → English**.

> The cartridge needs no firmware update. If you see a volume called `RPI-RP2`, leave it alone. The player goes on the FAT32 storage card.

<details>
<summary>Verify your download</summary>

The Windows app in this preview is unsigned. Download `SHA256SUMS.txt` from the release and use PowerShell in the same folder. Substitute the SD filename for a handheld-only download.

```powershell
Get-FileHash -Algorithm SHA256 .\DSi-Music-0.53.0-dev.zip
Get-Content .\SHA256SUMS.txt
```

Compare all 64 characters with the entry for your file. Letter case does not matter. If they differ, download the package and checksum list again before running anything.

</details>

## Make it yours

- **START → X → A** opens the 14 skins. Preview with the D-pad, apply with A or cancel with B. Each skin has its own artwork and four short sound cues.
- **START → X → Y** lets you choose which upper-screen views are in rotation. Press Y during playback to cycle through the selected views.
- **L/R** skips tracks. Left and right seek by ten seconds. The player supports M3U8 playlists, CUE sheets, timed LRC lyrics, A-B repeat, a ten-band EQ and ReplayGain.
- **Read or browse pictures while listening.** Videos pause the music and return to it on exit. Read supported PDF text directly, or use the desktop app to preserve a scanned page or complex layout. See the [format notes and controls](docs/DSi-Music/Guide.en.md).

## Connect a PC

![The English Windows app and all 14 skins](docs/DSi-Music/images/pc-themes-en.png)

On Windows x64, run **`PC/DSi-Music.exe`** and click **English** in the title bar. F1 through F6 open PC Music, Send, Receive, Convert, Connect and Skins. Click a cover to preview it and double-click to keep it. Use **Ctrl+M** for the mini player or to return to the previous size.

| Goal | How to start |
|---|---|
| Transfer files, control playback or change the handheld skin | Pair the card once in **Connect**, start listening on the PC, then press **X → Y → A** on the handheld. |
| Hear DSi audio on a PC or send PC audio to the DSi | Choose the direction at the DSpico startup prompt. Plug USB-C headphones into the PC. |
| Prepare a video or scanned book | Open **Convert (F4)** and add files. You can move the results straight to the Send list. |

Wi-Fi uses a saved 2.4 GHz WPA2-PSK (AES) connection in Advanced Setup slots 4 through 6. WPS is a way to register the router. WEP and open networks are disabled. Use USB audio and Wi-Fi in separate sessions.

## Try the optional examples

Open `Theme-Gallery.html` locally to compare the Korean and English views and play the sound cues. The optional `DSi-Music-0.53.0-dev-Samples.zip` contains 15 examples. Open files 03 and 04 to compare extracted text and fixed-layout pages from the same illustrated booklet. Lower the volume before playing test tones.

## Test coverage and feedback

Handheld screenshots come from melonDS. Desktop captures come from the Windows application. Testing included virtual SD and Slot-1 media, desktop playback and conversion, plus simulated USB and Wi-Fi links. Booting on a physical handheld, radio association, USB listening, battery life and 3DS compatibility still need hardware verification.

When reporting a problem, include the version, launch method, file format and steps to reproduce. Leave out pairing files, personal media, memory dumps and firmware.

[Build and test](BUILD.md) · [Acknowledgments and notices](distribution/CREDITS.md) · [Preview notes](CHANGELOG.md)

An independent homebrew project, unaffiliated with Nintendo. The packages contain no system firmware, commercial games or music.
