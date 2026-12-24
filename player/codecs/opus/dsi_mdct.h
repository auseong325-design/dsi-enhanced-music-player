// The transform behind clt_mdct_backward(): one set of tables for all decoders.
#ifndef OPUS_DSI_MDCT_H
#define OPUS_DSI_MDCT_H

#include <stdbool.h>

bool opus_mdct_open(void);              // Before a decoder runs
void opus_mdct_close(void);             // Once per successful open

#endif
