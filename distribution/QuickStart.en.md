> **0.53.0-dev.2 · 개발 중인 시험판 / Development preview**
> Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
>
> 본체 소스와 수정 내역은 같은 릴리스의 `Source.zip`에 있습니다.
> Handheld source and modifications are in `Source.zip` under RPSL 1.0. See `NOTICE.txt` and the license text.

For conversion (F4) only, install Python 3.12 x64 and run `PC/Install-Converter.cmd` once while online. Keep the PC folder together in a writable location. Convert Xvid and other MPEG-4 Part 2 video to MJPEG or H.264 before playback.

# DSi Music 0.53 quick start

DSi Music plays MP3 and FLAC on a Nintendo DSi. Starting with 0.53, a single ROM (`roms/dsi_music.nds`) covers normal playback, the Wi-Fi link to a PC and DSpico USB audio. A single Windows x64 program (`DSi-Music.exe`) covers every PC feature. Nothing changes the firmware of your console or cartridge.

> Back up your card to a PC before you start. Keep your existing music, settings and pairing files.

## Choose a package

| File | What it holds | Choose it if |
|---|---|---|
| `DSi-Music-0.53.0-dev.2.zip` | `SD/` for the card and `PC/` for the Windows program | You are new or want the PC program too |
| `DSi-Music-0.53.0-dev.2-SD.zip` | Top-level `roms/` and `_dsimusic/` folders, guides and notices | You only need to update the card |

Neither ZIP contains music, personal settings or play history.

## First-time setup

1. Extract the ZIP on your PC.
2. Merge just the **`roms/` and `_dsimusic/` folders** into the root of a FAT32 card. They are inside `SD/` in the full ZIP and at the top level of the SD-only ZIP. Keep any existing folders.
3. Check that the card has `roms/dsi_music.nds` and 14 theme folders under `_dsimusic/themes/`. Each theme folder holds a `theme.ini` and a `theme.pak`.
4. Put some MP3 or FLAC files in any folder, for example `Music/`.
5. Keep `PC/DSi-Music.exe` from the full ZIP on your Windows PC. Do not copy it to the card.
6. Launch `roms/dsi_music.nds` on the DSi in **TWL mode**. Pick a folder and track with the D-pad and press A.

```text
Card root
├─ roms
│  └─ dsi_music.nds
├─ _dsimusic
│  └─ themes
│     └─ 14 theme folders
└─ Music
   └─ Favourite song.flac
```

On a DSpico, a short USB choice appears right after launch. For normal playback press B or wait about 1.25 seconds.

## Updating from 0.52

If you use the 14 standard 0.52 themes unmodified, they are identical to the 0.53 ones. In that case you only need to do this.

1. Back up `roms/dsi_music.nds` from the card to your PC.
2. Replace it with `roms/dsi_music.nds` from the new ZIP.
3. Leave `_dsimusic.cfg`, the `_dsimusic/` folder and your music as they are. Keep `_dsimusic/wifi/`, which holds your Wi-Fi pairing.

Back up any personal theme edits first. You can restore individual missing themes from `_dsimusic/themes/`. Older Wi-Fi or USB ROMs can stay on the card as backups. The new ROM opens every mode.

## Basic controls

| Where | What to do |
|---|---|
| Player | A plays or pauses, B opens Files, Up and Down change volume, Left and Right seek ten seconds |
| Changing tracks | Tap L or R for the previous or next track. Hold for about half a second to seek |
| Menus and settings | X opens the current menu, START opens settings |
| Screens and lock | Tap SELECT to turn the screens off or on. Hold it for about a second to lock or unlock controls |
| Exit | Unlock, release all keys, then press START and SELECT together |

Open **설정 → 조작 → 언어** and select **English**. From the player or file list, press START, X, X, A. Press A again to switch back to Korean.

## Changing the theme on the DSi

1. From the player press **START → X → A**.
2. Move with the D-pad to preview each theme on the upper screen.
3. Press A or tap a cover to apply it. Press B or X to cancel and keep your current theme.

## Using the PC program

Open `DSi-Music.exe` on Windows x64. The basic player needs no installation or sign-in. Click **English** at the top of the window to switch the language.

| Key | Tab | What it does |
|---|---|---|
| F1 | PC Music | Plays MP3 and FLAC on the PC. Open files with Ctrl+O or drop them in |
| F2 | Send | Sends files from the PC to the DSi |
| F3 | Receive | Browses the DSi folders, downloads files and plays tracks on the DSi |
| F4 | Convert | Prepares video, pictures and documents that the DSi cannot open directly |
| F5 | Connect | Handles Wi-Fi pairing and the listener, and DSpico USB audio |
| F6 | Skins | Applies the 14 looks on the PC and on the DSi |

Click **Mini player** in the title bar or press **Ctrl+M**. The mini player keeps only the minimize and close controls. Click **Expand**, press **Ctrl+M** again or press **Esc** to restore the previous window size or maximized state. In a narrow window, look for the small window icon in place of the Expand label.

### Applying and reverting a skin on the PC

- Click a cover once to preview it across the whole window. Use the arrow keys or the mouse wheel to browse.
- Double-click, press Enter or click **Apply to PC** to save it. The cover with a check mark is the saved skin.
- Press Esc or click **Revert** to cancel the preview. Switching tabs without saving also brings back the saved skin.
- While connected over Wi-Fi, **Apply to DSi** sends the previewed skin to the console. **Use DSi skin** saves the console's current theme on the PC. To match both devices, apply it on the PC first, then on the DSi. You can also keep different looks on each.

## Connecting to a PC over Wi-Fi

### One-time setup

1. Register your router on the DSi. The network must be **2.4 GHz WPA2-PSK (AES)** with DHCP. In DSi System Settings choose **Internet → Connection Settings → Advanced Setup → an empty connection 4, 5 or 6 → WPS → Push-button**, then press the WPS button on the router. Run the connection test on the console.
2. Pair the card. Insert the card in a card reader on your PC. In the PC program open **Connect (F5) → Wi-Fi link → Pair / check SD** and choose the card root. When it finishes, eject the card safely and put it back in the DSi.

A card already paired on the same Windows account needs no new pairing. If you use both a DSpico and the internal SD, pair the card the player reads its settings from. The player uses the DSpico card first and falls back to the internal SD.

WEP, open networks, WPA, TKIP and WPA3-only networks do not work. Avoid guest networks and settings that block devices from talking to each other.

### Each time you connect

1. Connect the PC to the same router as the DSi.
2. In the PC program choose **Connect → Wi-Fi link → Refresh**, pick the address and click **Start listener**. If the firewall asks, allow access only on a trusted private network.
3. Launch the player on the DSi and press **X → Y → A** from Files or the player. Start from Files if you reassigned X during playback.
4. If the DSi cannot find the PC, press Y on the search screen and enter the address shown on the PC.
5. When you are done, press B on the DSi and click **Stop listener** on the PC.

### What you can do once connected

- **Send (F2)** Drop files in and click **Send all** or **Send selected**. With automatic sorting, files go to `music`, `photo`, `video`, `books`, `documents` or `inbox` by file type.
- **Receive (F3)** Open a card folder, pick files and click **Download**. They are saved to `Downloads/DSi Music/` in your user folder by default.
- **Pick songs from the PC** Select a track in Receive and click **Play on DSi** or **Queue on DSi**.
- **Control playback from the PC** Choose **Wi-Fi** on the lower screen of the PC player to skip tracks, play or pause, seek ten seconds and change volume, repeat and shuffle. The sound comes from the DSi.

Each file must be smaller than 2 GiB, and up to 512 files can be queued. Music pauses during a transfer and then resumes. Files with the same name are never overwritten. Do not remove the card or turn off the console before a transfer finishes.

The `_dsimusic/wifi/` folder on your card holds your personal pairing. Do not share it or copy it to another card.

## DSpico USB audio

Connect the DSpico to the PC with a USB data cable to send sound either way. **Plug USB-C headphones into the PC.** The cartridge cannot drive headphones directly or expose the microSD card as USB storage. Only one direction works at a time.

1. With the DSi powered off, insert the DSpico with its microSD.
2. Launch `roms/dsi_music.nds` in TWL mode. The USB choice appears for about 1.25 seconds. Press SELECT to extend it to 12 seconds.
3. Hold one of the button combinations below, or its tile on screen, for about a quarter of a second.
4. Once the mode is ready, connect the DSpico to the PC with a data cable.
5. Start at a low volume.

| Combination | Direction | How to use it |
|---|---|---|
| **A+X** | Internal SD music to PC headphones | Play as usual, with multiple tracks and playlists. On the PC open **Connect → USB audio**, choose the output and click **Monitor on PC** |
| **A+R** | One cartridge track to PC headphones | Choose a track and wait for it to load before connecting the cable. Up to 10 MiB. Click **Monitor on PC**, then press A on the DSi |
| **A+Y** | PC sound to the DSi | Choose **DSi Music Speaker** as the Windows sound output. Listen on the DSi speaker or its headphone jack. Up and Down set volume, A mutes |
| **B** or wait | Normal playback | USB stays off |

- Hold B for about 0.6 seconds to leave single-track or speaker mode.
- To change direction, stop the sound on the PC, unplug the cable and power-cycle the DSi.
- If you are already in normal playback, **X → Y → Y** shows the USB instructions. Restart the player to choose a USB mode.
- Do not use Wi-Fi while USB audio is running.
- If a drive called `RPI-RP2` appears on the PC, copy nothing to it and eject it safely. It shows up when the cartridge alone is connected to the PC.
- When you finish with A+Y, switch the Windows sound output back to your usual device.

## Not yet tested on real hardware

0.53 has been tested on a PC and in a virtual DSi. The items below have not yet been checked on a real DSi or real equipment. Keep your card backup ready in case you need to roll back.

- Running the combined 0.53 ROM on a real DSi and the USB choice at DSpico startup
- Wi-Fi association with a real router and real wireless transfer speed
- USB recognition and listening between a real DSi and a PC
- Running on a 3DS
- Pictures, books, portrait reading and forced video playback
- Sound quality, battery life and cartridge behaviour on real hardware

## Hardware checklist

Tick each item you confirm. If something fails, note the step and what the screen showed. It makes the cause much easier to find.

### Setup

- [ ] The card is backed up on a PC
- [ ] The card has `roms/dsi_music.nds` and 14 theme folders
- [ ] Existing `_dsimusic.cfg`, `_dsimusic/` and music are still there
- [ ] The player opens in TWL mode and shows the file list

### Playback

- [ ] An MP3 plays from start to finish without dropouts
- [ ] A FLAC plays from start to finish without dropouts
- [ ] Volume, ten-second seek and previous and next track work
- [ ] Music keeps playing with the lid closed
- [ ] After a restart the last track returns, paused
- [ ] Changing the theme on the DSi and pressing B brings back the original theme

### PC program

- [ ] `DSi-Music.exe` opens and each tab from F1 to F6 opens
- [ ] MP3 and FLAC play in PC Music
- [ ] Ctrl+M opens the mini player and pressing it again restores the window
- [ ] A double-clicked skin is saved, and Esc reverts a different preview

### Wi-Fi

- [ ] The router is registered by WPS in DSi Advanced Setup 4–6 and the connection test passes
- [ ] Card pairing on the PC is complete
- [ ] After Start listener on the PC, X → Y → A on the DSi connects
- [ ] When discovery fails, entering the address with Y connects
- [ ] A file sent from the PC opens on the card
- [ ] A file received from the DSi arrives on the PC
- [ ] A track chosen on the PC plays on the DSi and the PC controls playback
- [ ] Apply to DSi and Use DSi skin move the theme both ways
- [ ] B on the DSi and Stop listener on the PC end the session cleanly

### DSpico USB

- [ ] The USB choice appears at launch and SELECT extends it
- [ ] A+X plays internal SD music through the PC headphones
- [ ] A+R loads one cartridge track and plays it through the PC headphones
- [ ] A+Y plays PC sound on the DSi speaker or headphones
- [ ] Holding B leaves single-track and speaker modes
- [ ] After a power cycle you can switch to another direction
