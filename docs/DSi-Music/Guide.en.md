# DSi Music · English guide

[한국어 사용법](Guide.md) · [Wi-Fi to PC](WiFi.md) · [DSpico USB audio](USB.md) · [Themes](Themes.md) · [Project home](../../README.en.md) · [Validation](../../BUILD.md)

Starting with 0.53.0-dev, one ROM, `roms/dsi_music.nds`, covers normal playback, the Wi-Fi link to a PC and DSpico USB audio. One Windows x64 program, `PC/DSi-Music.exe`, covers every PC feature. Neither updates or flashes any firmware.

**PC link.** From the player press **X → Y** to open the PC link, then **A** for Wi-Fi or **Y** for USB instructions. Choose a USB mode at startup. For Wi-Fi, first enroll a 2.4 GHz WPA2-AES network with the WPS button in one of DSi Advanced Setup slots 4–6. WEP networks are not supported. Pair the card with the PC once, and the pairing is kept across updates. The [Wi-Fi guide](WiFi.md) covers two-way file transfer, selecting songs and controlling playback from the PC. The PC program and a virtual DSi have been tested together. Association with a physical access point is unverified.

**DSpico USB at startup.** When the ROM starts from a DSpico, it first shows a short USB choice for about 75 frames. Press SELECT to extend it to 12 seconds or B to continue normally. Hold **A+X** to send internal SD music to headphones connected to the PC, **A+R** for a single buffered cartridge track or **A+Y** to play PC sound through the DSi. Hold each chord for about 15 frames. See the [DSpico USB guide](USB.md) for cables and Windows setup.

## Start here

Use a Nintendo DSi in TWL mode. Normal playback uses the DSi sound hardware. It needs no USB connection or change to your cartridge firmware.

1. Back up your card. Extract `DSi-Music-0.53.0-dev.zip` on your PC. On a healthy FAT32 card, copy the contents of its `SD` folder to the root and keep `PC/DSi-Music.exe` on your Windows x64 PC. The optional `DSi-Music-0.53.0-dev-SD.zip` has two top-level folders to copy, `roms/` and `_dsimusic/`. Keep the guides and license files on the PC. Keep the paths `roms/dsi_music.nds` and `_dsimusic/themes/` intact. Each of the 14 theme folders contains a `theme.ini` and a `theme.pak`. Keep your existing music, saves and settings.
   If your card has all 14 standard v0.52 theme packs unmodified, they are byte-identical to the new ones, so you can replace just `roms/dsi_music.nds`. Keep `_dsimusic.cfg` and the `_dsimusic` folder. You can leave older `dsi_music_wifi.nds` or USB ROMs on the card as backups. Your Wi-Fi pairing stays valid.
2. Put a few MP3 or FLAC files in a folder such as `Music`. Launch `roms/dsi_music.nds` in TWL mode. The standard build tries the cartridge filesystem (`fat:/`) first, then the internal SD (`sd:/`). Settings and themes stay on the first available drive. Choose **Device → Storage** to browse another one.
3. **Switch to English** by pressing START, X, X, A on a fresh Korean setup. With the stylus, tap **설정 → 조작 → English**. The language row always shows both language names. Menus change immediately. Your song titles, paths and lyrics stay as written.
4. Open a folder or track with A. On a later launch the player can return to the last track, paused. Press A to continue.

| Input settings | Button selection | Actions |
|---|---|---|
| ![Choose English](images/input-en.png) | ![Select a key](images/buttons-en.png) | ![Assign an action](images/actions-en.png) |

## Pictures, books and video

Copy your files to any visible folder on the card. In Files, tap **≡ List** if you are seeing covers. Choose a file and press **A** to open it. Press **B** to return to the list. These files stay out of the music queue and are never changed. Music keeps playing while you read or look at pictures.

### Pictures

The player opens JPEG (baseline and some progressive files), PNG, APNG, GIF, BMP, WebP, QOI, TIFF, ICO, CUR, WBMP, TGA, PCX, merged PSD, DDS, PNM, XBM, XPM, SGI, Sun raster and DIB files up to 32 MiB. Large baseline JPEG and PNG files are reduced as they load. Some large JPEGs first show a quick preview and sharpen when you press X. Other formats depend on decoded size, compression and available memory. Animated GIF and APNG files play when their canvas fits within 65,536 pixels in total. For larger animations, expect the first frame only or convert the file on a PC.

L and R show the previous or next picture in the folder and wrap around at the ends. A shows the next picture, or plays and pauses an animation. X zooms in four steps up to eight times. The D-pad or a drag pans. Y rotates a quarter turn and START spreads the picture across both screens. On the touch screen, tap the picture to zoom or swipe sideways to change pictures.

For DNG, ARW, SR2, CR2, NEF, NRW, PEF, SRW, RW2, ORF and RAF files, the player can show an embedded JPEG preview. A compatible preview is required. Develop other raw files on a computer and export a JPEG.

Use the PC tool below for HEIC, HEIF, HIF, AVIF, JPEG 2000, ICNS and PFM, or for supported pictures that exceed the player's memory limits. When a `.dspg` with the same base name sits next to such a picture, the player opens it instead.

### Books and documents

- **Text and Markdown** such as TXT, LOG, CSV, SRT, JSON and MD files. Use UTF-8, UTF-16 with a BOM, or Korean CP949. The file limit is 2 MiB.
- **E-books** in EPUB, KEPUB, FB2, FB2.ZIP, FBZ, MOBI, AZW, AZW3, KF8, PRC, PDB, TCR, RTF and HTML. DOCX, ODT, FODT, HWPX and HML documents open as read-only text. Each chapter or document holds up to 2 MiB of text. Books with DRM do not open. Palm files need uncompressed or PalmDOC-compressed text. AZW3 and KF8 use the first text flow in source order. Fixed layouts, fragment order and inline pictures may differ. In EPUB the player follows the package reading order and uses navigation labels when available. A picture-only chapter opens as a picture.
- **Comics** in CBZ, ZIP, CBT and TAR archives of pictures open in numbered page order. Each page picture can be up to 4 MiB. Use the PC tool for CBR, RAR, CB7 and 7Z. Encrypted archives do not open.
- **PDF** supports text extraction from compatible unencrypted files with classic cross-reference tables and some single-JPEG scans. L and R change PDF pages. For the exact page layout, use the PC tool below. Keep the resulting `.dspg` next to the PDF with the same base name to open that version automatically.

In text files and books, A or R turns to the next page and L to the previous one. In a text PDF, A turns pages and L and R change PDF pages. Left and Right also turn pages. Up and Down move ten pages, or to the previous or next chapter in a book with chapters. X changes the text size. Y switches night mode, or shows the raw Markdown in an MD file. You can also tap the left or right side of the touch screen or swipe. On page images and scans, X zooms in three steps, Y inverts the colors and the D-pad or a drag pans. In comics, A, L and R turn pages, X zooms, Y rotates and the D-pad pans.

### Reading tools, portrait and bookmarks

Press START while reading to open **Reading tools**. Up and Down select a row, Left and Right change it, A applies it and B returns to the page. In comics some rows change to **Rotate**, **Display** and **Zoom**.

- **Orientation** offers Normal, **Portrait R** and **Portrait L**. Portrait turns the text a quarter turn so you can hold the DSi sideways like a book, with the text running across both screens. The D-pad and touch follow the turned text. Tap the footer to open the tools. Comics and pictures rotate instead.
- **Paper** offers Normal, Sepia and Night. Page images offer Normal and Night. In comics, **Display** shows one screen or spans both.
- **Spacing** sets Normal or Wide line spacing for text. Page images and comics show **Zoom** here.
- **Contents** lists chapters or PDF pages. In plain text and Markdown it lists headings that start with `#`, `CHAPTER` or `제` and a number, or offers steps of 10 percent if there are none.
- **Add bookmark** marks the current page and **Remove bookmark** clears it. Each file keeps up to eight bookmarks. Open **Bookmarks** to jump to one with A or delete it with X.
- **Go to** moves by percentage in steps of five. Tap a point on the row to choose a position, then press A to go there.
- **Auto turn** turns the page every 10 to 90 seconds. It pauses while the tools are open and stops at the end.

The player remembers your last page, orientation, paper, text size, spacing and comic display for up to 48 files in `_dsimusic/reading.dat`. It saves when you close the file and about once a minute while you read. In books and comics, a ★ before the page number means the current page is bookmarked. A file is recognized by its path, size and the first and last 192 bytes. Moving or renaming a file resets its place. A change in the middle that preserves the file size can keep the old position. If the card cannot be written, the bookmark row shows **Save failed**. Pictures are not remembered.

### Video

Video pauses the music and restores its position and play state when you leave. If memory is tight, the player may need to seek back to the original music position. This can take longer, and the position in long VBR MP3 tracks can be approximate. A plays or pauses, Left/Right seek ten seconds, Up/Down change volume, X restarts and Y toggles mute. Tap the time bar to seek. Closing the lid pauses video. Press A to continue.

The player reads small AVI, MP4, MOV, M4V, 3GP, MKV, FLV, WebM, IVF, MoonShell DPG, MPG, VOB, TS, M2TS, raw H.264 and Y4M files. It decodes H.264 Baseline, MPEG-4 Part 2, MPEG-1, MPEG-2, VP8 and MJPEG video with MP3, AAC-LC, MP2, Opus, Vorbis or PCM sound, depending on the container. WebM needs VP8 video. Opus uses fixed packet durations up to 20 ms. Vorbis supports one or two channels at 8–48 kHz with blocks up to 2,048 samples. Variable frame timing is supported in compatible MP4, WebM, MKV and FLV files with strictly increasing presentation times and no frame reordering. For H.264 and MPEG-4 Part 2 use progressive I/P frames. Most codecs accept even dimensions up to 352×288 or 288×352 and are scaled to fit the screen. Try 12–15 fps at 256×192 or less. For 320×240 try 10 fps first. See the [file and codec table](Media.md) for container and audio details.

If a video does not open, the player shows **X Force play or convert**. Select the file, press X and choose **Force play**. It tries frames up to 640 pixels on a side and 640×480 in total. If the sound cannot be decoded, it retries without audio and shows **Force play · No audio**. **Video only** skips the sound from the start. Forced playback can stutter, drop frames or still fail. Common phone video, higher H.264 profiles, HEVC, VP9, AV1, WMV, Ogg, RealMedia and DVD-size video still need conversion. For conversion-only extensions, the player looks for an AVI or MP4 with the same base name. For other video formats and any converted MKV, choose the exact file to play.

### PC tool

Use the PC tool when a file does not open directly. The converter is part of `PC/DSi-Music.exe`. Open **Convert** (F4), then add files or drop them onto the tab. The tool runs offline. The preset list names each option in the program, such as **Balanced · 256 / 15 fps** or **Keep video · MKV / AAC**, and the numbers below follow that order. Start with preset **1** for video, **3** for lighter playback or **6** for a long recording. If only the soundtrack needs conversion, preset **8** copies compatible H.264 Baseline, MPEG-4 Simple Profile, VP8 or MJPEG video to MKV and transcodes the first audio stream to AAC-LC. If the file exceeds the normal resolution limit or the codec is unsuitable, choose presets 1–7. The tool also renders PDF pages, supported pictures and comics as `.dspg` files and turns EPUB, FB2, RTF, TCR, HTML, DOCX, ODT, FODT, HWPX and HML into Markdown. Palm and Kindle books need a readable original or an external export. Copy the converted files to the card next to the originals, or press **Queue results** and then **Send** them over the PC link. The player uses a converted `.dspg` or `.md` with the same base name when the original cannot be read. Keep the program on the PC. The source files stay untouched.

To try the reader and player, extract `DSi-Music-0.53.0-dev-Samples.zip` and copy **DSi Music Samples** to your card. Lower the volume before playing the test tones. Files 01–04 show Korean text, Markdown, a three-page PDF and a prepared copy of its original layout. Files 05–07 are AVI, MP4 and DPG. Files 08–10 show JPEG, WebP and GIF pictures. Open the Korean story in 11 and press START, A to read in portrait. File 12 is a three-page CBZ. Files 13 and 14 are WebM and TS. Select 15 in the file list and use X → Force play to try silent playback with an unsupported AC-3 soundtrack.

| JPEG | Reading tools | Portrait reading |
|---|---|---|
| ![Evening harbour](images/en-photo-jpeg.png) | ![Orientation, contents and bookmarks](images/en-read-tools.png) | ![Turn the console to the right](images/en-read-portrait.png) |

| Files menu | Silent fallback | WebM and Opus |
|---|---|---|
| ![Select Force play in the file menu](images/en-video-menu.png) | ![Force play without AC-3 audio](images/en-video-force.png) | ![VP8 and Opus](images/en-video-webm.png) |

| Markdown | PDF layout | H.264 and AAC |
|---|---|---|
| ![Read Markdown](images/en-read-md.png) | ![Zoom and pan](images/en-read-pages.png) | ![Movie controls](images/en-video-avc.png) |

## PC program

`DSi-Music.exe` keeps every PC feature in one window. F1 to F6 open **PC Music**, **Send**, **Receive**, **Convert**, **Connect** and **Skins**. PC Music plays MP3 and FLAC on the PC. Send and Receive move files over the PC link, and Connect pairs the DSi and chooses Wi-Fi or USB. Skins offers 14 looks for the PC window. Press Enter or double-click a skin to apply it on the PC. Changing the DSi theme from the PC, or picking up the DSi theme on the PC, is a separate two-way sync over Wi-Fi. Ctrl+M switches to the mini player.

## Preview themes and sounds

| Stride · Playback | Ion Wave · Settings | Prism Air · Lyrics |
|---|---|---|
| ![Stride playback](images/en-stride.png) | ![Ion Wave settings](images/en-ion-settings.png) | ![Prism Air lyrics](images/en-prism-lyrics.png) |

Open `Theme-Gallery.html` on your computer and choose **English** to explore all 14 themes. Switch views, play a short animation or listen to all four interface sounds. The DSi images and recordings come from the standard ROM running in melonDS. The gallery now also includes captures of `DSi-Music.exe` taken on Windows. The gallery works offline.

## Default controls

| Where | What to do |
|---|---|
| Player | A plays or pauses. B opens Files. Up and Down change volume. Left and Right seek by ten seconds. |
| Top screen | Y cycles through the views you enable. Start with **START → X → Y** to edit the list. |
| Shoulder buttons | Tap L or R for the previous or next track. Hold for half a second to start seeking. The default buttons work with the lid closed unless locked. |
| Menus | X opens the current menu. The Menu button on the touch screen stays available if you remap X. |
| Files | The arrows browse. A opens the selected entry. B goes up one folder. Y switches between cover and list views. When diagnostics are displayed, Y runs the read test. |
| Queue | A plays the selection. Y toggles shuffle. X opens the edit menu. B returns to the player. Removing a track from the queue keeps the audio file. |
| Settings | START opens and closes settings. X advances a tab. Up and Down select a row. Left and Right change values. A selects or opens the row. B returns. |
| Screen and lock | Tap SELECT to turn the screens off or back on. Hold SELECT for one second to lock or unlock controls. |
| Exit | Release the keys with the player unlocked, then press START and SELECT together. |

## Make it yours

- **Display → Theme** opens the chooser when you tap the name or press A. From the player use START → X → A. Move with the D-pad to preview a cover and colors on the upper screen. When playback is paused, the default sound setting also previews the highlighted theme’s movement sound. Tap a cover, press A or tap the name at the bottom to apply it. B or X cancels. The bottom arrows change pages. Tap an arrow beside the theme name in settings to apply the next or previous theme directly.
- **Display → Top ▶** opens **View cycle**. Press Y on the Display tab or select the Top screen row and press A. Use Up/Down to move and A to toggle, or tap Off and On. Left disables a view and Right enables it. X restores all four. Press B or Y to go back, or START to close settings. Your choices survive a restart.
- By default, Y shows Art → Lyrics → Info → Scope. Leave just Art and Scope on to alternate between those two, or keep one view on to stay there. You must leave at least one enabled. If you disable the current view, the next enabled one opens. Tap a view directly on Display to show it once without changing the list. A remapped view button follows the same list.

| Display → Top ▶ | View cycle | X menu in Ion Wave |
|---|---|---|
| ![Display tab](images/display-en.png) | ![Art and Scope only](images/cycle-en.png) | ![Player menu](images/en-ion-menu.png) |

- **Input → Buttons** assigns the player controls. Select a key, then an action. `L +` and `R +` mean holding the shoulder button. X resets just the selected binding. B returns one level. START, SELECT and the settings controls stay fixed. Even if you switch every binding off, press START → X → X → Down → A to return to Buttons. Select a key and press X to reset it.
- **Input → Lid lock** blocks all button input while the lid is closed. Opening it restores the previous manual lock state. Music continues.
- **Sound → UI sounds** offers Off, Idle, Soft and On. Idle is the default and stays silent while music plays. Soft and On allow cues over music. Mute silences both. Use Off for uninterrupted listening and recording.
- **Display → Motion** controls the small animations on the player and tabs. **Display → Saver** selects a clock or track details. Test previews it. The lower screen goes dark. The clock shows `--:--` if the system time is unavailable. Tap the screen or press A to return. The wake action is consumed.
- **Device → Screen off** turns both screens off after 15, 30, 60 or 120 seconds. With the saver enabled it starts after 7, 15, 30 or 30 seconds respectively. With Screen off disabled the saver starts after 30 seconds. **Power save** reduces redraws and optional cover work. **Sound → Sleep** pauses playback and turns off the screens after 15, 30 or 60 minutes.
- **Sound → EQ** opens the ten-band equalizer. Tap a preset arrow or press X. Press A to toggle EQ, then use Left and Right to select a band and Up and Down to adjust. If boosting bass, try −3 dB headroom.

| Lid lock | Clock | Track saver |
|---|---|---|
| ![Lock while closed](images/locked-en.png) | ![Clock](images/en-saver-clock.png) | ![Track details](images/en-saver-track.png) |

## Music library

Open **X → Library → Rescan all** to build the index. Y opens search. X switches between English keys and Korean initials, Y deletes a character and START shows results. Tap the star in the player to change a favorite. Open the queue menu to reorder songs, play one next or save an M3U8 playlist.

Use a matching `.lrc` file for timed lyrics. The player reads supported embedded JPEG or PNG artwork and folder art such as `cover.jpg` or `folder.png`. External M3U, M3U8 and CUE files open from Files. For long MP3 tracks choose **Player menu → Index for seek**.

The player stores settings and the resume position in `_dsimusic.cfg` and its library, artwork cache, history, favorites and queue in `_dsimusic/`. Preserve both when moving to a different card. Keep your original folder layout. The optional **Read test** checks a selected file at four block sizes. **Save logs** in the diagnostics menu writes a rolling playback report to `_dsimusic/Play-0001.csv` or the next available number.

The offline gallery pairs DSi screens and sounds from melonDS with matching captures from the Windows program. Physical DSi audio quality, battery life and cartridge behavior still need on-device testing. Pictures, books, portrait reading and forced video in 0.52.0-dev have not yet been tested on a physical DSi. The combined 0.53.0-dev ROM, its startup USB choice and the Wi-Fi link to a physical access point also still need on-device testing.
