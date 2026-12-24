# The drawer (docs/DSi-Music/Drawer.md): two files beside the codecs, made the
# same way (ntr/Makefile). The pages and their core are the DSi's own sources.
# ntr/drawer/ puts them on the DS player.
D := $(B)/drawer
STUDIO := $(addprefix arm9/source/studio/,$(addsuffix .twl.c,memo editor keys letters sticky cards home icons list pen \
            stamp desk desk_calc desk_core desk_draw flip_play tape tape_art tape_list sync sync_list))
CORE := $(addprefix studio.twl/,$(addsuffix .c,canvas trail pack sprites qr flip flip_file flip_view))
DRAWER_SRC := $(STUDIO) $(CORE) $(addprefix arm9/source/,storage.c browser.c playlist.c music_queue.c) \
              $(addprefix ntr/drawer/,table.c shell.c files.c notes.c clock.c browse.c paint.c replay.c diary.c look.c link.c pins.c port.c gfx.c)
NOTE_SRC := $(addprefix studio.twl/,canvas.c pack.c) arm9/source/storage.c \
            $(addprefix ntr/drawer/,note.c files.c notes.c pins.c port.c gfx.c)
DRAWER_OBJ := $(DRAWER_SRC:%=$(D)/%.o) $(D)/host.o
NOTE_OBJ := $(NOTE_SRC:%=$(D)/%.o) $(D)/host.o
DRAWER_OBJS := $(sort $(DRAWER_OBJ) $(NOTE_OBJ))
DRAWER_FILES := $(B)/nitro/codecs/drawer.bin $(B)/nitro/codecs/note.bin

SMALL := -Os -mthumb
CFLAGS_D = $(filter-out -Wextra -Intr -Intr/arm9,$(CFLAGS9)) $(SMALL) -include ntr/drawer/ds.h -Iarm9/source -Icommon -Iengine/include
# What fills whole pictures
$(addprefix $(D)/,ntr/drawer/gfx.c.o studio.twl/canvas.c.o ntr/drawer/files.c.o): SMALL := -O2 -marm
$(D)/arm9/source/storage.c.o: SMALL += -include ntr/drawer/card.h

$(D)/%.c.o: %.c ntr/drawer/ds.h ntr/drawer.mk
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_D) -MMD -MP -c -o $@ $<
$(D)/host.o: ntr/drawer/host.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS9) -Os -mthumb -MMD -MP -c -o $@ $<

# What the player has of the Rust part is used there: stubs.o comes first, and
# the names of this copy give way.
$(B)/queue.a: $(QUEUE_LIB)
	$(PREFIX)objcopy --weaken $< $@

define MODULE
$$(B)/nitro/codecs/$(1).bin: $$(B)/arm9.elf $$($(2)) $$(B)/stubs.o $$(B)/queue.a ntr/codec.ld ntr/tools/make_codec.py
	@mkdir -p $$(@D) $$(B)/link
	$$(MAKE_CODEC) link $$(B)/arm9.elf $$(B)/link/$(1).bin $$(CC) -mcpu=arm946e-s+nofp -mthumb -nostdlib -nostartfiles \
		-T ntr/codec.ld -Wl,--gc-sections,--nmagic,--no-warn-rwx-segments,-Map,$$(B)/link/$(1).map \
		$$(sort $$($(2))) $$(B)/stubs.o -Wl,--start-group $$(B)/queue.a -lm -lc -lgcc -Wl,--end-group
	@cp $$(B)/link/$(1).bin $$@
endef
$(eval $(call MODULE,drawer,DRAWER_OBJ))
$(eval $(call MODULE,note,NOTE_OBJ))
-include $(DRAWER_OBJS:.o=.d)
