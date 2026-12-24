#include <string.h>
#include "phone_strap.h"

static inline int32_t mul(int32_t a, int32_t b) { return (int32_t)((int64_t)a * b >> 16); }

void beads_reset(beads_t *s, const int32_t at[3], int32_t link)
{
    for (int i = 0; i < BEADS_N; i++)
        for (int k = 0; k < 3; k++) s->p[i][k] = s->q[i][k] = at[k] - (k == 1 ? link * i : 0);
}

int beads_step(beads_t *s, const int32_t at[3], int32_t link)
{
    enum { FASTEST = BEAD_ONE * 8 / 10, FALL = 700 * BEAD_ONE / 120 / 120 };
    for (int i = 1; i < BEADS_N; i++)
    {
        for (int k = 0; k < 3; k++)
        {
            int32_t d = s->p[i][k] - s->q[i][k];
            d -= d >> 6;                                    // the air
            d = d > FASTEST ? FASTEST : d < -FASTEST ? -FASTEST : d;
            s->q[i][k] = s->p[i][k];
            s->p[i][k] += d;
        }
        s->p[i][1] -= FALL;
    }
    memcpy(s->p[0], at, sizeof(s->p[0]));
    const int32_t want = mul(link, link);
    for (int t = 0; t < 3; t++)
        for (int i = 1; i < BEADS_N; i++)
        {
            int32_t d[3];
            int64_t far = 0;
            for (int k = 0; k < 3; k++) { d[k] = s->p[i][k] - s->p[i - 1][k]; far += (int64_t)d[k] * d[k]; }
            far >>= 16;
            const int32_t n = far > 7 * BEAD_ONE ? 7 * BEAD_ONE : (int32_t)far;
            // (n2 - L2) / (n2 + L2) is what is too long, without a square root; exact when it fits.
            const int32_t e = (n - want) * 4096 / (n + want + 1);
            for (int k = 0; k < 3; k++)
            {
                const int32_t by = (int32_t)((int64_t)d[k] * e >> 12);
                if (i == 1) s->p[i][k] -= by;
                else { s->p[i - 1][k] += by / 2; s->p[i][k] -= by - by / 2; }
            }
        }
    memcpy(s->p[0], at, sizeof(s->p[0]));
    int32_t fast = 0;
    for (int i = 2; i < BEADS_N; i++)
    {
        int32_t n = 0;
        for (int k = 0; k < 3; k++)
        {
            const int32_t d = (s->p[i][k] - s->q[i][k]) - (s->p[i - 1][k] - s->q[i - 1][k]);
            n += d < 0 ? -d : d;
        }
        if (n > fast) fast = n;
    }
    return (fast >> 4) * 120 >> 12;
}
