# DSi Fliptune · English guide

[Home](../../README.md) · [Themes](Themes.en.md) · [Drawer](Drawer.md#drawer) · [Toys](Toys.md#toy-box) · [Books, photos and video](Media.en.md) · [Windows app](Desktop.en.md) · [Wi-Fi](WiFi.md#english-quick-start) · [USB audio](USB.md#english-quick-start) · [한국어](Guide.md) · [Validation](../../BUILD.md)

This guide covers **1.0.0**. The same `roms/dsi_music.nds` plays music, connects to the Windows app over Wi-Fi and offers USB audio on a detected DSpico. The Windows x64 app is `PC/DSi-Music.exe`. Neither changes firmware.

**Wi-Fi.** Use a 2.4 GHz WPA2-PSK (AES) network in DSi Advanced Setup slots 4–6. You can use WPS for enrollment. WEP and open networks are unsupported. Pair the card with the PC once. Start listening in the PC app and press **X → Y → A** in the handheld file list or player. The [Wi-Fi guide](WiFi.md#english-quick-start) covers two-way file transfers and remote control. Update both ends for precise volume and seeking.

**DSpico USB.** Open **X → Y → Y** whenever you need USB audio. The last **Y USB** option appears only when the player detects a DSpico. For DSi to PC, play a track first. The internal SD keeps its queue. Cartridge audio buffers and repeats one track, up to about 7.5 MiB depending on free memory. Select the direction with ↑↓ and press **A**. Attach the USB data cable when prompted. Plug headphones into the PC. While the DSi plays PC sound it is also a remote control for the PC. If you turn it on in the Windows app, the DSi shows the [title, cover and lyrics](USB.md#the-pcs-song-on-the-dsi) too. To finish, press **B** and wait for confirmation before unplugging. See the [USB guide](USB.md#english-quick-start).

## Wheel Classic

Tap **MENU** during playback. Spin the wheel to highlight an item on the upper screen and press the center to open it. Choose **Music → All tracks** or **Up Next**, turn to a song and press the center to play. MENU goes back one level. Use X for file actions and queue editing.

## Stick a note on the song

| A note on the player | Drawer | Notes |
|:---:|:---:|:---:|
| ![Drawing a sticky note for the song](images/en/sticky.png) | ![Drawer](images/en/drawer.png) | ![Typing a note](images/en-drawer-memo.png) |

Tap the **pencil** beside the song title to stick a note on the song. **Drawer** in the X menu has notes, paint, a picture diary, flipbooks, mixtapes, voice notes, photo booth and a desk calendar. The bottom drawer holds [thirteen toys](Toys.md#toy-box) to fiddle with while you listen. Take a page out later and press **A** to hear the song that was playing. See the [drawer guide](Drawer.md#drawer).

The X menu has two pages. Press **Right** in the right column or tap the title to see the second one, with the drawer and its tools. In Files it also has Edit text, Rename, Use as backdrop and Into the bin.

## Start here

Use DSi (TWL) mode with access to your files. A DSpico works, and so does a launcher such as TWiLight Menu++. The 3DS family runs it through the launcher and was tried on a New 3DS XL. USB is hidden without a detected DSpico. For DS mode, an original DS or DS Lite, use the separate [DS Fliptune](DS.md#getting-started-on-a-ds-or-ds-lite) download. Other launchers have not been tried one by one.

1. Back up your card. Extract the combined `DSi-Music-1.0.0.zip` on your PC. On a healthy FAT32 card, copy the contents of its `SD` folder to the root and keep the `PC` folder on your Windows x64 PC. The card-only `DSi-Music-1.0.0-SD.zip` has two top-level folders to copy, `roms/` and `_dsimusic/`. Keep the guides and license files on the PC. Keep the paths `roms/dsi_music.nds` and `_dsimusic/themes/` intact. Each of the 22 theme folders contains a `theme.ini` and a `theme.pak`. Keep your existing music, saves and settings.
   If your card has all 14 previous packs, replace `roms/dsi_music.nds` and add `folder/`, `soda/`, `orbit/`, `ipod/`, `itunes/`, `classicamp/`, `luna/` and `diner/` under `_dsimusic/themes/`. Preserve your custom themes, `_dsimusic.cfg` and `_dsimusic/wifi/`. Existing pairing data can be reused.
2. Put a few MP3, FLAC or other [supported files](Formats.md#english) in a folder such as `Music`. Launch `roms/dsi_music.nds` in TWL mode. The player tries the internal SD (`sd:/`) first when the launcher sets it as the default. Otherwise it tries the cartridge (`fat:/`) first. If the first drive is unavailable, it tries the other one. Settings and themes stay on the first available drive. Choose **Device → Storage** to browse another one.
3. **Switch to English** by pressing START, X, X, A on a fresh Korean setup. With the stylus, tap **설정 → 조작 → English**. The language row always shows both language names. Menus change immediately. Your song titles, paths and lyrics stay as written.
4. Open a folder or track with A. On a later launch the player can return to the last track, paused. Press A to continue.

| Files | Player | X menu | Second page |
|:---:|:---:|:---:|:---:|
| ![Folders and songs](images/en/files.png) | ![Now playing](images/en/player.png) | ![The first page of the X menu](images/en/menu.png) | ![The drawer and its tools](images/en/menu2.png) |

| Input settings | Button selection | Actions |
|---|---|---|
| ![Choose English](images/input-en.png) | ![Select a key](images/buttons-en.png) | ![Assign an action](images/actions-en.png) |

## Pictures, books and video

Copy your files to any visible folder on the card. In Files, tap **≡ List** if you are seeing covers. Choose a file and press **A** to open it. Press **B** to return to the list. These files stay out of the music queue. Reading does not change them. To edit a TXT, MD, LRC, SRT, CSV or M3U8 file, choose **X → Edit text**. Music keeps playing while you read or look at pictures.

### Pictures

The player opens JPEG (baseline and some progressive files), PNG, APNG, GIF, BMP, WebP, QOI, TIFF, ICO, CUR, WBMP, TGA, PCX, merged PSD, DDS, PNM, XBM, XPM, SGI, Sun raster and DIB files up to 32 MiB. Large baseline JPEG and PNG files are reduced as they load. Some large JPEGs first show a quick preview and sharpen when you press X. Other formats depend on decoded size, compression and available memory. Animated GIF and APNG files play when their canvas fits within 65,536 pixels in total. For larger animations, expect the first frame only or convert the file on a PC.

L and R show the previous or next picture in the folder and wrap around at the ends. A shows the next picture, or plays and pauses an animation. X zooms in four steps up to eight times. The D-pad or a drag pans. Y rotates a quarter turn and START spreads the picture across both screens. On the touch screen, tap the picture to zoom or swipe sideways to change pictures.

For DNG, ARW, SR2, CR2, NEF, NRW, PEF, SRW, RW2, ORF and RAF files, the player can show an embedded JPEG preview. A compatible preview is required. Develop other raw files on a computer and export a JPEG.

Use the PC tool below for HEIC, HEIF, HIF, AVIF, JPEG 2000, ICNS and PFM, or for supported pictures that exceed the player's memory limits. When a `.dspg` with the same base name sits next to such a picture, the player opens it instead.

### Books and documents

- **Text and Markdown** such as TXT, LOG, CSV, SRT, JSON and MD files. Use UTF-8, UTF-16 with a BOM, Korean CP949 or Japanese Shift-JIS and EUC-JP. CSV and TSV files and tables in Markdown keep their columns. The file limit is 2 MiB.
- **E-books** in EPUB, KEPUB, FB2, FB2.ZIP, FBZ, MOBI, AZW, AZW3, KF8, PRC, PDB, TCR, RTF and HTML. DOCX, ODT, FODT, HWPX and HML documents open as text. HWP and HWT files from Hangul 5.0 on show text and tables, PPTX files the text of their slides and XLSX files their sheets as tables. Locked HWP files do not open. Each chapter or document holds up to 2 MiB of text. Books with DRM do not open. Palm files need uncompressed or PalmDOC-compressed text. AZW3 and KF8 use the first text flow in source order. Fixed layouts, fragment order and inline pictures may differ. In EPUB the player follows the package reading order and uses navigation labels when available. A picture-only chapter opens as a picture.
- **Comics** in CBZ, ZIP, CBT and TAR archives of pictures open in numbered page order. Each page picture can be up to 4 MiB. Use the PC tool for CBR, RAR, CB7 and 7Z. Encrypted archives do not open.
- **PDF** files show their text, including the compressed objects of PDF 1.5 and later. Damaged tables of contents are rebuilt by scanning the file, and scanned pages appear as pictures. Encrypted files do not open. L and R change PDF pages. For the exact page layout, use the PC tool below. Keep the resulting `.dspg` next to the PDF with the same base name to open that version automatically.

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

The player reads small AVI, MP4, MOV, M4V, 3GP, MKV, FLV, WebM, IVF, MoonShell DPG, MPG, VOB, TS, M2TS, raw H.264 and Y4M files. It decodes H.264 Baseline, MPEG-4 Part 2 (DivX and Xvid), DivX 3, H.263, MPEG-1, MPEG-2, VP8 and MJPEG video with MP3, AAC-LC, MP2, Opus, Vorbis or PCM sound, depending on the container. WebM needs VP8 video. Opus uses fixed packet durations up to 20 ms. Vorbis supports one or two channels at 8–48 kHz with blocks up to 2,048 samples. Variable frame timing is supported in compatible MP4, WebM, MKV and FLV files with strictly increasing presentation times and no frame reordering. For H.264 use progressive I/P frames. Most codecs accept even dimensions up to 352×288 or 288×352 and are scaled to fit the screen. For H.264 try 12–15 fps at 256×192 or less, and 10 fps at 320×240. In an emulator DivX and Xvid ran at 25 fps in 256×192 and skipped some frames of busy scenes at 24 fps in 320×240. See the [file and codec table](Media.en.md#what-plays-without-converting) for container and audio details.

**Subtitles.** Put an SMI, SRT, ASS, SSA or VTT file with the same name next to the video, for example `trip.avi` with `trip.smi` or `trip.en.srt`. START switches languages or hides the text. L and R shift it by half a second, up to a minute either way.

**Animated memos.** Old `.ppm` memos drawn on a DSi open with A and play with their sound. They cannot be edited.

If a video does not open, the player shows **X Force play or convert**. Select the file, press X and choose **Force play**. It tries frames up to 640 pixels on a side and 640×480 in total. If the sound cannot be decoded, it retries without audio and shows **Force play · No audio**. **Video only** skips the sound from the start. Forced playback can stutter, drop frames or still fail. Common phone video, higher H.264 profiles, HEVC, VP9, AV1, WMV, Ogg, RealMedia and DVD-size video also need conversion. For conversion-only extensions, the player looks for an AVI or MP4 with the same base name. For other video formats and any converted MKV, choose the exact file to play.

### PC tool

Use the PC tool when a file does not open directly. `PC/DSi-Music.exe` runs on its own, but conversion is optional and needs a one-time setup. Install Python 3.12 for Windows x64, then run `PC/Install-Converter.cmd` once. This step needs an internet connection. Then open **Convert** (F4) and add files or drop them onto the tab. The preset list names each option in the program, such as **Balanced · 256 / 15 fps** or **Keep video · MKV / AAC**, and the numbers below follow that order. Start with preset **1** for video, **3** for lighter playback or **6** for a long recording. Preset 6 now makes a 256×192, 15 fps H.264 Baseline MP4 with 160 kbps AAC. If only the soundtrack needs conversion, preset **8** copies compatible H.264 Baseline, VP8 or MJPEG video to MKV and transcodes the first audio stream to AAC-LC. Preset 8 cannot pass MPEG-4 Part 2 through. For files over the normal resolution limit or other unsuitable codecs, choose presets 1–7. The tool also renders PDF pages, supported pictures and comics as `.dspg` files and turns EPUB, FB2, RTF, TCR, HTML, DOCX, ODT, FODT, HWPX and HML into Markdown. Palm and Kindle books need a readable original or an external export. Copy the converted files to the card next to the originals, or press **Queue results** and then **Send** them over the PC link. The player uses a converted `.dspg` or `.md` with the same base name when the original cannot be read. Keep the program on the PC. The source files stay untouched.

The ZIP has no sample files. Try your own and start at a low volume.

| Photo | Book | Reading tools |
|:---:|:---:|:---:|
| ![Earth from Apollo 17](images/en/photo.png) | ![Alice's Adventures in Wonderland](images/en/epub.png) | ![Orientation, contents and bookmarks](images/en/reading.png) |

| Video with subtitles | Force play in the file menu | Spreadsheet |
|:---:|:---:|:---:|
| ![A turning Earth with a subtitle](images/en/video.png) | ![Force play and Video only](images/en/force.png) | ![A table of trip costs](images/en/xlsx.png) |

## PC program

**Ctrl+L** switches between the DS layout and a wider music library. **Ctrl+M** toggles the mini player. The title bar offers automatic sizing and 75–150% zoom. **F1–F7** open Music, Send, Receive, Convert, Connect, Skins and Drawer.

- Click or drag the playhead or volume control. Both bars in the DS view are seekable. USB audio is live, with no seek position.
- Import a folder with **Ctrl+Shift+O**, search tags with **Ctrl+F**, and click a column heading to sort. Load M3U or M3U8 playlists and save M3U8 with **Ctrl+S**. Send selected tracks with **Ctrl+Shift+S**.
- **F6** shows 22 themes. One click or an arrow key applies the selection on Windows and saves it. Syncing a theme with a paired DSi is a separate action over Wi-Fi.
- **F5 → Sync** moves only the [music and drawer pages that changed](Desktop.en.md#sync) between the card and the PC. **F5 → Now playing** sends the [song you are hearing](Desktop.en.md#now-playing) to the DSi.

![Windows library layout](images/en/pc-metro.png)

The [Windows guide](Desktop.en.md) goes through every tab.

When an external drive is missing, its tracks stay in the library and their size displays as a dash. Reconnect the drive to play them. If the USB panel shows **RPI-RP2**, do not copy anything to that drive. If it belongs to your DSpico, eject it, unplug the cable and start USB audio from PC Link before reconnecting.

![Bootloader warning in library layout](images/pc-usb-en.png)

## Preview themes and sounds

| Stride · Playback | Ion Wave · Settings | Prism Air · Lyrics |
|---|---|---|
| ![Stride playback](images/en/theme-stride.png) | ![Ion Wave settings](images/en-ion-settings.png) | ![Prism Air lyrics](images/en/lyrics-prism.png) |

These DSi images come from the standard ROM running in melonDS. The [theme page](Themes.en.md) shows all 22. To compare them and their sounds, use **Display → Theme** on the DSi or **Skins** (F6) in `DSi-Music.exe`.

## Default controls

| Where | What to do |
|---|---|
| Player | A plays or pauses. B opens Files. Up and Down change volume. Left and Right seek by ten seconds. |
| Top screen | Y cycles through the views you enable. Start with **START → X → Y** to edit the list. |
| Shoulder buttons | Tap L or R for the previous or next track. Hold for half a second to start seeking. The default buttons work with the lid closed unless locked. |
| Menus | X opens the current menu. The Menu button on the touch screen stays available if you remap X. |
| Drawer | Second page of the X menu. Hold R (L for left-handers) with the D-pad, A, X or Y to control the music from any page. |
| Files | The arrows browse. A opens the selected entry. B goes up one folder. Y switches between cover and list views. When diagnostics are displayed, Y runs the read test. |
| Queue | A plays the selection. Y toggles shuffle. X opens the edit menu. B returns to the player. Removing a track from the queue keeps the audio file. |
| Settings | START opens and closes settings. X advances a tab. Up and Down select a row. Left and Right change values. A selects or opens the row. B returns. |
| Screen and lock | Tap SELECT to turn the screens off or back on. Hold SELECT for one second to lock or unlock controls. |
| Exit | Release the keys with the player unlocked, then press START and SELECT together. |

## Make it yours

- **Display → Theme** opens the chooser when you tap the name or press A. From the player use START → X → A. Move with the D-pad to preview a cover and colors on the upper screen. When playback is paused, the default sound setting also previews the highlighted theme’s movement sound. Tap a cover, press A or tap the Apply button at the bottom to apply it. B or X cancels. The bottom arrows change pages. Tap an arrow beside the theme name in settings to apply the next or previous theme directly.
- **Display → Top ▶** opens **View cycle**. Press Y on the Display tab or select the Top screen row and press A. Use Up/Down to move and A to toggle, or tap Off and On. Left disables a view and Right enables it. X restores all four. Press B or Y to go back, or START to close settings. Your choices survive a restart.
- By default, Y shows Art → Lyrics → Info → Scope. Leave just Art and Scope on to alternate between those two, or keep one view on to stay there. You must leave at least one enabled. If you disable the current view, the next enabled one opens. Tap a view directly on Display to show it once without changing the list. A remapped view button follows the same list.

| Display → Top ▶ | View cycle | X menu in Ion Wave |
|---|---|---|
| ![Display tab](images/display-en.png) | ![Art and Scope only](images/cycle-en.png) | ![Player menu](images/en/menu-ion.png) |

- **Input → Buttons** assigns the player controls. Select a key, then an action. `L +` and `R +` mean holding the shoulder button. X resets just the selected binding. B returns one level. START, SELECT and the settings controls stay fixed. Even if you switch every binding off, press START → X → X → Down → A to return to Buttons. Select a key and press X to reset it.
- **Input → Lid lock** blocks all button input while the lid is closed. Opening it restores the previous manual lock state. Music continues.
- **Sound → UI sounds** offers Off, Idle, Soft and On. Idle is the default and stays silent while music plays. Soft and On allow cues over music. Mute silences both. Use Off for uninterrupted listening and recording.
- **Sound → Start sound** turns the sound of the picture at the start on or off. It follows the volume of the console.
- **Display → Motion** controls the small animations on the player and tabs. In **Display → Saver**, use the arrows to choose Digital, Track, Analog, Vinyl, Night or Cassette. The cassette label shows the title. The tape winds onto the right reel as playback advances and stops when paused. Tap the name or press A to preview. Off disables automatic display. Previewing while off shows the digital clock. Tap or press A to wake, or press X while unlocked to disable the saver. The lower screen stays dark. The clock shows `--:--` if system time is unavailable. Turning Motion off or Power save on stops the second hand and decorative movement.
- **Device → Screen off** turns both screens off after 15, 30, 60 or 120 seconds. With the saver enabled it starts after 7, 15, 30 or 30 seconds respectively. With Screen off disabled the saver starts after 30 seconds. **Power save** reduces redraws and optional cover work. **Sound → Sleep** pauses playback and turns off the screens after 15, 30 or 60 minutes. While the DSi plays PC sound over USB, it pauses the PC too.
- **Sound → EQ** opens the ten-band equalizer. Tap a preset arrow or press X. Press A to toggle EQ, then use Left and Right to select a band and Up and Down to adjust. If boosting bass, try −3 dB headroom. Press **Y** to step through the sound modes: Radio, Cassette, 8-bit, Karaoke and Off. They imitate older devices and work separately from the EQ. Karaoke lowers voices recorded in the center, so the result depends on the song. Mono tracks play unchanged.

| Analog | Vinyl | Night | Cassette |
|---|---|---|---|
| ![Clock with date](images/saver-analog.png) | ![Record player](images/saver-vinyl.png) | ![Moonlit lake](images/saver-night.png) | ![Tape and reels](images/saver-cassette.png) |

| Lid lock | Clock | Track saver |
|---|---|---|
| ![Lock while closed](images/locked-en.png) | ![Clock](images/en-saver-clock.png) | ![Track details](images/en-saver-track.png) |

## Music library

Open **X → Library**. The first time you open the library or the search, the player looks for music on the cartridge and the internal SD by itself. The count goes up as it works and your music keeps playing. In later runs it only checks for new and removed files. Choose **Rescan all** after editing tags in files that kept their names. Folders that cannot be read are skipped and counted on the top screen. Press Y in the library to open the [touch keyboard](Keyboard.md#find-a-song-and-save-the-queue). Type in English or Korean, including Korean initials. The upper screen shows up to six songs, with a larger preview for a single match. X switches between languages, Y deletes and L or R moves the cursor. Press START for all matches. Tap the star in the player to change a favorite.

| Library in Luna XP | Search | Songs in Amp 98 |
|:---:|:---:|:---:|
| ![The first page of the library](images/en/library.png) | ![Results while you type](images/en/search.png) | ![Numbered tracks](images/en/tracks.png) |

Highlight an artist, album or genre to see its first two songs on the upper screen. Wheel Classic keeps the list on top and the wheel below.

Open **Queue → X → Save M3U8** to name the current play order. Enter a name, check the filename and first four tracks on the top screen, then press START. Leave it blank for a numbered name. An existing playlist keeps its contents. Reopen your list in **Library → Playlists**.

Use a matching `.lrc` file for timed lyrics. The player reads supported embedded JPEG or PNG artwork and folder art such as `cover.jpg` or `folder.png`. External M3U, M3U8 and CUE files open from Files. For long MP3 tracks choose **Player menu → Index for seek**.

**A cover is missing in a large folder.** The player checks embedded art first. It then checks an estimated 128 KiB of directory entries for a separate cover. This budget applies to the list of names, so a small picture near the end can still be missed. Very large folders load covers one selection at a time. Reopen the folder after adding a picture. Keeping each album in its own folder or embedding the art in the tracks helps.

The player stores settings and the resume position in `_dsimusic.cfg` and its library, artwork cache, history, favorites and queue in `_dsimusic/`. The drawer is in `Drawer/`. Preserve all three when moving to a different card. `_dsimusic/` also holds the plays for [Songs of the month](Drawer.md#songs-of-the-month) if you turned on counting, a song handed over by the PC, the state of the [toys](Toys.md#files), small copies of the photos and drawings you looked at in the drawer (`drawer/prints/`, at most 256 of them and about 5 MB, made again if you delete them), and in `trash/` the songs that a [sync](WiFi.md#sync-with-the-pc) took off the card. That folder is never emptied by itself. Keep your original folder layout. The optional **Read test** checks a selected file at four block sizes. **START → Device → Read test → Card speed** tells you whether the card is fast enough. Leave the music on. It reads up to 4 MiB in one go and 48 short pieces from all over, writes nothing, and says in plain words what the card is good for. **Save logs** in the diagnostics menu writes a rolling playback report to `_dsimusic/Play-0001.csv` or the next available number.

Screenshots in this guide were taken in melonDS and on Windows, and some may show an earlier development build. The Wi-Fi and USB screens come from simulated devices, not from a physical DSi, access point or DSpico USB connection. Physical DSi audio quality, battery life and cartridge behavior still need on-device testing. Pictures, books, portrait reading and forced video have not yet been tested on a physical DSi. So do launchers other than TWiLight Menu++ and the Wi-Fi link to a physical access point. USB audio in both directions is confirmed on a real DSpico.
