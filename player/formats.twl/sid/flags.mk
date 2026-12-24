# The CPU is one large function with a jump behind every instruction. The order of its parts matters,
# and what is shared between them must not take registers.
$(F)/sid/c64.o $(F)/sid/c64.c.o: CFLAGS += -fno-gcse -fno-crossjumping -fno-reorder-blocks \
    -fno-tree-pre -fno-tree-fre -fno-tree-dominator-opts -fno-code-hoisting -fno-tree-sink
