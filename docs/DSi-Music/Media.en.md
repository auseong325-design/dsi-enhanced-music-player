# Books, photos and video

[Home](../../README.md) · [Guide](Guide.en.md) · [Drawer](Drawer.md#drawer) · [Music formats](Formats.md#english) · [Windows app](Desktop.en.md) · [한국어](Media.md)

**Pick a file in Files, press A to open it and B to go back.** Tapping a selected file again opens it too. If you see covers instead of a list, tap **≡ List**. Copy your files to any folder, such as `Pictures`, `Books` or `Video`. They do not appear in the music library or the queue.

| Book | Photo | Video |
|:---:|:---:|:---:|
| ![Alice's Adventures in Wonderland](images/en/epub.png) | ![Earth from Apollo 17](images/en/photo.png) | ![A turning Earth with a subtitle](images/en/video.png) |
| **START** reading tools · **L/R** pages | **X** zoom · **Y** rotate · **START** both screens | **A** pause · **←/→** ten seconds |

Music plays on while you read or look at pictures. A video pauses it, and when you close the video the song goes on from where it was. While a file loads and **B Cancel** is shown, B stops it. Nothing you open here is changed. To edit a TXT, MD, LRC, SRT, CSV or M3U8 file, choose **X → Edit text** in Files. You can also put a [sticky note](Drawer.md#drawer) on a page or a photo.

The pictures on this page come from the 1.0.0 ROM in an emulator. How long a file takes to open on a real console depends on the card and the format.

**Jump to:** [Photos](#photos-and-pictures) · [Books and documents](#books-comics-and-documents) · [Text and PDF](#text-and-pdf) · [Video](#video) · [Converting on the PC](#converting-on-the-pc)

## Photos and pictures

| WebP | Moving GIF | Comic in a CBZ |
|:---:|:---:|:---:|
| ![A tall picture and its preview](images/en/webp.png) | ![Lights moving on the water](images/en/gif.png) | ![The first of the pages](images/en/cbz.png) |

- **L / R** go to the previous or next picture in the folder and wrap around. **A** opens the next file after a still picture.
- **X** steps from fit to 2×, 4× and 8×. **Y** turns the picture by 90 degrees and **START** switches between one and two screens. The frame in the small picture is the part you see.
- When zoomed in, pan with the D-pad or drag. When the picture fits one screen, swipe sideways to change it.
- **A** pauses and plays a small **GIF or APNG**. It moves if width × height is 65,536 pixels or less. Larger animations show the first frame or need converting on the PC.

### What opens as it is

The player treats 36 extensions as pictures. The same extension can hold different compression and color formats, so some files may not open. A file can be up to 32 MiB. Large JPEG and PNG files are reduced while they load, and some large JPEG files are read again in more detail when you zoom with X.

| Kind | Extensions | Notes |
|---|---|---|
| JPEG | jpg jpeg jpe jfif mpo | Baseline and some progressive files, with EXIF orientation. The first picture of an MPO |
| PNG and animation | png apng gif | PNG, small APNG and GIF. Transparent areas are filled with the background |
| WebP and bitmaps | webp bmp dib qoi wbmp ico cur | Still WebP, lossy and lossless, bitmaps and icons |
| TIFF | tif tiff | Strips, uncompressed or with PackBits, LZW or Deflate, in gray, palette or RGB. Convert files with several pages on the PC |
| Artwork and textures | tga icb vda vst pcx psd dds | Targa, PCX, merged PSD and compatible DDS |
| Others | ppm pgm pbm pnm xbm xpm sgi rgb rgba bw sun ras | Netpbm, X bitmaps and pixmaps, SGI and Sun Raster |

**Camera RAW shows the JPEG inside the file.** This works for `dng arw sr2 cr2 nef nrw pef srw rw2 orf raf` when there is a preview the player can read. It does not develop the sensor data. Without a preview, export a JPEG on the PC.

**HEIC, HEIF, HIF, AVIF, JPEG 2000** (`jp2 j2k j2c jpc jpf jpx`), **ICNS and PFM** need the PC. The converter turns them into `.dspg` files. If `beach.heic` and `beach.dspg` are in one folder, choosing the original shows the converted file. The player looks for one with any other picture it cannot open, too.

## Books, comics and documents

| Reading tools | Held sideways like a book |
|:---:|:---:|
| ![Orientation, paper, contents and bookmarks](images/en/reading.png) | ![Two pages side by side](images/en/portrait.png) |

**To read upright pages,** open a book, press START and press A on the first row. The text turns to the right and the two screens become the left and right page. START and A once more turns it to the left, and a third time back to normal. Turn the console by 90 degrees. The D-pad and the stylus follow. Tap the footer to open the tools again.

| File | What you get |
|---|---|
| EPUB, KEPUB, KEPUB.EPUB | Chapters in the reading order of the book, with its table of contents. A chapter that is only a picture opens as a picture. In mixed chapters you mostly get the text. |
| FB2, FB2.ZIP, FBZ, HTML, HTM, XHTML, XHT | Headings and text. Links and scripts do nothing. |
| MOBI, AZW, AZW3, KF8, PRC, PDB | Text without compression or with PalmDOC compression. KF8 follows the order in the file, so fixed layouts can differ. HUFF/CDIC compression does not open. |
| HWP, HWT | Text and tables from Hangul 5.0 or later. Files with a password, distribution files and files from 3.0 or earlier do not open. |
| TCR, RTF, DOCX, ODT, FODT, HWPX, HML | Mostly text and paragraphs. Table cells are separated by spaces. |
| PPTX, PPTM, PPSX | Titles and text in the order of the slides, without pictures. |
| XLSX, XLSM | A table for each sheet with the columns lined up. Dates and thousands follow the format of the cell, and formulas show their saved result. |
| CBZ, ZIP, CBT, TAR | The pictures inside, sorted 1, 2, 10. **A** or **L/R** turn pages, **X** zooms and **Y** rotates. **START → Display** uses both screens. |
| CBR, RAR, CB7, 7Z | Not on the console. Convert them to DSPG on the PC. |

![A spreadsheet of trip costs](images/en/xlsx.png)

HWP support is based on the public file format document. Its terms ask for this notice: 본 제품은 한글과컴퓨터의 한글 문서 파일(.hwp) 공개 문서를 참고하여 개발하였습니다. (This product was developed with reference to the public document on the Hangul document file format (.hwp) by Hancom.)

- A text file, or one chapter after unpacking, can be up to 2 MiB, and a picture in a book up to 4 MiB. A ZIP can list up to 4,096 items. Encrypted files and books with DRM do not open.
- In text, **A or R** shows the next screen and **L** the previous one. Left and right do the same. In a book with chapters, up and down change the chapter. Otherwise they move ten screens. **X** switches between 12 and 16 pixel letters.

**START** opens the reading tools. Up and down choose a row, left and right change it, **A** selects and **B** goes back.

| Row | What it does |
|---|---|
| **Paper**, **Spacing** | Normal, Sepia or Night paper, and normal or wide lines. PDF and comic pages can be inverted. |
| **Contents** | Lists chapters, pages, or headings in a text file such as `# Title` and `CHAPTER 1`, up to 512. Without any it lists steps of 10%. |
| **Add bookmark**, **Bookmarks** | Marks this page. In the list, A goes there and X deletes. Up to 8 for each file. |
| **Sticky note on this page** | Puts a note on the page and keeps it in the drawer. |
| **Go to** | Moves in steps of 5%, or tap the row and press A. |
| **Auto turn** | Turns the page every 10, 20, 30, 45, 60 or 90 seconds. It waits while the tools are open and stops at the end. |

**Your place** is kept for the last 48 files in `_dsimusic/reading.dat`. It is saved when you change a bookmark, close the book or the lid, and about once a minute while you read. The player knows a file by its path, its size and a few bytes at both ends, so a file you moved starts from the beginning. If **Save failed** appears, check whether the card is full or locked.

## Text and PDF

The screen does not turn off and the saver does not start while you read. Closing the lid and the sleep timer still work.

| Button | Text and Markdown | Text of a PDF | Scanned PDF and DSPG |
|---|---|---|---|
| **A** | Next screen | Rest of the page, then the next page | Next page |
| **L / R** | One screen back or on | One sheet back or on | One page back or on |
| **← / →** | One screen back or on | Through the text of the sheet, then the next | Pan sideways |
| **↑ / ↓** | Ten screens back or on | Ten screens within the sheet | Pan up and down |
| **X** | 12 or 16 pixels | 12 or 16 pixels | 1× → 2× → 4× |
| **Y** | Night mode. In MD files, styled or raw text | Night mode | Inverted colors |
| Touch | Tap the left or right side, or swipe | The same | Drag to pan, tap to turn |
| **B** | Back to the list | Back to the list | Back to the list |

- **Text** can be UTF-8, UTF-16 with a BOM, CP949 and EUC-KR for Korean, or Shift-JIS and EUC-JP for Japanese, up to 2 MiB. Letters missing in the font and emoji may not show.
- **Markdown** (`.md`, `.markdown`, `.mdown`) shows headings, quotes, lists, code and tables in shape. Links do not open and pictures from the web are not loaded.
- **Also opened as text:** `txt text log nfo csv tsv srt vtt ass lrc ini json xml yaml yml toml rst`. CSV and TSV are lined up as tables.
- **A PDF** shows the text it contains, and scanned pages appear as pictures. Broken files are searched from the start and repaired where possible. The text is laid out again, so tables, columns and line breaks can look different, and a page that mixes text and pictures may show only the text. Limits are 4,096 pages and 192 KiB for one text or font mapping stream. A PDF that asks for a password does not open.
- **To see the real page** with its tables and figures, convert the PDF to `.dspg` on the PC. With `book.pdf` and `book.dspg` in one folder, choosing the PDF opens the pages.

## Video

The picture is on the upper screen. Below it are the name, formats, size, frame rate, time and buttons.

| Button | Result |
|---|---|
| **A** | Pause and play. Plays a finished video again |
| **← / →**, or **L / R** without subtitles | Ten seconds back or on |
| **L / R** with subtitles | Subtitles half a second earlier or later |
| **START** with subtitles | Turns them off and on, or changes the language |
| Bar on the lower screen | Jumps to that time |
| **X** | Starts over |
| **↑ / ↓**, **Y** | Volume and mute, shared with the music |
| Closing the lid | Pauses picture and sound. Press A to go on |
| **B** | Closes the video |

### Subtitles

Put an SMI, SRT, ASS, SSA or VTT file with the same name next to the video. For `trip.avi` the player finds `trip.srt` as well as `trip.en.srt`. It recognizes UTF-8, UTF-16 and CP949. If an SMI file holds two languages, change them with START or the middle button. When the words are early or late, move them with L and R by up to 60 seconds. Fonts and positions in ASS files are ignored.

### Animated memos

Old `.ppm` memos drawn on a DSi and copied to the card play with their sound when you press A. A file can be up to 1 MiB. They cannot be edited. To draw a new one, use the flipbook in the [drawer](Drawer.md#drawer).

### If a video does not open

![Force play and Video only in the X menu](images/en/force.png)

1. Try it with **A** first. If it fails, stay on the file in the list and press **X**.
2. **Force play** tries the same file with wider limits. If the sound is the problem, it plays without it and shows **Force play · No audio**.
3. **Video only** never reads the sound. Use it for a sound format the player does not know, or when the picture is slow.
4. If that fails too, use the [converter](#converting-on-the-pc). Renaming a file does not change how it is compressed.

**DivX and Xvid** open with A up to 352×288. Only larger files need Force play. They can be up to 1,024 pixels on a side, but at that size most frames are skipped.

### What plays without converting

The container alone does not decide it. Codec, profile, size and sound matter too. A file has to be smaller than 2 GiB. H.264, MPEG-1/2, MPEG-4, VP8 and Y4M need even dimensions, up to 352 pixels on the long side and 288 on the short one. Force play tries up to 640 pixels on a side and 307,200 pixels in all, so 640×480 fits and 640×640 does not. The picture is scaled to the upper screen in its own proportions.

| Extensions | Video | Sound and conditions |
|---|---|---|
| avi divx xvid | MPEG-4 Part 2 (Xvid, DivX 4 and later), DivX 3, H.263, MJPEG, uncompressed BGR24/32 or RGB555 | 16-bit PCM, MP3 or MP2 |
| mp4 m4v mov 3gp 3g2 f4v | H.264 Baseline (`avc1`), MPEG-4 Part 2 (`mp4v`), H.263, compatible JPEG | AAC-LC, MP3, 16-bit PCM in MOV. AMR from old phones is silent. Fragmented MP4 needs converting |
| mkv webm | VP8, and in MKV also H.264 Baseline, MPEG-4 Part 2 and MJPEG | Opus and Vorbis, and in MKV also AAC-LC, MP3 and MP2 |
| ivf | VP8 | Silent |
| flv | H.264 Baseline | AAC-LC, MP3. Convert Sorenson Spark and VP6 |
| mpg mpeg vob | MPEG-1 or compatible MPEG-2 program streams | MP2 or silent. DVD size, interlacing and AC-3 are limited |
| m1v m2v | MPEG-1 and compatible MPEG-2 | Silent |
| ts mts m2ts | Compatible H.264 or MPEG-1/2 | AAC-LC, MP3, MP2 or silent |
| h264 264 avc | H.264 Annex B | Silent. Played at 25 fps when the file has no timing |
| y4m | Uncompressed 8-bit 4:2:0 | Silent. Needs a fast card |
| dpg | MPEG-1 in MoonShell DPG 0–4 | MP2 or silent |

- **H.264** has to be Baseline with CAVLC, progressive, with up to 4 reference frames. **MPEG-4 Part 2** covers Simple and Advanced Simple with B-frames, quarter-pixel motion, global motion and interlacing. MS-MPEG4 1 and 2 and 3ivx 1 do not open. **MPEG-2** covers part of Simple and Main, progressive 4:2:0. MJPEG and uncompressed AVI are reduced from up to 1024×768.
- **Sound** can be mono or stereo. Opus packets can be up to 20 ms, and Vorbis runs from 8 to 48 kHz.
- Video from today's phones, H.264 Main and High, HEVC, VP9, AV1 and WMV usually need converting.
- **Variable frame rates** work in MP4, MKV, WebM and FLV. The fps on the screen is the rate of the file, not what you actually see.
- **Long videos** take longer to open. MP4, MKV, WebM and FLV can hold up to 200,000 packets of picture and sound. MPEG, TS and raw H.264 files are limited to 128 MiB. Split anything larger on the PC.

### Original or converted?

Try old Xvid and DivX files first. In an emulated DSi, 256×192 showed every frame at 25 fps, and 320×240 at 24 fps skipped some in busy scenes. For H.264 start with 256×192 or less at 12 to 15 fps. **If only the sound is missing, use preset 8. If motion matters most, use preset 3.**

Preset 3 at 12 fps, and presets 2 and 7 at 15 fps, came close to their target in the emulator. Preset 4 showed about 21 of 24 frames a second and preset 5 about 12 to 14 of 18. None of this was measured on a real console. [Build and test](../../BUILD.md) has the details.

## Converting on the PC

![Files waiting to be converted](images/en/pc-convert.png)

1. The converter is optional and has to be set up once. Install Python 3.12 for Windows x64 and run `PC/Install-Converter.cmd` while online. Everything else in the app works without it.
2. Open `PC/DSi-Music.exe` and go to **Convert (F4)**. Drop files on the page or click **Add files**.
3. For video choose one of the eight presets. **Balanced** is a good start. Photos, documents and comics ignore the preset. Moving GIF and APNG files become video. Click **Convert**.
4. Files are saved in `Music/DSi Media/` in your user folder unless you change it. Copy them to the card, or press **Queue results** and send them from **Send (F2)**. Nothing is overwritten, and **Results** lists what failed.
5. Long videos are cut into parts of about 20 minutes named `- 001`, `- 002` and so on.

| No. | Preset · command line name | Size / fps | Picture and sound |
|---|---|---|---|
| 1 | **Balanced** · `balanced` | 256×192 / 15 | MJPEG + PCM |
| 2 | **Compact** · `compact` | 208×156 / 15 | MJPEG + MP3 at 192 kbps |
| 3 | **Light** · `light` | 192×144 / 12 | MJPEG + PCM |
| 4 | **Smooth** · `smooth` | 192×144 / 24 | MJPEG + PCM |
| 5 | **Detail** · `detail` | 256×192 / 18 | MJPEG + PCM |
| 6 | **H.264** · `pocket` | 256×192 / 15 | H.264 Baseline + AAC-LC at 160 kbps in MP4 |
| 7 | **MP4** · `mp4` | 224×168 / 15 | H.264 Baseline + AAC-LC at 160 kbps |
| 8 | **Keep video** · `keep` | As the original | Copies the picture, sound becomes AAC-LC at 160 kbps in MKV |

- **The picture is fine and the sound is not:** 8. It copies compatible H.264 Baseline, VP8 or MJPEG without losing quality. It cannot copy Xvid or DivX.
- **The picture stutters:** 3. **A long film:** 6. **Space on the card matters most:** 7. One minute took 17.6 MB with Balanced and 1.9 MB with MP4 in a test.
- The proportions are kept, so a wide film becomes lower. The first video and the first usable sound track are used. Subtitles inside the file, chapters and other tracks are left out.

**Video the converter accepts:** `mp4 m4v mkv mov webm avi mpg mpeg m2v m2ts mts ts mxf flv wmv asf vob 3gp 3g2 ogv ogg rm rmvb f4v dv divx xvid h264 264 avc h265 hevc av1 ivf y4m m1v gif apng dpg`

Whether a file works depends on what is inside and on [FFmpeg](https://ffmpeg.org/ffmpeg-formats.html). Video with DRM does not work. PDF pages, photos and comics become `.dspg` files you can zoom, at up to 1,024×1,536 pixels a page. A photo can have up to 100 million pixels. CBR, RAR, CB7 and 7Z rely on the `tar.exe` that comes with Windows. Encrypted and split archives do not work.

DOCX, ODT, FODT, HWPX, HML, EPUB, KEPUB, HTML, XHTML, FB2, FBZ, RTF and TCR become Markdown with headings and paragraphs, split into parts of about 1.5 MiB. With a `.md` of the same name next to it, the player opens that when the original fails. MOBI and AZW are not accepted here.

### Command line

Run these in PowerShell in the folder that holds `PC`. `--minutes` sets the length of the parts from 1 to 20. Without `-o` the files go to `DSi Media` beside each original. The exit code is 0 when everything worked, 1 when something failed or already existed, and 2 for a wrong option.

```powershell
& .\PC\DSi-Music.exe --convert --preset keep "D:\Video\lecture.mp4" | Out-Host
& .\PC\DSi-Music.exe --convert --preset mp4 --minutes 10 -o .\converted "D:\Video\summer.mkv" | Out-Host
& .\PC\DSi-Music.exe --convert --no-pause "D:\Books\manual.pdf" "D:\Books\travel.epub" "D:\Photo\sea.heic" "D:\Books\comic.cb7" | Out-Host
```

[Video and picture converter](../../scripts/prepare_media.py) · [Text extraction](../../scripts/prepare_documents.py) · [Build and test](../../BUILD.md)
