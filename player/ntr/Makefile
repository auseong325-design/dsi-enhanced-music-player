# DS Fliptune (NTR): standalone ROM for Nintendo DS / DS Lite (unit code 0).
# Self-contained: does not include or modify the DSi build (player/Makefile*,
# player/build/). Run from player/:  make -f ntr/Makefile
# Output: ../artifacts/music/ds/ds_music.nds
BLOCKSDS ?= /opt/wonderful/thirdparty/blocksds/core
WONDERFUL_TOOLCHAIN ?= /opt/wonderful
PREFIX := $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-
LIBC := $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/arm-none-eabi/lib/thumb/arm946e-s/libc.a
CC := $(PREFIX)gcc
OBJDUMP := $(PREFIX)objdump
export BLOCKSDS WONDERFUL_TOOLCHAIN

VERSION := $(shell awk -F'"' '$$1 ~ / APP_VERSION / {print $$2}' ntr/version.h)
B := ntr/build
OUTDIR ?= ../artifacts/music/ds
ROM := $(OUTDIR)/ds_music.nds
GAME_TITLE := DS Fliptune
GAME_SUBTITLE := Music player
GAME_ICON := ntr/icon.gif

# --- ARM9 -----------------------------------------------------------------
ENGINE := engine/decoder.c engine/dec_mp3.c engine/dec_flac.c engine/drflac_impl.c \
          engine/resampler.c engine/cp949_table.c
# In the program for every format. The other decoders are files, see below.
COMMON := $(addprefix formats.twl/,common/tags.c common/sjis.c pcm/pcm.c)
SRC9_C := $(sort $(filter-out ntr/arm9/retro.c ntr/arm9/wav.c,$(wildcard ntr/arm9/*.c))) ntr/skin.c \
          codecs/kjmp2/mp2.c codecs/plmpeg/mpeg1.c arm9/source/typing.c arm9/source/picture.c arm9/source/view_stream.c arm9/source/movie_dpg.c arm9/source/movie_avc.c arm9/source/lyrics.c codecs/tjpgd/tjpgd.c $(ENGINE) \
          $(sort $(wildcard codecs/helix/*.c))
SRC9_S := ntr/skins.s engine/memory_arm.s engine/src_dot16_arm.s codecs/helix_arm/asmpoly_gcc.s
FONT := arm9/data/font12.bin
OBJ9 := $(addprefix $(B)/arm9/,$(SRC9_C:=.o) $(SRC9_S:=.o)) $(B)/arm9/font12.bin.o
# Without the ".twl" in their names, which means the DSi's memory to the linker script
F := $(B)/formats
FP :=
OBJ9 += $(COMMON:formats.twl/%=$(F)/%.o) $(addprefix $(B)/engine/,formats.c.o halve.c.o reason.c.o src_design.c.o) $(B)/screen/opening.c.o
INC9 := -Intr -Intr/arm9 -Icodecs/tjpgd -Iengine -Icodecs/helix -Icodecs/drflac -I$(B)/arm9 \
        -I$(BLOCKSDS)/libs/libnds/include
SPECS9 := $(BLOCKSDS)/sys/crts/ds_arm9.specs
DEF9 := -D__NDS__ -D__BLOCKSDS__ -DARM9 -DARM -DMUSIC_NTR -DNTR_VERSION=\"$(VERSION)\"
# ARM state everywhere: the decoders and filter are multiply heavy, and
# Helix's inline assembly (SMULL) needs ARM state.
CFLAGS9 := -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare $(DEF9) $(INC9) \
           -mcpu=arm946e-s+nofp -marm -O2 -ffunction-sections -fdata-sections \
           -fstack-usage -std=gnu11 -fwrapv -fno-strict-aliasing -specs=$(SPECS9)
ASFLAGS9 := -x assembler-with-cpp $(DEF9) $(INC9) -mcpu=arm946e-s+nofp -marm \
            -ffunction-sections -fdata-sections -specs=$(SPECS9)
QUEUE_DIR := $(B)/rust
QUEUE_LIB := $(QUEUE_DIR)/armv5te-none-eabi/release/libmusic_queue.a
# DLDI area: 32 KiB (the SDK default is 16 KiB). ds_arm9.ld reserves this
# much inside the ARM9 binary for the driver a launcher patches in, and the
# stub advertises it (allocated size 2^15), so larger standard drivers fit.
DLDI_SIZE := 32768
LDFLAGS9 := -mthumb -mcpu=arm946e-s+nofp -L$(BLOCKSDS)/libs/libnds/lib -Wl,-Map,$(B)/arm9.map \
            -Wl,--defsym=__dldi_size=$(DLDI_SIZE) \
            -Wl,--start-group $(QUEUE_LIB) -lnds9 -lstdc++ -lm -lc -Wl,--end-group -specs=$(SPECS9)

# --- ARM7 -----------------------------------------------------------------
SRC7_C := ntr/arm7/main.c arm7/source/pen.c
OBJ7 := $(addprefix $(B)/arm7/,$(SRC7_C:=.o))
SPECS7 := $(BLOCKSDS)/sys/crts/ds_arm7.specs
CFLAGS7 := -Wall -Wextra -Wno-unused-parameter -D__NDS__ -D__BLOCKSDS__ -DARM7 -Intr -Icommon -Iarm7/source \
           -I$(BLOCKSDS)/libs/libnds/include -mthumb -mcpu=arm7tdmi -O2 \
           -ffunction-sections -fdata-sections -fstack-usage -specs=$(SPECS7)
LDFLAGS7 := -mthumb -mcpu=arm7tdmi -L$(BLOCKSDS)/libs/libnds/lib -Wl,-Map,$(B)/arm7.map \
            -Wl,--start-group -lnds7 -lc -Wl,--end-group -specs=$(SPECS7)

.PHONY: all clean
all: $(ROM)

$(B)/arm9/arm9/source/picture.c.o: CFLAGS9 += -Os -mthumb
$(B)/arm9/ntr/arm9/notes.c.o: CFLAGS9 += -Os -mthumb -Iarm9/source
$(B)/arm9/ntr/arm9/drawer.c.o: CFLAGS9 += -Os -mthumb
-include $(wildcard formats.twl/*/flags.mk)
$(B)/engine/%.c.o: engine/%.twl.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS9) -MMD -MP -c -o $@ $<
$(B)/screen/%.c.o: arm9/source/%.twl.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS9) -Icommon -Os -mthumb -MMD -MP -c -o $@ $<
$(F)/%.c.o: formats.twl/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS9) $(CFLAGS) -MMD -MP -c -o $@ $<
$(F)/%.s.o: formats.twl/%.s
	@mkdir -p $(@D)
	$(CC) $(ASFLAGS9) $(CFLAGS) -MMD -MP -c -o $@ $<
$(F)/%.cpp.o: formats.twl/%.cpp
	@mkdir -p $(@D)
	$(PREFIX)g++ $(filter-out -std=gnu11,$(CFLAGS9)) -std=gnu++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics $(CXXFLAGS) -MMD -MP -c -o $@ $<

# --- Codec files ----------------------------------------------------------
# NAME: directories of formats.twl, then the decoders for ntr/codec_table.c.
CODECS := mpa ogg opus ape mp4 tta wv wma midi nds xmp chip gsf sid
DIRS_mpa := mpa
OPS_mpa := mpa_ops
DIRS_ogg := ogg
OPS_ogg := ogg_ops
DIRS_opus := ogg
OPS_opus := ogg_ops
EXTRA_opus := $(sort $(shell find codecs/opus -name '*.c'))
DIRS_ape := ape
OPS_ape := ape_ops
DIRS_mp4 := m4a aac alac
OPS_mp4 := m4a_ops adts_ops
EXTRA_mp4 := $(addprefix codecs/helix_aac/,aactabs.c hufftabs.c trigtabs.c)
DIRS_tta := tta
OPS_tta := tta_ops
DIRS_wv := wv
OPS_wv := wv_ops
DIRS_wma := wma
OPS_wma := wma_ops
DIRS_midi := midi
OPS_midi := midi_ops
DIRS_nds := stream sdat
OPS_nds := stream_ops sdat_ops
DIRS_xmp := xmp
OPS_xmp := xmp_ops
DIRS_chip := gme vgm
OPS_chip := gme_ops vgm_ops
DIRS_gsf := gsf
OPS_gsf := gsf_ops
DIRS_sid := sid
OPS_sid := sid_ops
PARTS_gsf := psf/container.c psf/unpack.c
CODECS := $(filter-out $(SKIP),$(CODECS))
CODEC_FILES := $(CODECS:%=$(B)/nitro/codecs/%.bin)
# Sorted, so that the codecs are linked in the same order on every kind of disk.
sources = $(sort $(foreach d,$(1),$(shell find formats.twl/$(d) -name '*.c' -o -name '*.s' -o -name '*.cpp')))
SHARED := $(filter-out $(COMMON),$(call sources,common))
MAKE_CODEC := NM=$(PREFIX)nm OBJCOPY=$(PREFIX)objcopy python3 ntr/tools/make_codec.py
define CODEC
CODEC_OBJ_$(1) := $$(B)/tables/$(1).o $$(patsubst formats.twl/%,$$(F)/%.o,$$(call sources,$$(DIRS_$(1))) $$(SHARED)) $$(PARTS_$(1):%=$$(F)/%.o) $$(EXTRA_$(1):%=$$(B)/arm9/%.o)
$$(B)/tables/$(1).o: ntr/codec_table.c
	@mkdir -p $$(@D)
	$$(CC) $$(CFLAGS9) -DFIRST=$$(word 1,$$(OPS_$(1))) $$(if $$(word 2,$$(OPS_$(1))),-DSECOND=$$(word 2,$$(OPS_$(1)))) -c -o $$@ $$<
$$(B)/nitro/codecs/$(1).bin: $$(B)/arm9.elf $$(CODEC_OBJ_$(1)) $$(B)/stubs.o ntr/codec.ld ntr/tools/make_codec.py
	@mkdir -p $$(@D) $$(B)/link
	$$(MAKE_CODEC) link $$(B)/arm9.elf $$(B)/link/$(1).bin $$(CC) -mcpu=arm946e-s+nofp -marm -nostdlib -nostartfiles \
		-T ntr/codec.ld -Wl,--gc-sections,--nmagic,--no-warn-rwx-segments,-Map,$$(B)/link/$(1).map \
		$$(CODEC_OBJ_$(1)) $$(B)/stubs.o -Wl,--start-group -lm -lc -lgcc -Wl,--end-group
	@cp $$(B)/link/$(1).bin $$@
endef
$(foreach c,$(CODECS),$(eval $(call CODEC,$(c))))
CODEC_OBJ_ogg := $(filter-out %/opus_state.c.o,$(CODEC_OBJ_ogg))
$(B)/arm9/codecs/opus/%.o: CFLAGS9 += -w -include codecs/opus/dsi_opus.h $(addprefix -Icodecs/opus/,include celt silk silk/fixed src)
CODEC_OBJS := $(sort $(foreach c,$(CODECS),$(CODEC_OBJ_$(c))))
include ntr/drawer.mk
$(B)/keep.ld: $(OBJ9) $(QUEUE_LIB) $(CODEC_OBJS) $(DRAWER_OBJS) ntr/tools/make_codec.py
	$(MAKE_CODEC) keep $@ $(sort $(OBJ9)) $(QUEUE_LIB) $(LIBC) $(BLOCKSDS)/libs/libnds/lib/libnds9.a -- $(CODEC_OBJS) \
		-- $(sort $(DRAWER_OBJ)) -- $(sort $(NOTE_OBJ))
$(B)/stubs.s: $(B)/arm9.elf
	$(MAKE_CODEC) stubs $< $@
$(B)/stubs.o: $(B)/stubs.s
	$(CC) -mcpu=arm946e-s+nofp -marm -c -o $@ $<

# Both files come from the same recipe; do not race bin2c in parallel builds.
$(B)/arm9/font12.bin.o $(B)/arm9/font12_bin.h &: $(FONT)
	@mkdir -p $(B)/arm9
	$(BLOCKSDS)/tools/bin2c/bin2c $< $(B)/arm9
	$(CC) $(CFLAGS9) -c -o $(B)/arm9/font12.bin.o $(B)/arm9/font12_bin.c

# The program and settings page embed the version from the NTR header.
$(B)/arm9/ntr/arm9/main.c.o $(B)/arm9/ntr/arm9/library.c.o: ntr/version.h

$(B)/arm9/%.c.o: %.c | $(B)/arm9/font12_bin.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS9) -MMD -MP -c -o $@ $<

$(B)/arm9/ntr/skins.s.o: ntr/skins/lagoon.dsk ntr/skins/classicamp.dsk ntr/skins/tape.dsk ntr/skins/luna.dsk

$(B)/arm9/%.s.o: %.s
	@mkdir -p $(@D)
	$(CC) $(ASFLAGS9) -MMD -MP -c -o $@ $<

$(B)/arm7/%.c.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS7) -MMD -MP -c -o $@ $<

# Same crate and lock file as the DSi build, separate target directory.
# --offline: the build never fetches; the locked dependency must be cached.
$(QUEUE_LIB): rust/queue/Cargo.toml rust/queue/Cargo.lock $(wildcard rust/queue/src/*.rs)
	cd rust/queue && cargo +nightly-2026-12-04 build --features ntr --offline --locked -Z build-std=core \
		--release --target armv5te-none-eabi --target-dir ../../$(QUEUE_DIR)

# Link flags (DLDI area, libraries) live in this file: relink when it changes.
$(B)/arm9.elf: $(OBJ9) $(QUEUE_LIB) $(B)/keep.ld ntr/Makefile
	$(CC) -o $@ $(sort $(OBJ9)) $(B)/keep.ld $(LDFLAGS9)

$(B)/arm7.elf: $(OBJ7) ntr/Makefile
	$(CC) -o $@ $(OBJ7) $(LDFLAGS7)

# -uc 0: DS-only header. A DSi runs it in DS mode; no TWL sections exist.
$(ROM): $(B)/arm9.elf $(B)/arm7.elf $(CODEC_FILES) $(DRAWER_FILES) $(GAME_ICON) ntr/Makefile
	@mkdir -p $(OUTDIR)
	$(BLOCKSDS)/tools/ndstool/ndstool -c $@ -7 $(B)/arm7.elf -9 $(B)/arm9.elf \
		-b $(GAME_ICON) "$(GAME_TITLE);$(GAME_SUBTITLE);v$(VERSION)" -uc 0 -d $(B)/nitro

clean:
	rm -rf $(B) $(ROM)

-include $(OBJ9:.o=.d) $(CODEC_OBJS:.o=.d) $(OBJ7:.o=.d)
