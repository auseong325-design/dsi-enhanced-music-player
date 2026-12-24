$(F)/ogg/%.o: CFLAGS += -I$(FP)codecs/drflac
$(F)/ogg/opus_state.o $(F)/ogg/opus_state.c.o: CFLAGS += -w -include $(FP)codecs/opus/dsi_opus.h $(addprefix -I$(FP)codecs/opus/,. include celt silk silk/fixed src)
