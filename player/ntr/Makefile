# DS Music (NTR): standalone ROM for Nintendo DS / DS Lite (unit code 0).
# Self-contained: does not include or modify the DSi build (player/Makefile*,
# player/build/). Run from player/:  make -f ntr/Makefile
# Output: ../artifacts/music/ds/ds_music.nds
BLOCKSDS ?= /opt/wonderful/thirdparty/blocksds/core
WONDERFUL_TOOLCHAIN ?= /opt/wonderful
PREFIX := $(WONDERFUL_TOOLCHAIN)/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-
CC := $(PREFIX)gcc
OBJDUMP := $(PREFIX)objdump
export BLOCKSDS WONDERFUL_TOOLCHAIN

VERSION := $(shell awk -F'"' '$$1 ~ / APP_VERSION / {print $$2}' ntr/version.h)
B := ntr/build
OUTDIR ?= ../artifacts/music/ds
ROM := $(OUTDIR)/ds_music.nds
GAME_TITLE := DS Music
GAME_SUBTITLE := MP3 / FLAC
GAME_ICON := ntr/icon.gif

# --- ARM9 -----------------------------------------------------------------
ENGINE := engine/decoder.c engine/dec_mp3.c engine/dec_flac.c engine/drflac_impl.c \
          engine/resampler.c engine/cp949_table.c
SRC9_C := $(sort $(wildcard ntr/arm9/*.c)) ntr/skin.c \
          $(wildcard ntr/vendor/xmp/*.c ntr/vendor/xmp/loaders/*.c) codecs/kjmp2/mp2.c codecs/plmpeg/mpeg1.c arm9/source/typing.c arm9/source/picture.c arm9/source/view_stream.c arm9/source/movie_dpg.c arm9/source/movie_avc.c arm9/source/lyrics.c codecs/tjpgd/tjpgd.c $(ENGINE) \
          $(sort $(wildcard codecs/helix/*.c))
SRC9_S := ntr/skins.s engine/src_dot16_arm.s codecs/helix_arm/asmpoly_gcc.s
FONT := arm9/data/font12.bin
GME := $(wildcard ntr/vendor/gme/*.cpp)
OBJ9 := $(addprefix $(B)/arm9/,$(GME:=.o))
OBJ9 += $(addprefix $(B)/arm9/,$(SRC9_C:=.o) $(SRC9_S:=.o)) $(B)/arm9/font12.bin.o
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
SRC7_C := ntr/arm7/main.c
OBJ7 := $(addprefix $(B)/arm7/,$(SRC7_C:=.o))
SPECS7 := $(BLOCKSDS)/sys/crts/ds_arm7.specs
CFLAGS7 := -Wall -Wextra -Wno-unused-parameter -D__NDS__ -D__BLOCKSDS__ -DARM7 -Intr \
           -I$(BLOCKSDS)/libs/libnds/include -mthumb -mcpu=arm7tdmi -O2 \
           -ffunction-sections -fdata-sections -fstack-usage -specs=$(SPECS7)
LDFLAGS7 := -mthumb -mcpu=arm7tdmi -L$(BLOCKSDS)/libs/libnds/lib -Wl,-Map,$(B)/arm7.map \
            -Wl,--start-group -lnds7 -lc -Wl,--end-group -specs=$(SPECS7)

.PHONY: all clean
all: $(ROM)

$(B)/arm9/arm9/source/picture.c.o: CFLAGS9 += -Os -mthumb
$(B)/arm9/ntr/vendor/xmp/%.c.o: ntr/vendor/xmp/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS9) -mthumb -Os -DNDEBUG -DLIBXMP_CORE_PLAYER -DLIBXMP_CORE_DISABLE_IT -Intr/vendor/xmp -MMD -MP -c $< -o $@

$(B)/arm9/%.cpp.o: %.cpp
	@mkdir -p $(dir $@)
	$(PREFIX)g++ $(filter-out -std=gnu11,$(CFLAGS9)) -std=gnu++17 -Os -fno-exceptions -fno-rtti -fno-threadsafe-statics -DNDEBUG -DNSF_EMU_APU_ONLY=1 -DBLIP_BUFFER_FAST=1 -DBLARGG_LITTLE_ENDIAN=1 -DVGM_YM2612_GENS -MMD -MP -c $< -o $@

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
$(B)/arm9.elf: $(OBJ9) $(QUEUE_LIB) ntr/Makefile
	$(CC) -o $@ $(sort $(OBJ9)) $(LDFLAGS9)

$(B)/arm7.elf: $(OBJ7) ntr/Makefile
	$(CC) -o $@ $(OBJ7) $(LDFLAGS7)

# -uc 0: DS-only header. A DSi runs it in DS mode; no TWL sections exist.
$(ROM): $(B)/arm9.elf $(B)/arm7.elf $(GAME_ICON) ntr/Makefile
	@mkdir -p $(OUTDIR)
	$(BLOCKSDS)/tools/ndstool/ndstool -c $@ -7 $(B)/arm7.elf -9 $(B)/arm9.elf \
		-b $(GAME_ICON) "$(GAME_TITLE);$(GAME_SUBTITLE);v$(VERSION)" -uc 0

clean:
	rm -rf $(B) $(ROM)

-include $(OBJ9:.o=.d) $(OBJ7:.o=.d)
