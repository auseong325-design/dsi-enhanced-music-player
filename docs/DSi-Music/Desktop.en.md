# The Windows app

[Home](../../README.md) · [Guide](Guide.en.md) · [Themes](Themes.en.md) · [Books, photos and video](Media.en.md) · [Wi-Fi](WiFi.md#english-quick-start) · [USB audio](USB.md#english-quick-start) · [한국어](Desktop.md)

**Open `PC/DSi-Music.exe` on Windows x64.** It runs by itself, without an installer or an account. Click **English** in the title bar if it starts in Korean. You can play the MP3 and FLAC files on your PC and use all 22 themes with no console connected. Put in the card and you can also open its drawer and [sync the music](#sync).

Only the converter for books, photos and video needs a setup. Install Python 3.12 for Windows x64 and run `PC/Install-Converter.cmd` once while online.

![The music library in Crystal](images/en/pc-library.png)

| Tab | What you do there |
|---|---|
| **F1 · PC Music** | Add files and double-click to play. Put songs on the list to send. |
| **F2 · Send** | Drop files, let the app choose the folder or pick one, and send all or some of them. |
| **F3 · Receive** | Browse the folders of the DSi, download files, and play or queue songs on the console. |
| **F4 · Convert** | Prepare documents, books, photos, comics, PDF and video. |
| **F5 · Connect** | Wi-Fi, pairing the card, USB audio, [Now playing](#now-playing) and [Sync](#sync). |
| **F6 · Skins** | Click one of 22 covers. The choice is saved at once. |
| **F7 · Drawer** | See the notes and drawings from the console, edit text and back everything up. |

The pictures on this page were taken on Windows with example music and simulated devices.

## Two layouts and a mini player

**Ctrl+L** switches between the DS view and the library without stopping the music. The title bar has the same button.

| DS view | Library |
|:---:|:---:|
| ![Two screens on the left, the list on the right](images/en/pc-ds.png) | ![Controls on top, a wide list below](images/en/pc-metro.png) |

- The **DS view** is a player with two screens. On the lower one choose **PC**, **Wi-Fi** or **USB** as the thing to control, or open **Skins**.
- The **library** has the controls on top. **Playback source** on the left chooses what they control. Click **Title**, **Artist** or **Album** to sort, click again to reverse, and click **#** to get the original order back.
- **Ctrl+M** leaves only the player. **Expand** or **Esc** brings the window back.
- The magnifier sets the size: **Auto** or 75 to 150%. **Ctrl++**, **Ctrl+−** and **Ctrl+0** do the same.

![The mini player in Berry Charm](images/en/pc-mini.png)

## Lyrics and the display

![Lyrics that follow the song](images/en/pc-lyrics.png)

These are under **Menu ▼** on the player, in both layouts.

| Menu | What it does |
|---|---|
| **Lyrics** · Ctrl+Y | Shows the words in place of the title. A `.lrc` file with the name of the song comes first, then lyrics inside the MP3 or FLAC. Timed lyrics follow the song, and a click on a line jumps there. Scroll the others with the wheel. |
| **Desktop lyrics** · Ctrl+Shift+Y | Floats the current line above other windows. |
| **Track notice** | Shows the title in a corner of the screen for a moment when the song changes while the app is in the background. |
| **Logo icon** | Hides the music box beside the logo. |
| **Sleep** | Fades out over ten seconds and pauses after 15, 30, 60 or 90 minutes. |

Click the display on the player for bars, waveform, level meters or the picture of the theme. They follow the real sound. Click the clock to switch between elapsed and remaining time.

![Level meters in Studio 11](images/en/pc-level.png)

## Skins

![22 covers on three shelves](images/en/pc-themes.png)

- Click a cover or move with the arrow keys. The app changes at once and remembers it. A tick marks the current one.
- **Apply to DSi** sends the choice to a console connected over Wi-Fi. **Use DSi skin** goes the other way. The two can also stay different. Only the name of the theme is sent, and a theme missing on the card is restored in `_dsimusic/themes/`.
- **Blur** is on at first and shows the bitmap fonts and small covers of the console. Turn it off for Windows fonts and artwork redrawn at a higher resolution.
- **Cues** and **Motion** turn off the button sounds and the small animations on the PC.

### Wheel Classic and SilverMix 7

| Wheel Classic | SilverMix 7 |
|:---:|:---:|
| ![A click wheel you turn with the mouse](images/en/pc-wheel.png) | ![Album covers above the song list](images/en/pc-flow.png) |

In **Wheel Classic** drag around the wheel to change the volume. Click the center to switch to seeking. **MENU** opens songs, artists and albums above the wheel. Turn to an item, press the center to open it, and MENU to go back. It works in the mini player too.

In **SilverMix 7** press F1 to get your albums as a row of covers. Click a side cover, use the mouse wheel or drag the bar, and click the middle cover to play. The three buttons at the top right switch between the list, the DS view and the covers.

| Amp 98 | Diner 45 |
|:---:|:---:|
| ![Digital clock and level meters](images/en/pc-amp98.png) | ![The cover turns on the record](images/en/pc-diner.png) |

## Music and files

1. Add files with **Ctrl+O** or a whole folder with **Ctrl+Shift+O**. Dropping them on the window works too. The library holds up to 5,000 songs.
2. Double-click a song. **Ctrl+Space** pauses. Click or drag the seek bars and the volume, or turn the mouse wheel over them. The wheel on a seek bar moves ten seconds.
3. **Ctrl+F** searches titles, artists, albums, file names and folders. **Delete** takes selected songs off the list and leaves the files alone.
4. **Load playlist** opens M3U and M3U8. **Ctrl+S** saves the visible list, or only the selected songs, as M3U8.
5. With the DSi connected over Wi-Fi, **Send selected now** or **Ctrl+Shift+S** sends songs right away. To collect several first, use **Add to Send** and check them in F2.

![Songs waiting to be sent to the DSi](images/en/pc-send.png)

Covers come from inside the song first, then from `cover.jpg`, `folder.png`, `front.jpg` or `album.png` in its folder. A cover can be up to 4 MiB and 8,192 pixels on a side.

In a large folder the titles fill in as the files are read. Sorting and search settle at the end, so a library of several thousand songs can take a few seconds the first time.

### Convert

![Files waiting to be converted](images/en/pc-convert.png)

Check the output folder first. It is `Music/DSi Media/` in your user folder unless you change it. Start with **Balanced** for video. If the picture is fine and only the sound fails, try **Keep video**. DivX and Xvid play on the console as they are up to 352×288, so convert them only when they stutter.

A file that already exists is skipped. Cancel stops the current item and keeps the finished ones. **Results** shows what happened. Then press **Queue results** and send the files from F2. The [media page](Media.en.md#converting-on-the-pc) explains the eight presets.

## Drawer

![A mixtape with side A and side B](images/en/pc-drawer.png)

**F7** opens the `Drawer` folder of the card. The app finds a card in the reader by itself. **Change** chooses another one or a backup. Pick a kind or a month, or search text, songs and dates with **Ctrl+F**. On the right you see the note, picture, flipbook or recording, and below it the song that was playing. **Listen** plays the song if it is on the PC or the card.

![Notes and drawings in the DS view](images/en/pc-notes.png)

- **Edit** changes the text of a note. **Ctrl+S** saves it. Diary text can only be read here.
- **Copy to PC** puts the chosen item in a folder. **Add to Send** queues it for Wi-Fi.
- **Throw away** moves it to the same bin the console uses. The PC never empties the bin.
- **Back up** copies the whole drawer to a new folder with the date. For frequent backups [Sync](#sync) is faster because it copies only what is new. **Restore** brings back what is missing and asks before it replaces a different file.
- **Add stamps** turns PNG pictures into stamps for the console.
- **Add to my music** puts the songs of a mixtape in the library.

## Sync

![The card and the PC compared](images/en/pc-sync.png)

**Connect (F5) → Sync** moves only what changed between the card and the PC. A card in this PC is found by itself. If the card is in the console, connect over Wi-Fi and choose **DSi · Wi-Fi** at the top. The player on the DSi has to be 1.0 or later.

| Row | How to use it |
|---|---|
| **Music** | Choose what to keep the same with **+ Folder** or **+ Playlist**. **Compare** counts new songs, changed ones and those to remove, and **Sync** sends them. LRC lyrics, CUE files and covers go along. After a stop or a lost connection it goes on the next time. |
| **Go on** | Plays on the PC from where the DSi stopped. **To the DSi** hands over the song you are hearing here, with its position. |
| **Drawer** | **Back up** fetches only new notes, drawings and recordings. **Bring back** shows what is missing on the card or was changed on the PC, and asks first. What changed on both sides is kept twice. |
| **Heard** | **Merge** adds up the plays on the DSi and this PC. **Songs of the month** opens the page of a month. |

- On the card everything goes into `music/`, in a folder with the name you chose here. Playlists are written as M3U8. Files that are already there are not sent again.
- The × of a list only takes the list off. Its songs stay on the card.
- **Remove gone songs** is off at first. With it, songs you removed from the list on the PC move to `_dsimusic/trash/` on the card. They are not deleted, so empty that folder yourself when space runs short.
- Two PCs can use the same card. A folder with the name of one that belongs to the other PC is put there as `Album (2)`. A playlist you changed on the card is not overwritten either: the new one becomes `Name (2).m3u8`.
- Notes and drawings that a newer version replaces go to the trash of that side's drawer, where you can put them back. Lists of single lines, such as the to-do list of the desk, are joined line by line. A line that was changed differently on both sides stays as two lines.
- If you press **Back up** with an old card, the notes on that card become the current ones, and newer ones on the PC go to `Trash` in the backup folder. The PC never empties that folder by itself.
- The app keeps its notes on this in `sync/` in its settings folder. Deleting them leaves music and card alone, and only makes the next comparison slower.

## Now playing

![The song on this PC and a note for the DSi](images/en/pc-song.png)

Turn on **Send what I'm playing to the DSi** in **Connect (F5) → Now playing**, and the title, cover and lyrics of the song on the PC appear on the DSi. It works with this app and with other music apps and browsers that show up in the media controls of Windows. **It is off at first.** Everything goes only to the DSi, over the USB cable or the paired Wi-Fi link, and never to the internet.

- When the DSi plays the PC's sound over USB, the third row of its USB menu has to say **Remote and song info**, as it does from the start. The [USB guide](USB.md#english-quick-start) shows the console side.
- Over Wi-Fi the song appears in **PC remote** on the DSi. The sound stays on the PC.
- Lyrics come from the songs in your library, and from a folder of `.lrc` files if you choose one under **Lyric files**.
- Write something under **Stick a note**, choose a color and press **Stick** or **Ctrl+Enter**. It opens on the DSi and goes into the drawer as a sticky note on that song.
- **Keep a history of PC songs** is off at first too. From then on, songs you hear for more than 30 seconds are written down on this PC only, for the [songs of the month](#songs-of-the-month). They reach the card only when you press **Merge**. **Delete history** deletes all of it on this PC, and what was merged into the card goes at the next merge.

## Songs of the month

![The five songs heard most in December](images/en/pc-month.png)

**Sync → Songs of the month** shows the five songs you heard most in a month, with the drawings and words you put in the drawer. ◀ ▶ change the month. **Save picture** makes a PNG of 760×1000 pixels. **Make a mixtape** puts the five songs into the drawer of the card as a tape. To count what you hear on the DSi, turn on **Counting** in the [songs of the month](Drawer.md#songs-of-the-month) on the console and press **Merge** here.

## Wi-Fi

![The console connected over Wi-Fi](images/en/pc-wifi.png)

1. On the DSi, register a 2.4 GHz network with WPA2 (AES) in advanced connection 4–6, using the WPS button of the router. The PC has to be on the same private network. WEP and open networks are not supported.
2. Once only, put the FAT32 card in a reader and choose its root under **Connect → Wi-Fi link → Pair / check SD**. Then eject it and put it back in the console.
3. Choose the network address and press **Start listener**.
4. On the DSi press **X → Y → A** in Files or on the player. While it searches, **Y** lets you type the address.

| X menu → Y PC Link | F3 · Receive |
|:---:|:---:|
| ![The Wi-Fi page on the DSi](images/en/pclink.png) | ![Folders and songs on the DSi](images/en/pc-receive.png) |

The app can reach `music`, `photo`, `video`, `books`, `documents`, `inbox` and `Drawer` on the card. A file has to be smaller than 2 GiB, and a list holds up to 512 files. Music on the DSi pauses during a transfer. Downloads go to `Downloads/DSi Music/`. Finish with **B** on the DSi and **Stop listener** on the PC. More in the [Wi-Fi guide](WiFi.md#english-quick-start).

## USB audio

![The USB audio page](images/en/pc-usb.png)

This needs a DSpico. On the DSi press **X → Y** in Files to open PC Link. If the DSpico is recognized you see **Y USB**. Press **Y** again, choose the direction with ↑↓ and press **A**. Connect the USB data cable when the screen says it is waiting for the PC.

![Choosing the direction on the DSi](images/en/usb.png)

- **Send DSi sound to the PC.** Open a song first. Songs on the internal SD card play on through the list. A song on the cartridge is loaded into memory and repeats, up to about 7.5 MiB. Plug the headphones into the PC, choose them under **Connect → USB audio** and press **Monitor on PC**. With **Play on connect**, which is on at first, it starts by itself while the app is open. The delay shown leaves out the headphones, and Bluetooth usually adds 100 ms or more.
- **Play PC sound on the DSi.** Choose **DSi Music Speaker** as the output in the sound settings of Windows. Start at a low volume. ↑↓ change it and **A** mutes. Turn on [Now playing](#now-playing) to see the title and lyrics as well.
- To finish, stop listening on the PC, press **B** on the DSi and wait until it says the connection is released before you unplug the cable. Wi-Fi and files on the cartridge are not available in the meantime.

If a drive called **RPI-RP2** appears, copy nothing to it. It belongs to the DSpico. Eject it, unplug the cable and start again from PC Link.

## Settings and updates

The app keeps its settings in `%LOCALAPPDATA%\DSiMusic\Desktop\settings.json`. In the same folder, `library.m3u8` lists the songs of the library, `sync/` belongs to Sync and `songs/` holds the history of PC songs. Songs on a drive you unplugged stay in the list and show `—` as their size.

Pairing data is in `%LOCALAPPDATA%\DSiMusic\WiFi\identity.bin` and in `_dsimusic/wifi/` on the card. It is private. Do not put it in a ZIP you share or on someone else's card.

To update from 0.54 or later, replace `roms/dsi_music.nds` and the `PC` folder. From older versions also copy the new folders in `_dsimusic/themes/`: `folder`, `soda`, `orbit`, `ipod`, `itunes`, `classicamp`, `luna` and `diner`.

USB audio in both directions is confirmed on a real DSpico. A real Wi-Fi connection has not been checked yet. Sync, Now playing and Songs of the month were tested on Windows with a virtual console only.
