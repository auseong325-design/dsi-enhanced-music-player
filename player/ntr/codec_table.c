// What a codec file offers, in the order of arm9/codecs.c.
#include "decoder.h"
#ifndef SECOND
#define SECOND FIRST
#endif
extern const decoder_ops_t FIRST, SECOND;
__attribute__((section(".codec"), used)) static const decoder_ops_t *const table[] = {&FIRST, &SECOND};
