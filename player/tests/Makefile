# Host-side tests (x86-64 gcc in WSL). Run: make -C player/tests
CC ?= gcc
CFLAGS := -O2 -g -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
          -fwrapv -fno-strict-aliasing -I../engine -I../codecs/helix -I../codecs/drflac -I../codecs/tjpgd -I../common
BUILD := build
QUEUE := ../rust/queue/target/release/libmusic_queue.a

ENGINE := ../engine/resampler.c ../engine/src_design.twl.c ../engine/src_tables.c
HELIX := $(wildcard ../codecs/helix/*.c) ../codecs/helix_host/polyphase.c
DECODE := ../engine/dec_flac.c ../engine/dec_mp3.c ../engine/decoder.c ../engine/formats.twl.c ../engine/halve.twl.c ../engine/drflac_impl.c ../engine/cp949_table.c ../engine/art.c ../codecs/tjpgd/tjpgd.c

.PHONY: all clean run
all: $(BUILD)/test_analyzer $(BUILD)/test_resampler $(BUILD)/decode_file $(BUILD)/test_dsp $(BUILD)/test_spu $(BUILD)/test_eq $(BUILD)/test_eq_peak $(BUILD)/test_tone $(BUILD)/test_typing

$(BUILD):
	mkdir -p $@

# Route fortified glibc read calls through the test wrapper. The binary
# still uses ASan and UBSan, and the production build is unaffected.
# The open and stat wrappers model a libc that ignores O_EXCL, as libnds does.
$(BUILD)/test_stream: Makefile test_stream.c ../arm9/source/storage.c ../arm9/source/storage.h | $(BUILD)
	$(CC) $(CFLAGS) -I../arm9/source -fsanitize=address,undefined -fno-sanitize-recover=all -U_FORTIFY_SOURCE -Wl,--wrap=write,--wrap=read,--wrap=open,--wrap=stat -o $@ $(filter %.c,$^)

.PHONY: stream
stream: $(BUILD)/test_stream
	mkdir -p $(BUILD)/stream
	cd $(BUILD)/stream && ../test_stream

$(BUILD)/test_analyzer: test_analyzer.c ../engine/analyzer.c ../engine/quarter_sine.inc | $(BUILD)
	$(CC) $(CFLAGS) -fsanitize=undefined -fno-sanitize-recover -o $@ test_analyzer.c ../engine/analyzer.c -lm

$(BUILD)/test_resampler: test_resampler.c $(ENGINE) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ $^ -lm

$(BUILD)/test_eq: test_eq.c $(ENGINE) ../engine/eq.c ../engine/eq_tables.c | $(BUILD)
	$(CC) $(CFLAGS) -o $@ $^ -lm

$(BUILD)/test_tone: test_tone.c ../engine/tone.c ../engine/tone.h | $(BUILD)
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ test_tone.c ../engine/tone.c -lm

$(BUILD)/test_eq_peak: test_eq_peak.c ../engine/eq.c ../engine/eq_tables.c | $(BUILD)
	$(CC) $(CFLAGS) -o $@ $^ -lm

$(BUILD)/decode_file: decode_file.c $(ENGINE) $(DECODE) $(HELIX) $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) -DMUSIC_USB -o $@ $^ -lm

$(BUILD)/test_dsp: test_dsp.c ../teak/source/main.c teak_mock.h | $(BUILD)
	$(CC) $(CFLAGS) -I. -o $@ test_dsp.c

# Stylus keyboard editing, Hangul composition and the live search fold.
$(BUILD)/test_typing: test_typing.c ../arm9/source/typing.c ../arm9/source/typing.h ../arm9/source/keycaps.h $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) -I../arm9/source -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -o $@ $(filter %.c %.a,$^)

.PHONY: typing
typing: $(BUILD)/test_typing
	$(BUILD)/test_typing

# The SPU backend of arm9/source/audio_out.c against a simulated SPU.
$(BUILD)/test_spu: test_spu.c ../arm9/source/audio_out.c ../common/spu_ipc.h ../common/watch.h nds_mock/nds.h | $(BUILD)
	$(CC) $(CFLAGS) -Wno-format -Wno-unused-function -Inds_mock -I../arm9/source -o $@ test_spu.c

run: all
	python3 test_reason.py
	$(BUILD)/test_typing
	$(BUILD)/test_dsp
	$(BUILD)/test_analyzer
	$(BUILD)/test_spu
	$(BUILD)/test_resampler
	$(BUILD)/test_eq
	$(BUILD)/test_eq_peak
	$(BUILD)/test_tone
	./test_decoders.sh

clean:
	rm -rf $(BUILD)

# Run after test_decoders.sh has generated the source media.
APP := ../arm9/source
$(QUEUE): ../rust/queue/Cargo.toml ../rust/queue/Cargo.lock $(wildcard ../rust/queue/src/*.rs)
	cd ../rust/queue && cargo +nightly-2026-12-04 build --release --locked
CORE := $(APP)/catalog.c $(APP)/library.c $(APP)/typing.c $(APP)/collection.c $(APP)/player.c $(APP)/browser.c $(APP)/music_queue.c $(APP)/playlist.c $(APP)/session.c $(APP)/config.c $(APP)/storage.c $(APP)/lyrics.c \
                      $(ENGINE) ../engine/eq.c ../engine/eq_tables.c ../engine/tone.c $(DECODE) $(HELIX) $(QUEUE)
CORE_HEADERS := $(wildcard $(APP)/*.h ../engine/*.h nds_mock/*.h *.h)
$(BUILD)/test_player: $(CORE_HEADERS) test_player.c test_catalog.c $(CORE) | $(BUILD)
	$(CC) $(CFLAGS) -DMUSIC_TEST_FAT_CACHE -Inds_mock -I$(APP) -DTEST_FAST_SBI -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -ffunction-sections -Wl,--gc-sections,--wrap=malloc,--wrap=realloc,--wrap=calloc,--wrap=opendir,--wrap=readdir,--wrap=fopen -o $@ $(filter %.c %.S %.a %.o,$^) -lm

$(BUILD)/test_long: $(CORE_HEADERS) test_long.c $(CORE) | $(BUILD)
	$(CC) $(CFLAGS) -U_FORTIFY_SOURCE -Inds_mock -I$(APP) -DTEST_FAST_SBI -fsanitize=address,undefined -fno-sanitize-recover=all -ffunction-sections -Wl,--gc-sections,--wrap=read,--wrap=malloc,--wrap=realloc,--wrap=calloc -o $@ $(filter %.c %.S %.a %.o,$^) -lm

$(BUILD)/long/cbr.mp3 $(BUILD)/long/vbr.mp3 &: $(BUILD)/media/src_44100.wav
	mkdir -p $(BUILD)/long
	ffmpeg -loglevel error -y -stream_loop 14 -i $< -t 180 -c:a libmp3lame -b:a 320k $(BUILD)/long/cbr.mp3 -t 180 -c:a libmp3lame -q:a 0 $(BUILD)/long/vbr.mp3

.PHONY: long
long: $(BUILD)/test_long $(BUILD)/long/cbr.mp3 $(BUILD)/long/vbr.mp3
	$(BUILD)/test_long

.PHONY: integration
integration: $(BUILD)/test_player
	mkdir -p $(BUILD)/album/small $(BUILD)/empty
	printf broken > $(BUILD)/bad.mp3
	cp $(BUILD)/media/f16_44k.flac $(BUILD)/album/1.flac
	cp $(BUILD)/media/m320_44k.mp3 $(BUILD)/album/2.mp3
	ffmpeg -loglevel error -y -i $(BUILD)/album/1.flac -t 0.01 $(BUILD)/album/small/tiny.flac
	mkdir -p $(BUILD)/sd:/_dsimusic $(BUILD)/fat:/Music/가나다
	cp $(BUILD)/media/rg-f16_44k.flac $(BUILD)/fat:/Music/가나다/한글.flac
	cp $(BUILD)/media/rg-m128_44k.mp3 $(BUILD)/fat:/Music/2.mp3
	cp $(BUILD)/bad.mp3 $(BUILD)/fat:/Music/bad.mp3
	cp $(BUILD)/album/1.flac $(BUILD)/sd:/a.flac
	cp $(BUILD)/album/2.mp3 $(BUILD)/sd:/b.mp3
	$(BUILD)/test_player

# Numbered songs of one file in the queue and in a saved session.
SONGS := $(wildcard ../formats.twl/common/*.c ../formats.twl/stream/*.c ../formats.twl/sdat/*.c ../formats.twl/pcm/*.c)
$(BUILD)/test_songs: $(CORE_HEADERS) test_songs.c $(CORE) $(SONGS) | $(BUILD)
	$(CC) $(CFLAGS) -DMUSIC_FORMATS_ALL -Inds_mock -I$(APP) -I../formats.twl/common -I../formats.twl/stream -DTEST_FAST_SBI -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -ffunction-sections -Wl,--gc-sections,--wrap=malloc,--wrap=realloc,--wrap=calloc -o $@ $(filter %.c %.S %.a %.o,$^) -lm

.PHONY: songs
songs: $(BUILD)/test_songs
	mkdir -p $(BUILD)/songs/sd:/_dsimusic
	python3 make_songs.py $(BUILD)/songs/sd:/songs $(BUILD)/media
	cd $(BUILD)/songs && ../test_songs

AAC := $(wildcard ../codecs/helix_aac/*.c)
AVC := $(wildcard ../codecs/h264bsd/*.c)
MPEG := $(wildcard ../codecs/kjmp2/*.c ../codecs/plmpeg/*.c)
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -ffunction-sections
$(BUILD)/picture.o: $(APP)/picture.c $(APP)/picture.h $(APP)/view_stream.h ../codecs/wuffs/wuffs-v0.4.inc Makefile | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -Os -c $< -o $@

$(BUILD)/test_pictures: test_pictures.c $(BUILD)/picture.o $(APP)/raster.c $(APP)/view_stream.c ../codecs/tjpgd/tjpgd.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I$(APP) -Wl,--gc-sections -o $@ $^ -lm

BOOK := $(BUILD)/picture.o $(APP)/raster.c $(APP)/gallery.c $(APP)/ebook.c $(APP)/archive.c
$(BUILD)/test_books: test_books.c $(BOOK) $(APP)/view_stream.c ../engine/cp949_table.c ../codecs/tjpgd/tjpgd.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I$(APP) -Wl,--gc-sections -o $@ $^ -lm

.PHONY: reading
reading: $(BUILD)/test_books $(BUILD)/test_pictures
	set -e; d=$$(mktemp -d -p $(BUILD)); trap 'rm -rf -- "$$d"' EXIT; \
	python3 make_books.py "$$d/books" >/dev/null; \
	python3 make_pictures.py "$$d/photos" >/dev/null; \
	$(BUILD)/test_books "$$d"/books/*; $(BUILD)/test_pictures "$$d"/photos/*; \
	echo "Photo and e-book fixtures PASS"

$(BUILD)/test_docs: test_docs.c $(APP)/reader.c $(APP)/reader.h $(APP)/ebook.h $(BOOK) $(APP)/view_stream.c $(APP)/utext.c ../engine/cp949_table.c ../formats.twl/common/sjis.c ../codecs/tjpgd/tjpgd.c fixture_fonts.S $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -Inds_mock -I$(APP) -DMUSIC_UI_TEST -Wl,--gc-sections -o $@ $(filter-out $(APP)/reader.% %.h,$^) -lm

# PDF, Hangul, office, table and text files, whole and then damaged.
.PHONY: docs
docs: $(BUILD)/test_docs
	mkdir -p $(BUILD)/docs
	python3 make_docs.py $(BUILD)/docs >/dev/null
	find $(BUILD)/docs -type f ! -name '*.want' | sort | xargs -P4 -n40 $(BUILD)/test_docs
	find $(BUILD)/docs -maxdepth 1 -type f ! -name '*.want' | sort | xargs -P4 -n1 $(BUILD)/test_docs fuzz 1 300
	@echo "Documents PASS"

$(BUILD)/test_subtitle: test_subtitle.c $(APP)/subtitle.twl.c $(APP)/subtitle.h $(APP)/view_stream.c ../engine/cp949_table.c ../codecs/tjpgd/tjpgd.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I$(APP) -Wl,--gc-sections -o $@ $(filter %.c %.a,$^)

$(BUILD)/test_lists: test_lists.c $(APP)/playlist.c $(APP)/music_queue.c $(APP)/storage.c ../engine/cp949_table.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I$(APP) -Wl,--gc-sections -o $@ $(filter %.c %.a,$^)

$(BUILD)/test_memo_ppm: test_memo_ppm.c $(APP)/memo_ppm.twl.c $(APP)/memo_ppm.h $(APP)/view_stream.c ../codecs/tjpgd/tjpgd.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I$(APP) -Wl,--gc-sections -o $@ $(filter %.c %.a,$^)

$(BUILD)/test_tape: test_tape.c $(APP)/studio/tape_list.twl.c $(APP)/studio/tape_list.h $(APP)/playlist.c $(APP)/music_queue.c $(APP)/storage.c ../engine/cp949_table.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -Inds_mock -I$(APP) -Wl,--gc-sections -o $@ $(filter %.c %.a,$^)

$(BUILD)/test_sync: test_sync.c $(APP)/studio/sync_list.twl.c $(APP)/studio/sync_list.h $(APP)/lyrics.c $(APP)/storage.c ../engine/cp949_table.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -Inds_mock -I$(APP) -Wl,--gc-sections -o $@ $(filter %.c %.a,$^)

# Mixtapes and timed lyrics.
.PHONY: tapes
tapes: $(BUILD)/test_tape $(BUILD)/test_sync
	mkdir -p $(BUILD)/tapes
	cd $(BUILD)/tapes && ../test_tape && ../test_sync

$(BUILD)/test_flip: test_flip.c $(addprefix ../studio.twl/,flip.c flip_view.c flip_file.c pack.c flip.h pack.h) $(APP)/storage.c | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I$(APP) -o $@ $(filter %.c,$^) -lm

# Flipbooks: the six parts side by side, then the files in Pillow and ffmpeg.
.PHONY: flip
flip: $(BUILD)/test_flip
	mkdir -p $(BUILD)/flip/files $(BUILD)/flip/foreign
	seq 0 5 | xargs -P6 -I{} $(BUILD)/test_flip $(BUILD)/flip/files {}
	python3 test_flip.py $(BUILD)/flip/files $(BUILD)/flip/foreign $(BUILD)/test_flip

$(BUILD)/test_voice: test_voice.c ../studio.twl/adpcm.c ../studio.twl/adpcm.h ../common/voice_ipc.h | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -o $@ $(filter %.c,$^) -lm

$(BUILD)/test_photo: test_photo.c photo_scene.h $(addprefix ../studio.twl/,photo.c photo_jpeg.c photo_cutout.c sprites.c photo.h photo_tiles.inc photo_pieces.inc) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -o $@ $(filter %.c,$^) -lm

# Voice recordings against ffmpeg both ways; frames, films and the JPEG writer.
.PHONY: booth
booth: $(BUILD)/test_voice $(BUILD)/test_photo
	mkdir -p $(BUILD)/booth
	$(BUILD)/test_voice $(BUILD)/booth
	$(BUILD)/test_photo $(BUILD)/booth

# The drawer's files with the power cut at every step.
$(BUILD)/test_notes: test_notes.c ../studio.twl/notes.c ../studio.twl/notes.h $(APP)/storage.c $(APP)/storage.h | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -U_FORTIFY_SOURCE -I$(APP) -Wl,--wrap=open,--wrap=write,--wrap=rename,--wrap=unlink,--wrap=close -o $@ $(filter %.c,$^)

$(BUILD)/test_studio: test_studio.c $(addprefix ../studio.twl/,canvas.c trail.c pack.c canvas.h trail.h pack.h) $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I$(APP) -o $@ $(filter %.c %.a,$^) -lm -lpthread -ldl

$(BUILD)/test_pen: test_pen.c ../common/pen_filter.h ../common/pen_curve.h | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I../common -o $@ test_pen.c -lm

$(BUILD)/test_desk: test_desk.c $(APP)/studio/desk_core.twl.c $(APP)/studio/desk_time.twl.c $(APP)/studio/desk_core.h ../studio.twl/qr.c ../studio.twl/qr.h | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -I$(APP) -o $@ test_desk.c $(APP)/studio/desk_core.twl.c ../studio.twl/qr.c -lm

# Notes and their safe saving; drawings, undo and how they were made; clock, calculator, dates, QR.
.PHONY: drawer
drawer: $(BUILD)/test_notes $(BUILD)/test_studio $(BUILD)/test_desk $(BUILD)/test_pen
	$(BUILD)/test_pen
	rm -rf $(BUILD)/drawer
	mkdir -p $(BUILD)/drawer/notes $(BUILD)/drawer/studio $(BUILD)/drawer/desk
	cd $(BUILD)/drawer/notes && ASAN_OPTIONS=detect_leaks=0 ../../test_notes
	$(BUILD)/test_studio $(BUILD)/drawer/studio
	$(BUILD)/test_desk $(BUILD)/drawer/desk

$(BUILD)/test_qr_read: test_qr_read.c ../studio.twl/qr_read.c ../studio.twl/qr_read.h ../studio.twl/qr.c ../engine/cp949_table.c ../formats.twl/common/sjis.c | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -o $@ test_qr_read.c ../studio.twl/qr.c ../engine/cp949_table.c ../formats.twl/common/sjis.c

$(BUILD)/test_qr_text: test_qr_text.c ../studio.twl/qr_text.c ../studio.twl/qr_text.h | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -o $@ test_qr_text.c

# Short presses between two looks of the main loop.
.PHONY: presses
presses: test_presses.c ../arm9/source/presses.h | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -o $(BUILD)/test_presses test_presses.c
	$(BUILD)/test_presses

# Codes as a camera sees them, by kind of trouble; wrecks; what the codes say.
.PHONY: scan
scan: $(BUILD)/test_qr_read $(BUILD)/test_qr_text
	mkdir -p $(BUILD)/scan
	$(BUILD)/test_qr_read codes $(BUILD)/scan/modules
	python3 make_codes.py $(BUILD)/scan/set 40 $(BUILD)/scan/modules
	$(BUILD)/test_qr_read read $(BUILD)/scan/set
	$(BUILD)/test_qr_read fuzz 300
	$(BUILD)/test_qr_text

# Film subtitles, playlists of other players and animated memos.
.PHONY: subs
subs: $(BUILD)/test_subtitle $(BUILD)/test_lists $(BUILD)/test_memo_ppm
	python3 make_memo.py $(BUILD)/memos
	cd $(BUILD)/memos && ../test_memo_ppm *.ppm
	mkdir -p $(BUILD)/subs
	cd $(BUILD)/subs && ../test_subtitle && ../test_lists

VPX_DIRS := . vp8 vp8/common vp8/common/generic vp8/decoder vpx/src vpx_dsp vpx_mem vpx_scale vpx_scale/generic
VPX := $(foreach d,$(VPX_DIRS),$(wildcard ../codecs/vpx/$(d)/*.c))
OPUS := $(foreach d,. celt silk silk/fixed src,$(wildcard ../codecs/opus/$(d)/*.c))
UI := $(BOOK) $(VPX) $(OPUS) $(addprefix ../formats.twl/common/,imdct.c trig.c sjis.c) $(wildcard ../codecs/tremor/*.c) $(APP)/shelf.c $(MPEG) $(AAC) $(AVC) cover_gl.c $(APP)/flow.c ../engine/analyzer.c ../engine/reason.twl.c $(addprefix $(APP)/,ui_gui.c app.c controls.c reader.c movie.c movie_annex.c movie_vp8.c movie_avc.c movie_iso.c heard.twl.c heard_now.twl.c movie_dpg.c memo_ppm.twl.c movie_m4v.twl.c movie_m4v_dsp.twl.c movie_m4v_show.twl.c movie_div3.twl.c film_text.twl.c subtitle.twl.c view_stream.c effects.c diagnostics.c skin.c gfx.c media.c cover_cache.c utext.c readcheck.c cardtest.twl.c)
$(BUILD)/chimes.h: ../tools/chimes.py ../tools/themes.txt | $(BUILD)
	python3 $< $@

# Keep path names distinct (several codecs ship a decoder.c). Rebuild just
# the changed files for subsequent sanitizer and container-matrix runs.
UI_SRC := ../tests/test_ui.c $(patsubst cover_gl.c,../tests/cover_gl.c,$(filter %.c,$(UI) $(CORE))) \
          $(wildcard $(APP)/studio/*.c ../studio.twl/*.c ../toys.twl/*.c)
UI_OBJ := $(patsubst ../%.c,$(BUILD)/ui/%.o,$(UI_SRC))
UI_FLAGS := $(CFLAGS) -DMUSIC_UI_TEST -I../codecs/vpx -I$(BUILD) -Inds_mock -I$(APP) -I../common -DTEST_FAST_SBI $(SAN)

$(BUILD)/ui/codecs/tremor/%.o: UI_FLAGS += -I../codecs/tremor
$(BUILD)/ui/codecs/opus/%.o: UI_FLAGS += -include ../codecs/opus/dsi_opus.h $(addprefix -I../codecs/opus/,include celt silk silk/fixed src)
$(BUILD)/ui/%.o: ../%.c Makefile | $(BUILD)/chimes.h
	@mkdir -p $(@D)
	$(CC) $(UI_FLAGS) -MMD -MP -c $< -o $@

-include $(UI_OBJ:.o=.d)

$(BUILD)/test_ui: $(UI_OBJ) fixture_fonts.S $(BUILD)/picture.o $(QUEUE)
	$(CC) $(UI_FLAGS) -Wl,--no-as-needed -lm -Wl,--wrap=localtime,--gc-sections,--wrap=calloc,--wrap=aligned_alloc,--wrap=malloc,--wrap=memalign -o $@ $^ -lm

# The same UI with the Wi-Fi panel and a scripted link state (test_ui.c):
# no radio, sockets or TLS. Only the sources that depend on MUSIC_WIFI are
# compiled again.
PANEL_SRC := ../tests/test_ui.c $(addprefix $(APP)/,ui_gui.c app.c controls.c)
PANEL_OBJ := $(patsubst ../%.c,$(BUILD)/panel/%.o,$(PANEL_SRC))
$(BUILD)/panel/%.o: ../%.c Makefile | $(BUILD)/chimes.h
	@mkdir -p $(@D)
	$(CC) $(UI_FLAGS) -DMUSIC_WIFI -I../experiments/wifi -Ipanel_mock -MMD -MP -c $< -o $@

-include $(PANEL_OBJ:.o=.d)

$(BUILD)/test_panel: $(PANEL_OBJ) $(filter-out $(patsubst ../%.c,$(BUILD)/ui/%.o,$(PANEL_SRC)),$(UI_OBJ)) fixture_fonts.S $(BUILD)/picture.o $(QUEUE)
	$(CC) $(UI_FLAGS) -Wl,--no-as-needed -lm -Wl,--wrap=localtime,--gc-sections,--wrap=calloc,--wrap=aligned_alloc,--wrap=malloc,--wrap=memalign -o $@ $^ -lm

# And with the console as the speaker of a PC: a scripted session, the real
# song of the PC and what the player makes of it.
USBUI_SRC := ../tests/test_usb_ui.c $(addprefix ../experiments/usb/arm9/,song.twl.c remote.twl.c carry.twl.c) \
             $(addprefix $(APP)/,ui_gui.c app.c controls.c media.c player.c heard_now.twl.c) \
             $(addprefix $(APP)/studio/,shell.twl.c song.twl.c desk.twl.c desk_time.twl.c home.twl.c cards.twl.c files.twl.c snap.twl.c sticky.twl.c toys.twl.c)
# Every way to the card, to see that nobody takes it while a PC has the cartridge.
comma := ,
USBUI_CARD := $(foreach f,fopen open stat access opendir mkdir rename unlink remove,-Wl$(comma)--wrap=$(f))
USBUI_OBJ := $(patsubst ../%.c,$(BUILD)/usbui/%.o,$(USBUI_SRC))
$(BUILD)/usbui/%.o: ../%.c Makefile | $(BUILD)/chimes.h
	@mkdir -p $(@D)
	$(CC) $(UI_FLAGS) -DMUSIC_WIFI -DMUSIC_USB -I../experiments/wifi -I../experiments/usb -I../studio.twl -Ipanel_mock -MMD -MP -c $< -o $@

-include $(USBUI_OBJ:.o=.d)

$(BUILD)/test_usb_ui: $(USBUI_OBJ) $(filter-out $(patsubst ../%.c,$(BUILD)/ui/%.o,$(USBUI_SRC) ../tests/test_ui.c),$(UI_OBJ)) fixture_fonts.S $(BUILD)/picture.o $(QUEUE)
	$(CC) $(UI_FLAGS) $(USBUI_CARD) -Wl,--no-as-needed -lm -Wl,--wrap=localtime,--gc-sections,--wrap=calloc,--wrap=aligned_alloc,--wrap=malloc,--wrap=memalign -o $@ $^ -lm

# Whole visits to the drawer: power cuts, a card that refuses, little memory.
.PHONY: visits
visits: $(BUILD)/test_ui
	python3 test_drawer_ui.py

.PHONY: ui
ui: $(BUILD)/test_ui $(BUILD)/test_panel $(BUILD)/test_usb_ui
	python3 ../tools/chimes.py --test
	bash test_ui.sh
	bash test_usb_ui.sh

# Whole films against ffmpeg: MPEG-4 Part 2, H.263 and DivX 3 in all containers
# (an archive, so that only what movie.c needs is linked)
$(BUILD)/test_films: $(BUILD)/ui/tests/test_films.o $(filter-out $(BUILD)/ui/tests/test_ui.o,$(UI_OBJ)) $(QUEUE)
	rm -f $@.a
	ar rcs $@.a $(filter-out $<,$(filter %.o,$^))
	$(CC) $(UI_FLAGS) -Wl,--gc-sections,--wrap=movie_m4v_step -o $@ $< $@.a $(QUEUE) -lm

.PHONY: films
films: $(BUILD)/test_films
	python3 test_films.py $(BUILD)

$(BUILD)/test_art: test_art.c ../engine/art.c ../codecs/tjpgd/tjpgd.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=aligned_alloc,--wrap=free -o $@ $^ -lm

.PHONY: art
art: $(BUILD)/test_art
	python3 test_art.py

$(BUILD)/test_cover_cache: test_cover_cache.c $(APP)/cover_cache.c $(APP)/config.c $(APP)/storage.c ../engine/art.c ../codecs/tjpgd/tjpgd.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) -I$(APP) -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -ffunction-sections -Wl,--gc-sections,--wrap=write -o $@ $^

.PHONY: covers
covers: art $(BUILD)/test_cover_cache
	mkdir -p $(BUILD)/art/sd:/_dsimusic $(BUILD)/art/fat:/_dsimusic
	cd $(BUILD)/art && ../test_cover_cache

$(BUILD)/arm/pipeline.host: arm_pipeline.c $(CORE_HEADERS) $(CORE) | $(BUILD)
	mkdir -p $(BUILD)/arm
	$(CC) $(CFLAGS) -Inds_mock -I$(APP) -fsanitize=address,undefined -fno-sanitize-recover=all -ffunction-sections -Wl,--gc-sections -o $@ $(filter %.c %.S %.a %.o,$^) -lm

# How the toys move, without a console: tests/toys/ID.c includes the sources it checks.
TOY_TESTS := $(patsubst toys/%.c,$(BUILD)/toy_%,$(wildcard toys/*.c))
$(BUILD)/toy_%: toys/%.c $(wildcard ../toys.twl/*.c ../toys.twl/*.h) | $(BUILD)
	$(CC) -O2 -g -std=gnu11 -Wall -Wextra -Wno-unused-parameter $(SAN) -DMUSIC_UI_TEST -Inds_mock -I$(APP) -I../common -I../engine -I../codecs/helix -I../codecs/drflac -I../codecs/tjpgd -I../toys.twl $< ../toys.twl/phys.c -lm -o $@
toy_physics: $(TOY_TESTS)
	@for t in $(TOY_TESTS); do $$t || exit 1; done
.PHONY: toy_physics

# The lying telephone's inside: it knows nothing of the player (../pocket), so it is built as anybody else would.
POCKET := ../pocket/core/pocket.c ../pocket/games/plane.c
$(BUILD)/test_pocket: test_pocket.c $(POCKET) ../pocket/skin/small.c $(wildcard ../pocket/*/*.h) | $(BUILD)
	$(CC) -std=c11 -O2 -g -Wall -Wextra -Wconversion -Wno-sign-conversion -pedantic $(SAN) -o $@ $(filter %.c,$^)
$(BUILD)/test_pocket_bare: test_pocket.c $(POCKET) $(wildcard ../pocket/*/*.h) | $(BUILD)
	$(CC) -std=c11 -O2 -g -Wall -Wextra -pedantic $(SAN) -DNO_LOOK -o $@ $(filter %.c,$^)
.PHONY: pocket
pocket: $(BUILD)/test_pocket $(BUILD)/test_pocket_bare
	$(BUILD)/test_pocket_bare > /dev/null
	$(BUILD)/test_pocket

# The picture at the start, for both editions, and its data and the launcher tiles against their artwork.
.PHONY: opening
opening: test_opening.c ../arm9/source/opening.twl.c ../arm9/source/opening_data.h | $(BUILD)
	$(CC) $(CFLAGS) $(SAN) -Werror -DOPENING_HOST -I../arm9/source -o $(BUILD)/test_opening $(filter %.c,$^)
	$(CC) $(CFLAGS) $(SAN) -Werror -DOPENING_HOST -DMUSIC_NTR -I../arm9/source -o $(BUILD)/test_opening_ds $(filter %.c,$^)
	$(BUILD)/test_opening
	$(BUILD)/test_opening_ds
	python3 ../tools/brand/make_opening.py --check > /dev/null
	python3 ../tools/brand/make_opening_sound.py --check
	python3 ../tools/make_icon.py --check
