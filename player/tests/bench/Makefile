# Decoder benchmark ROM for the DSi: make -f tests/bench/Makefile (in player/).
# The same sources and flags as the player (Makefile.arm9). See source/main.c.
BLOCKSDS ?= /opt/wonderful/thirdparty/blocksds/core
NAME := bench
GAME_TITLE := DSi Music decoder bench
NDSTOOL_ARGS := -uc 3
# The player's own ARM7 core.
ARM7ELF := build/arm7.elf
SOURCEDIRS := tests/bench/source engine codecs/helix codecs/helix_arm codecs/drflac codecs/tjpgd codecs/helix_aac codecs/kjmp2 codecs/opus codecs/tremor $(if $(ONLY),$(addprefix formats.twl/,common $(ONLY)),formats.twl)
INCLUDEDIRS := common engine codecs/helix codecs/drflac codecs/tjpgd
DEFINES := -DARM -DMUSIC_FORMATS_ALL $(BENCH)
CXXFLAGS := -marm -O2 -fstack-usage -std=gnu++17 -fwrapv -fno-strict-aliasing -fno-threadsafe-statics
CFLAGS := -marm -O2 -fstack-usage -std=gnu11 -fwrapv -fno-strict-aliasing
QUEUE := rust/queue/target/armv5te-none-eabi/release/libmusic_queue.a
LIBS := $(QUEUE) -lnds9
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

$(ROM): $(ARM7ELF)
$(ARM7ELF): $(wildcard arm7/source/*.c)
	$(MAKE) -f Makefile.arm7
$(ELF): $(QUEUE)
$(QUEUE): $(wildcard rust/queue/src/*.rs)
	cd rust/queue && cargo +nightly-2026-12-04 build --locked -Z build-std=core --release --target armv5te-none-eabi

build/$(NAME)/codecs/tremor/%.o: CFLAGS += -Icodecs/tremor -D_ARM_ASSEM_
build/$(NAME)/codecs/opus/%.o: CFLAGS += -include codecs/opus/dsi_opus.h $(addprefix -Icodecs/opus/,include celt silk silk/fixed src)
F := build/$(NAME)/formats.twl
FP :=
-include $(wildcard formats.twl/*/flags.mk)
