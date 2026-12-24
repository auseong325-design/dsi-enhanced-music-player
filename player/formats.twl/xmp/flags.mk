# Tracker modules. The loaders are compiled for size, the player and mixer for speed.
$(F)/xmp/%.o: CFLAGS += -I$(FP)formats.twl/xmp -I$(FP)formats.twl/xmp/libxmp -DLIBXMP_STATIC
$(F)/xmp/libxmp/%.o: CFLAGS += -Wno-implicit-fallthrough -Wno-unused-variable -Wno-unused-but-set-variable -Wno-missing-field-initializers -Wno-empty-body
ifeq ($(FP),)
$(F)/xmp/libxmp/loaders/%.o $(F)/xmp/libxmp/load.c.o $(F)/xmp/libxmp/load_helpers.c.o $(F)/xmp/libxmp/scan.c.o $(F)/xmp/libxmp/format.c.o $(F)/xmp/libxmp/hio.c.o: CFLAGS += -mthumb -Os
endif
