// CELT's inverse MDCT on the player's own transform. Its factors have 31 bits, not 16,
// and every block works with all the headroom that its content leaves.
#include <stdlib.h>
#include "mdct.h"
#include "dsi_mdct.h"
#include "../../formats.twl/common/imdct.h"
#include "../helix/player_buffers.h"

enum {
    SIZES = 4,
    QUIET = 1 << 29,                    // The transform is exact below this sum
    LIMIT = 379625062                   // SIG_SAT * sqrt(1/2): no sum of two windowed values passes SIG_SAT
};

static imdct_t *transform[SIZES];       // 1920 >> shift
static unsigned users;
static void *fast;                      // Work area without cache misses

bool opus_mdct_open(void)
{
    if (!users)
        for (unsigned i = 0; i < SIZES; i++)
            if (!(transform[i] = imdct_open(1920 >> i)))
            {
                while (i--) free(transform[i]);
                return false;
            }
    users++;
    return true;
}

void opus_mdct_close(void)
{
    if (!users || --users) return;
    fast_give(fast);
    fast = NULL;
    for (unsigned i = 0; i < SIZES; i++) free(transform[i]), transform[i] = NULL;
}

void clt_mdct_backward_c(const mdct_lookup *l, kiss_fft_scalar *in, kiss_fft_scalar *OPUS_RESTRICT out,
                         const celt_coef *OPUS_RESTRICT window, int overlap, int shift, int stride, int arch)
{
    (void)arch;
    celt_assert(l->n == 1920 && shift < SIZES && transform[shift]);
    int n = l->n >> (shift + 1), wide = 0;
    if (!fast && (fast = fast_take(FAST_BYTES)))
        for (unsigned i = 0; i < SIZES; i++) imdct_move(transform[i], fast, FAST_BYTES);
    // No value inside the transform passes the sum of all inputs.
    opus_uint32 sum = 0;
    const opus_int32 *p = in;
    for (int i = n; i; i--, p += stride) sum += (opus_uint32)(*p ^ *p >> 31) >> 10;
    sum += n;
    for (; sum >> wide >= QUIET >> 10; wide++) {}
    if (wide)
        for (int i = 0; i < n; i++) in[i * stride] >>= wide;
    int up = 0;
    while (sum << up < QUIET >> 11) up++;
    out += overlap >> 1;
    imdct_part(transform[shift], in, stride, up, out);
    if (sum >= LIMIT >> 10)             // Only broken streams come here
        for (int i = 0; i < n; i++)
        {
            opus_int32 most = LIMIT >> wide, v = out[i];
            out[i] = (v > most ? most : v < -most ? -most : v) << wide;
        }
    // The window mirrors both sides: time domain aliasing cancels.
    opus_int32 *a = out - (overlap >> 1), *b = out + (overlap >> 1) - 1;
    const celt_coef *rise = window, *fall = window + overlap - 1;
    for (int i = overlap >> 1; i; i--)
    {
        opus_int32 x = *b, y = *a, r = *rise++, f = *fall--;
        *a++ = SHL32(SUB32(MULT16_32_Q16(f, y), MULT16_32_Q16(r, x)), 1);
        *b-- = SHL32(MAC16_32_Q16(MULT16_32_Q16(r, y), f, x), 1);
    }
}
