# Common headers of the added decoders. $(FP) is the path to player/, $(F) the
# object directory of formats.twl in this build.
$(F)/%.o: CFLAGS += -I$(FP)formats.twl/common -I$(FP)engine
$(F)/%.o: CXXFLAGS += -I$(FP)formats.twl/common -I$(FP)engine
