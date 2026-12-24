// The filter banks of spectral band replication: 32 complex bands from the core,
// 64 to the output. Data of 32 bits by factors of 16, which the ARM9 multiplies in one
// cycle: errors stay 90 dB below the signal.
#ifndef QMF_H__
#define QMF_H__

#define QMF_PAST 288            // Samples of history of the analysis
#define QMF_ROWS 9              // Rows of history of the synthesis
#define QMF_WIDTH 68            // Distance of rows. Not a power of two for the sake of the data cache

#ifndef __ASSEMBLER__
#include "../common/cpx.h"

// Pairs of factors, the first in the low half. Rotations are cosine and sine, negated so
// that 1 fits. qmf_arm.s relies on the order.
typedef struct {
    uint32_t window[64][5];
    uint32_t fold[32][6];               // Window of the analysis and the first rotation
    uint32_t enter[17][5];              // Synthesis: 16 * index, or -1 at the end, and four rotations
    uint32_t turn[64], leave[32];       // Last rotations
    uint32_t pass4[4][3], pass16[16][3], pass8[8][3];
} qmf_t;

void qmf_open(qmf_t *q);
// t: QMF_PAST samples of history and 32 new ones. w: 32 bands, 1/64 of the scale of the
// standard.
void qmf_analyse(const qmf_t *q, const int32_t *t, cpx_t *w);
// 64 bands to one row for the window.
void qmf_transform(const qmf_t *q, const cpx_t *bands, cpx_t *row);
// row: the first of QMF_ROWS old rows and count new ones behind them. Writes 64
// samples per row in the format of the core, clipped at 2^26 and 32 times as high.
void qmf_window(const qmf_t *q, const cpx_t *row, unsigned count, int32_t *out, unsigned stride);
#endif

#endif
