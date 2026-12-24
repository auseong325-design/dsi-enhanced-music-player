# Host build of every music decoder. Run: make -C player/tests/formats
#   build/decode       optimized
#   build/decode-san   with ASan and UBSan
# The same sources and per-directory flags as the consoles. OUT and QUEUE may
# point outside the tree.
CC := gcc
CXX := g++
P := ../../
OUT ?= build
QUEUE ?= $(P)rust/queue/target/release/libmusic_queue.a
# ONLY="xmp gme" leaves the other added decoders out (they become unsupported).
ONLY ?=
DIRS := $(addprefix $(P)formats.twl/,$(if $(ONLY),common $(ONLY)))
DIRS := $(or $(DIRS),$(P)formats.twl)
SRC := $(shell find $(DIRS) -name '*.c') $(P)codecs/kjmp2/mp2.c \
     $(wildcard $(P)codecs/helix/*.c $(P)codecs/helix_aac/*.c $(P)codecs/tremor/*.c) $(P)codecs/helix_host/polyphase.c \
     $(foreach d,. celt silk silk/fixed src,$(wildcard $(P)codecs/opus/$(d)/*.c)) \
     $(addprefix $(P)engine/,dec_flac.c dec_mp3.c decoder.c formats.twl.c halve.twl.c drflac_impl.c cp949_table.c art.c resampler.c src_design.twl.c src_tables.c) \
     $(P)codecs/tjpgd/tjpgd.c $(P)tests/decode_file.c $(shell find $(DIRS) -name '*.cpp')
WARN := -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
FLAGS := -g $(WARN) -fwrapv -fno-strict-aliasing -ffunction-sections -fdata-sections -DMUSIC_FORMATS_ALL -DTEST_FAST_SBI -I$(P)engine -I$(P)codecs/helix -I$(P)codecs/drflac -I$(P)codecs/tjpgd -I$(P)common
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
CFLAGS :=
CXXFLAGS :=
FP := $(P)

.PHONY: all
all: $(OUT)/decode $(OUT)/decode-san

# $(1) directory, $(2) compiler flags
define objects
$(OUT)/$(1)/%.c.o: $(P)%.c Makefile
	@mkdir -p $$(@D)
	@$(CC) -std=gnu11 $(2) $$(CFLAGS) -MMD -MP -c $$< -o $$@
$(OUT)/$(1)/%.cpp.o: $(P)%.cpp Makefile
	@mkdir -p $$(@D)
	@$(CXX) -std=gnu++17 -fno-exceptions -fno-rtti $(2) $$(CXXFLAGS) -MMD -MP -c $$< -o $$@
$(OUT)/$(1)/codecs/tremor/%.o: CFLAGS += -w -I$(P)codecs/tremor
$(OUT)/$(1)/codecs/opus/%.o: CFLAGS += -w -include $(P)codecs/opus/dsi_opus.h $(addprefix -I$(P)codecs/opus/,include celt silk silk/fixed src)
-include $(patsubst $(P)%,$(OUT)/$(1)/%.d,$(SRC))
endef
$(eval $(call objects,o2,-O2 $(FLAGS)))
$(eval $(call objects,san,-O1 $(FLAGS) $(SAN)))

FLAG_FILES := $(wildcard $(P)formats.twl/*/flags.mk)
F := $(OUT)/o2/formats.twl
include $(FLAG_FILES)
F := $(OUT)/san/formats.twl
include $(FLAG_FILES)

$(OUT)/decode: $(patsubst $(P)%,$(OUT)/o2/%.o,$(SRC)) $(QUEUE)
	@$(CXX) -Wl,--gc-sections -o $@ $^ -lm
$(OUT)/decode-san: $(patsubst $(P)%,$(OUT)/san/%.o,$(SRC)) $(QUEUE)
	@$(CXX) $(SAN) -Wl,--gc-sections -o $@ $^ -lm
$(P)rust/queue/target/release/libmusic_queue.a: $(wildcard $(P)rust/queue/src/*.rs)
	cd $(P)rust/queue && cargo +nightly-2026-12-04 build --release --locked
