# Host-side tests (x86-64 gcc in WSL). Run: make -C player/tests
CC ?= gcc
CFLAGS := -O2 -g -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
          -fwrapv -fno-strict-aliasing -I../engine -I../codecs/helix -I../codecs/drflac -I../codecs/tjpgd -I../common
BUILD := build
QUEUE := ../rust/queue/target/release/libmusic_queue.a

ENGINE := ../engine/resampler.c ../engine/src_tables.c
HELIX := $(wildcard ../codecs/helix/*.c) ../codecs/helix_host/polyphase.c
DECODE := ../engine/dec_flac.c ../engine/dec_mp3.c ../engine/decoder.c ../engine/drflac_impl.c ../engine/cp949_table.c ../engine/art.c ../codecs/tjpgd/tjpgd.c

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
	$(CC) $(CFLAGS) -o $@ $^ -lm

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

VPX_DIRS := . vp8 vp8/common vp8/common/generic vp8/decoder vpx/src vpx_dsp vpx_mem vpx_scale vpx_scale/generic
VPX := $(foreach d,$(VPX_DIRS),$(wildcard ../codecs/vpx/$(d)/*.c))
OPUS := $(foreach d,. celt silk silk/fixed src,$(wildcard ../codecs/opus/$(d)/*.c))
UI := $(BOOK) $(VPX) $(OPUS) $(wildcard ../codecs/tremor/*.c) $(APP)/shelf.c $(MPEG) $(AAC) $(AVC) cover_gl.c $(APP)/flow.c ../engine/analyzer.c $(addprefix $(APP)/,ui_gui.c app.c controls.c reader.c movie.c movie_annex.c movie_vp8.c movie_avc.c movie_iso.c movie_dpg.c view_stream.c effects.c diagnostics.c skin.c gfx.c media.c cover_cache.c utext.c readcheck.c)
$(BUILD)/chimes.h: ../tools/chimes.py ../tools/themes.txt | $(BUILD)
	python3 $< $@

# Keep path names distinct (several codecs ship a decoder.c). Rebuild just
# the changed files for subsequent sanitizer and container-matrix runs.
UI_SRC := ../tests/test_ui.c $(patsubst cover_gl.c,../tests/cover_gl.c,$(filter %.c,$(UI) $(CORE)))
UI_OBJ := $(patsubst ../%.c,$(BUILD)/ui/%.o,$(UI_SRC))
UI_FLAGS := $(CFLAGS) -DMUSIC_UI_TEST -I../codecs/vpx -I$(BUILD) -Inds_mock -I$(APP) -DTEST_FAST_SBI $(SAN)

$(BUILD)/ui/codecs/tremor/%.o: UI_FLAGS += -I../codecs/tremor
$(BUILD)/ui/codecs/opus/%.o: UI_FLAGS += -include ../codecs/opus/dsi_opus.h $(addprefix -I../codecs/opus/,include celt silk silk/fixed src)
$(BUILD)/ui/%.o: ../%.c Makefile | $(BUILD)/chimes.h
	@mkdir -p $(@D)
	$(CC) $(UI_FLAGS) -MMD -MP -c $< -o $@

-include $(UI_OBJ:.o=.d)

$(BUILD)/test_ui: $(UI_OBJ) fixture_fonts.S $(BUILD)/picture.o $(QUEUE)
	$(CC) $(UI_FLAGS) -Wl,--wrap=localtime,--gc-sections,--wrap=calloc,--wrap=aligned_alloc -o $@ $^ -lm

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
	$(CC) $(UI_FLAGS) -Wl,--wrap=localtime,--gc-sections,--wrap=calloc,--wrap=aligned_alloc -o $@ $^ -lm

.PHONY: ui
ui: $(BUILD)/test_ui $(BUILD)/test_panel
	python3 ../tools/chimes.py --test
	bash test_ui.sh

$(BUILD)/test_art: test_art.c ../engine/art.c ../codecs/tjpgd/tjpgd.c $(QUEUE) | $(BUILD)
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=aligned_alloc,--wrap=free -o $@ $^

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
