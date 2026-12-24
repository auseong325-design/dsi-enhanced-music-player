$(F)/gme/%.o: CFLAGS += -I$(FP)formats.twl/vgm
$(F)/gme/%.o: CXXFLAGS += -I$(FP)formats.twl/vgm -Wno-pedantic -DNDEBUG
