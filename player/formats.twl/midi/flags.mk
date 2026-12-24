$(F)/midi/bank_data.o $(F)/midi/bank_data.c.o: CFLAGS += -DMIDI_DIR='"$(FP)formats.twl/midi/"'
$(F)/midi/bank_data.o $(F)/midi/bank_data.c.o: $(wildcard $(FP)formats.twl/midi/*.bin)
