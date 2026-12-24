// Spectral band replication and parametric stereo for the AAC decoder.
#ifndef SBR_H__
#define SBR_H__

#include <stdbool.h>
#include <stdint.h>
#include "bits.h"
#include "qmf.h"

typedef struct sbr_tools sbr_tools_t;       // Tables and work areas for all elements
typedef struct sbr sbr_t;                   // One element of one or two channels

enum { SBR_SLOTS = 32 };

sbr_tools_t *sbr_tools_open(void);          // free() it
const qmf_t *sbr_qmf(const sbr_tools_t *t);
// rate: of the output. frame: core samples, 1024 or 960
sbr_t *sbr_open(sbr_tools_t *t, int rate, unsigned channels, unsigned frame);
void sbr_close(sbr_t *s);
void sbr_restart(sbr_t *s);
// The payload behind the extension type, up to b->end. False if it is damaged.
// pair: take the data of parametric stereo.
bool sbr_read(sbr_t *s, bits_t *b, bool crc, bool pair);
bool sbr_paired(const sbr_t *s);            // Such data came.
// time: QMF_PAST samples of history, which move on, then the frame.
void sbr_prepare(sbr_t *s, unsigned channel, int32_t *time);
void sbr_bands(const sbr_t *s, unsigned channel, unsigned slot, cpx_t *band);       // All 64
void sbr_pair(sbr_t *s, unsigned slot, cpx_t *left, cpx_t *right);    // left: the bands of the one channel
void sbr_advance(sbr_t *s, unsigned channel);

#endif
