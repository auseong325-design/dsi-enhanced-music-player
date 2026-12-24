// Frame of the translated code on the stack (DTCM). Used by trans.c and glue.s.
#ifndef GSF_TRANS_H__
#define GSF_TRANS_H__

#define T_GBA 0
#define T_SELF 4
#define T_MAP 8
#define T_JUMP 12
#define T_LINK 16
#define T_FLAGS 20
#define T_HIGH 24           // r8 to r14
#define T_PUNT 52
#define T_FRAME 60

#define G_R 0
#define G_CPSR 64
#define G_CYCLES 68
#define G_PAGE 72
#define G_MAP 76

#define JUMP_BITS 10

#endif
