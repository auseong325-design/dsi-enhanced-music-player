# 음악 형식 · Music formats

[한국어](#한국어) · [English](#english)

## 한국어

DSi판(`dsi_music.nds`)과 DS판(`ds_music.nds`)이 재생하는 음악 형식입니다. 파일을 폴더에 넣고 A로 엽니다. 변환은 필요 없습니다. 아래 수치는 PC의 자동 시험과 melonDS에서 확인한 값이고, 실제 기기에서는 카드와 드라이버 속도에 따라 달라질 수 있습니다. Windows 앱의 PC 음악 탭은 MP3와 FLAC만 재생합니다.

### 한눈에 보기

| 종류 | 확장자 | DSi | DS |
|---|---|:---:|:---:|
| MPEG 음성 | mp3 mp2 mp1 mpa m2a m1a | ○ | ○ |
| AAC | m4a m4b aac adts | ○ | ○ |
| Ogg | ogg oga opus | ○ | ○ |
| Windows Media | wma asf | ○ | ○ |
| 무손실 | flac alac tta wv ape mac | ○ | ○ |
| PCM·ADPCM | wav wave w64 aif aiff aifc au snd caf voc | ○ | ○ |
| MIDI·레코포저 | mid midi rmi kar rcp r36 g36 g18 | ○ | ○ |
| 트래커 | mod xm s3m it mtm 669 med mmd mmd0–mmd3 stm amf gdm ult uni asy imf okt stx far ptm dbm nst wow psm mdl umx rtm liq sfx dsm | ○ | ○ |
| | mt2 | ○ | — |
| 게임기·컴퓨터 음원 | nsf nsfe gbs spc hes ay sap kss sid psid rsid vgm vgz gym | ○ | ○ |
| 닌텐도·콘솔 스트림 | brstm bcstm bfstm brwav bcwav bfwav bwav dsp strm swav adx vag ast | ○ | ○ |
| DS·GBA 시퀀스 | sdat sseq ncsf minincsf 2sf mini2sf gsf minigsf | ○ | ○ |
| PlayStation 시퀀스 | psf minipsf | ○ | — |

확장자가 틀려도 파일 앞부분으로 알아볼 수 있는 형식은 맞는 디코더로 엽니다. DSi판은 M3U·M3U8·CUE 외에 WPL·ASX·PLS 재생 목록도 엽니다.

### 형식별 범위

| 형식 | 되는 것 | 안 되는 것 |
|---|---|---|
| AAC | AAC-LC, HE-AAC(SBR), HE-AAC v2(PS), MP4와 ADTS | Main·LTP, ADIF, LOAS, DRM이 걸린 파일 |
| Opus | SILK·CELT·혼합, 모노·스테레오, Ogg와 MP4 | DS판의 MP4 속 Opus |
| WMA | WMA 1·2, Pro(다채널은 스테레오로 섞음), Lossless | WMA Voice, WMA 10 Pro 저비트레이트, DRM |
| FLAC | 다채널을 스테레오로 섞음. 탐색 표가 없어도 바로 탐색 | |
| APE | 1000–3000, 48 kHz 이하의 4000. DS판은 44.1 kHz 16비트에서 1000–3000, 24비트에서 1000–2000 | 음악에 쓰는 속도의 5000(Insane), 버전 3.93보다 오래된 파일 |
| WavPack | 무손실, 하이브리드, 부동소수점 | DSD |
| MIDI | SMF 0·1·2, RIFF MIDI, 레코포저 RCP·R36·G36·G18 | .CM6·.GSD 음색 파일 |
| 게임기 음원 | NSF 확장 음원 VRC6·VRC7·FDS·MMC5·N163·5B. KSS는 SCC·MSX-MUSIC·MSX-AUDIO. VGM은 YM2612·YM2151·YM2203·YM2608·YM2610·OPL·OPLL 등 | 3 MB(DS판은 1.2 MB)보다 큰 파일, SAP R·S형. YM2608 리듬은 원본 ROM이 없어 자체 합성음으로 대신함 |
| SID | PSID·RSID, 칩 1–3개(스테레오로 섞음), 6581·8580, 목소리나 북을 음량으로 내는 곡 | BASIC으로 된 RSID, Sidplayer 데이터. 6581 필터의 왜곡은 흉내 내지 않음 |
| SDAT·2SF·NCSF | DS 음원 드라이버를 흉내 낸 자체 합성기로 재생 | 자체 드라이버를 쓰는 게임 |
| GSF | GBA의 게임 코드를 번역해서 실행 | DSi판은 게임 데이터 약 6 MB, DS판은 1 MB까지 |
| PSF | PlayStation 1 | PSF2 |

### 한 파일에 여러 곡이 있을 때

NSF, NSFe, GBS, HES, AY, SAP, KSS, SID, SDAT, NCSF는 파일 하나에 여러 곡을 담습니다. 이런 파일을 열면 담긴 곡이 순서대로 재생 목록이 됩니다. L·R로 곡을 넘기고, 즐겨찾기와 이어 듣기도 곡마다 기억합니다. 재생 목록 파일에는 `game.nsf*3`처럼 적으면 셋째 곡을 가리킵니다.

HES와 일부 KSS 파일에는 곡 수가 적혀 있지 않아 256번까지 목록에 나옵니다. 소리가 없는 번호는 0.5초 만에 지나갑니다. 파일 옆에 같은 이름의 `.m3u`(`game.hes::HES,1,제목,1:30,,5` 형식)가 있으면 그 목록의 곡만 제목과 길이대로 재생합니다.

### 길이와 반복

- 반복 구간이 있는 곡은 구간을 두 번 재생한 뒤 8초 동안 작아지며 끝납니다.
- 길이 정보도 반복 구간도 없는 곡은 2분 30초로 봅니다.
- 태그에 길이와 페이드가 적힌 파일은 그 값을 따릅니다.
- 트래커와 MIDI도 앞뒤로 탐색할 수 있습니다.

### MIDI 음색 바꾸기

작은 음색 묶음이 내장되어 있어 MIDI 파일만 넣어도 소리가 납니다. SoundFont 2 파일로 바꾸려면 둘 중 하나를 쓰세요.

- 한 곡만: `노래.mid` 옆에 `노래.sf2`
- 카드 전체: `/_dsimusic/soundfont.sf2` (DS판도 같은 위치)

곡이 쓰는 음색만 읽습니다. 한 곡에 쓰는 양은 DSi에서 6 MB, DS에서 1 MB까지입니다. 압축된 SF3 파일은 읽지 못합니다.

### DS판의 디코더 파일

DS는 메모리가 4 MB라서 디코더를 필요할 때만 읽습니다. 디코더는 `ds_music.nds` 안에 들어 있습니다. 런처가 ROM 위치를 알려 주지 않으면 ‘카드에 _dsmusic/codecs를 넣으세요’라는 안내가 나옵니다. 이때 ZIP의 `_dsmusic/codecs` 폴더를 카드 최상위의 같은 위치에 복사하세요. ROM을 새로 바꾸면 이 폴더도 함께 바꿔야 합니다. MP3, FLAC, WAV는 이 파일 없이 재생됩니다.

### 무거운 파일

아래는 에뮬레이터에서 잰 디코딩 부하입니다. 100%를 넘으면 소리가 끊깁니다. 음질 변환에 10–17%가 더 듭니다.

| DS (67 MHz) | 부하 |
|---|---|
| MP2 | 22% |
| Vorbis, AAC-LC, ALAC, TTA, WMA | 24–36% |
| 트래커 | 11–55% |
| MIDI | 약 25% |
| WavPack | 44% |
| HE-AAC v2 | 63–71% |
| Opus 64–160 kbps | 65–74% |
| WMA Pro 5.1, WMA Lossless | 70–72% |
| APE 1000 / 2000 / 3000 | 34–44% / 65–68% / 74% |
| GSF | 25–45% |
| GBS, SAP, AY / NSF | 4–17% / 15–33% |
| SPC | 30–64% |
| SID: 보통 / 목소리·북이 든 곡 | 14–44% / 45–84% |
| KSS, HES | 56–73% |
| VGM·GYM: PSG / FM | 4–5% / 34–72% |

| DSi (134 MHz) | 부하 |
|---|---|
| TTA, ALAC | 18–21% |
| WavPack | 11–29% |
| APE 1000 / 2000 / 3000 / 4000 | 20% / 32% / 40% / 87% |
| GSF | 7–41% |
| PSF | 45–64% |
| GBS, SAP, AY / NSF | 3–12% / 6–18% |
| SPC | 13–33% |
| SID: 보통 / 목소리·북이 든 곡 | 14–26% / 38–52% |
| KSS, HES | 26–46% |
| VGM·GYM: PSG / FM | 2–3% / 25–44% |

DSi에서 24비트 96 kHz WavPack `-hh`와 하이브리드, 24비트 96 kHz APE 2000·3000은 60%를 넘습니다. 재생 중 화면을 많이 쓰면 끊길 수 있습니다.

VGM은 쓰는 음원 칩과 동시에 울리는 음의 수에 따라 부하가 달라집니다. OPL3 두 개를 쓰는 곡은 모든 음이 울리면 DSi에서도 끊기고, OPL3 하나와 YM2608·YM2151 곡은 DS판에서 여유가 적습니다.

음원 칩, GSF, PSF 곡은 프로그램을 실행해서 소리를 만들기 때문에 뒤로 멀리 건너뛰면 시간이 걸립니다. DSi에서 1분 지점까지 대부분 3초 안쪽이고, SPC는 1–9초, 목소리가 든 SID는 9–11초, HES는 12–19초입니다. DS에서 2분 15초 지점까지는 대부분 2–12초, SPC는 5–33초, HES는 40초 이상입니다. 기다리는 동안 버튼을 누르면 그 자리에서 멈춥니다.

## English

These are the music formats that the DSi player (`dsi_music.nds`) and the DS player (`ds_music.nds`) open. Copy a file to a folder and press A. No conversion is needed. The numbers come from automated tests on a PC and in melonDS. A real console also depends on the speed of the card and its driver. The PC Music tab of the Windows app plays MP3 and FLAC only.

### Overview

| Kind | Extensions | DSi | DS |
|---|---|:---:|:---:|
| MPEG audio | mp3 mp2 mp1 mpa m2a m1a | Yes | Yes |
| AAC | m4a m4b aac adts | Yes | Yes |
| Ogg | ogg oga opus | Yes | Yes |
| Windows Media | wma asf | Yes | Yes |
| Lossless | flac alac tta wv ape mac | Yes | Yes |
| PCM and ADPCM | wav wave w64 aif aiff aifc au snd caf voc | Yes | Yes |
| MIDI and Recomposer | mid midi rmi kar rcp r36 g36 g18 | Yes | Yes |
| Trackers | mod xm s3m it mtm 669 med mmd mmd0–mmd3 stm amf gdm ult uni asy imf okt stx far ptm dbm nst wow psm mdl umx rtm liq sfx dsm | Yes | Yes |
| | mt2 | Yes | No |
| Sound chips | nsf nsfe gbs spc hes ay sap kss sid psid rsid vgm vgz gym | Yes | Yes |
| Nintendo and console streams | brstm bcstm bfstm brwav bcwav bfwav bwav dsp strm swav adx vag ast | Yes | Yes |
| DS and GBA sequences | sdat sseq ncsf minincsf 2sf mini2sf gsf minigsf | Yes | Yes |
| PlayStation sequences | psf minipsf | Yes | No |

A file with the wrong extension still opens if its first bytes identify the format. Besides M3U, M3U8 and CUE, the DSi player also opens WPL, ASX and PLS playlists.

### What each format covers

| Format | Supported | Not supported |
|---|---|---|
| AAC | AAC-LC, HE-AAC (SBR), HE-AAC v2 (PS), in MP4 and ADTS | Main, LTP, ADIF, LOAS, protected files |
| Opus | SILK, CELT and hybrid, mono and stereo, in Ogg and MP4 | Opus in MP4 on the DS |
| WMA | WMA 1 and 2, Pro (surround is mixed to stereo), Lossless | WMA Voice, low bit rates of WMA 10 Pro, DRM |
| FLAC | Surround is mixed to stereo. Seeks at once without a seek table | |
| APE | 1000 to 3000, and 4000 up to 48 kHz. The DS takes 1000 to 3000 at 44.1 kHz and 16 bits, 1000 to 2000 at 24 bits | 5000 (Insane) at the usual sample rates, files from before version 3.93 |
| WavPack | Lossless, hybrid and floating point | DSD |
| MIDI | SMF 0, 1 and 2, RIFF MIDI, Recomposer RCP, R36, G36 and G18 | .CM6 and .GSD patch files |
| Sound chips | NSF with VRC6, VRC7, FDS, MMC5, N163 and 5B. KSS with SCC, MSX-MUSIC and MSX-AUDIO. VGM with YM2612, YM2151, YM2203, YM2608, YM2610, OPL, OPLL and others | Files over 3 MB (1.2 MB on the DS), SAP types R and S. The rhythm samples of the YM2608 are copyrighted, so synthesized drums replace them |
| SID | PSID and RSID with one to three chips (mixed to stereo), 6581 and 8580, samples played through the volume | RSID in BASIC, Sidplayer data. The distortion of the 6581 filter is not modelled |
| SDAT, 2SF, NCSF | Played by our own replica of the DS sound driver | Games with a driver of their own |
| GSF | Translates and runs the code of the GBA game | More than about 6 MB of game data on the DSi, 1 MB on the DS |
| PSF | PlayStation 1 | PSF2 |

### Files with several songs

NSF, NSFe, GBS, HES, AY, SAP, KSS, SID, SDAT and NCSF files can hold many songs. Opening one makes a playlist of its songs. L and R change the song. Favorites and resume remember the single song. In a playlist file, `game.nsf*3` means the third song.

HES files and some KSS files do not say how many songs they hold, so the list shows 256 numbers. A number without sound is over after half a second. An `.m3u` file with the same name beside it, with lines like `game.hes::HES,1,Title,1:30,,5`, limits the list to its songs and gives their titles and lengths.

### Length and loops

- A song with a loop plays the loop twice, then fades out over 8 seconds.
- A song with neither a length nor a loop lasts 2 minutes 30 seconds.
- A length and fade in the tags of a file are used as they are.
- You can seek in tracker and MIDI songs too.

### Another sound bank for MIDI

A small sound bank is built in. To use a SoundFont 2 file instead, choose one of these:

- For one song: `song.sf2` next to `song.mid`
- For the whole card: `/_dsimusic/soundfont.sf2`, also for the DS player

Only the sounds that a song needs are loaded, up to 6 MB on the DSi and 1 MB on the DS. Compressed SF3 files do not work.

### Decoder files of the DS player

The DS has 4 MB of memory, so the player loads a decoder only while a song needs it. The decoders are inside `ds_music.nds`. If your launcher does not tell the program where its ROM is, you will see `Copy _dsmusic/codecs to the card`. In that case, copy the `_dsmusic/codecs` folder from the ZIP to the root of the card. Replace that folder whenever you replace the ROM. MP3, FLAC and WAV play without it.

### Demanding files

This is the load of decoding, measured in an emulator. Above 100% the sound breaks up. Resampling adds 10 to 17%.

| DS (67 MHz) | Load |
|---|---|
| MP2 | 22% |
| Vorbis, AAC-LC, ALAC, TTA, WMA | 24–36% |
| Trackers | 11–55% |
| MIDI | about 25% |
| WavPack | 44% |
| HE-AAC v2 | 63–71% |
| Opus, 64 to 160 kbps | 65–74% |
| WMA Pro 5.1, WMA Lossless | 70–72% |
| APE 1000 / 2000 / 3000 | 34–44% / 65–68% / 74% |
| GSF | 25–45% |
| GBS, SAP, AY / NSF | 4–17% / 15–33% |
| SPC | 30–64% |
| SID: most / with samples | 14–44% / 45–84% |
| KSS, HES | 56–73% |
| VGM and GYM: PSG / FM | 4–5% / 34–72% |

| DSi (134 MHz) | Load |
|---|---|
| TTA, ALAC | 18–21% |
| WavPack | 11–29% |
| APE 1000 / 2000 / 3000 / 4000 | 20% / 32% / 40% / 87% |
| GSF | 7–41% |
| PSF | 45–64% |
| GBS, SAP, AY / NSF | 3–12% / 6–18% |
| SPC | 13–33% |
| SID: most / with samples | 14–26% / 38–52% |
| KSS, HES | 26–46% |
| VGM and GYM: PSG / FM | 2–3% / 25–44% |

On the DSi, 24-bit 96 kHz WavPack files made with `-hh` or in hybrid mode and 24-bit 96 kHz APE files at 2000 or 3000 take more than 60%. They may skip while the screen is busy.

The load of a VGM file depends on its sound chips and on how many notes play at once. Files for two OPL3 chips break up even on the DSi when all voices play. Files for one OPL3, the YM2608 or the YM2151 leave little room on the DS.

Sound chip, GSF and PSF files run a program to make their sound, so a long jump takes time. On the DSi, most reach the one-minute mark within 3 seconds, SPC files in 1 to 9, SID files with samples in 9 to 11 and HES files in 12 to 19. On the DS, a jump to 2:15 takes 2 to 12 seconds for most files, 5 to 33 for SPC and 40 or more for HES. Press a button while you wait to stop where it is.
