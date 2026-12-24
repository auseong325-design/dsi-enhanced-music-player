#include <string.h>
#include "phys_camera.h"
#ifdef __arm__                                          // long products: the short instructions have none
#pragma GCC target("arm")
#pragma GCC optimize("O2")
#endif

#define ONE 4096
#define LINK 1720                       // .42 units: a loop of 5 units, about 11 cm of doubled cord
#define FALL 140                        // units a step and step; light, so it is slow
#define PASSES 6

static inline int32_t mul(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 12); }

void cord_reset(cord_t *c, const int32_t a[3], const int32_t b[3])
{
    for (int i = 0; i < CORD; i++)
    {
        const int down = i < CORD / 2 ? i : CORD - 1 - i;
        for (int k = 0; k < 3; k++) c->p[i][k] = a[k] + (b[k] - a[k]) * i / (CORD - 1);
        c->p[i][0] += (i && i < CORD - 1) * 600;
        c->p[i][1] -= down * LINK * 7 / 8;
        c->p[i][2] += i * 40;
    }
    memcpy(c->q, c->p, sizeof(c->q));
}

// Out of the body, the shortest way.
static int32_t push_out(cord_t *c, const int32_t m[3][4], const int32_t half[3])
{
    int32_t hard = 0;
    for (int i = 1; i < CORD - 1; i++)
    {
        int32_t d[3], l[3];
        for (int k = 0; k < 3; k++) d[k] = c->p[i][k] - m[k][3];
        int best = -1;
        int32_t deep = 1 << 30;
        for (int k = 0; k < 3; k++)
        {
            l[k] = mul(d[0], m[0][k]) + mul(d[1], m[1][k]) + mul(d[2], m[2][k]);
            const int32_t in = half[k] - (l[k] < 0 ? -l[k] : l[k]);
            if (in <= 0) { best = -1; break; }
            if (in < deep) { deep = in; best = k; }
        }
        if (best < 0) continue;
        const int32_t out = l[best] < 0 ? -deep : deep;
        int32_t v = 0;
        for (int k = 0; k < 3; k++) v += mul(c->p[i][k] - c->q[i][k], m[k][best]);
        for (int k = 0; k < 3; k++)
        {
            // It gives no spring back and rubs on the card: only a part of the way along it stays.
            const int32_t along = c->p[i][k] - c->q[i][k] - mul(v, m[k][best]);
            c->p[i][k] += mul(m[k][best], out);
            c->q[i][k] = c->p[i][k] - along / 2;
        }
        if (v < 0) v = -v;
        if (v > hard) hard = v;
    }
    return hard;
}

int32_t cord_step(cord_t *c, const int32_t a[3], const int32_t b[3], const int32_t m[3][4], const int32_t half[3])
{
    for (int i = 1; i < CORD - 1; i++)
        for (int k = 0; k < 3; k++)
        {
            int32_t v = c->p[i][k] - c->q[i][k];
            v -= v / (v > 60 || v < -60 ? 14 : 4);          // the air, and the stiffness of the cord when it is slow
            if (v > 3200) v = 3200;
            if (v < -3200) v = -3200;
            c->q[i][k] = c->p[i][k];
            c->p[i][k] += v - (k == 1 ? FALL : k == 2 ? FALL / 8 : 0);
        }
    memcpy(c->p[0], a, sizeof(c->p[0]));
    memcpy(c->p[CORD - 1], b, sizeof(c->p[0]));
    int32_t hard = 0;
    for (int pass = 0; pass < PASSES; pass++)
    {
        for (int j = 0; j < CORD - 1; j++)
        {
            const int i = pass & 1 ? CORD - 2 - j : j;      // from one end, then from the other
            int32_t *s = c->p[i], *t = c->p[i + 1], d[3];
            int64_t far = 0;
            for (int k = 0; k < 3; k++) { d[k] = t[k] - s[k]; far += (int64_t)d[k] * d[k]; }
            // Half of 1 - LINK / length, without a root: exact at the right length.
            const int64_t l2 = (int64_t)LINK * LINK;
            const uint32_t sum = far > 60 * l2 ? (uint32_t)(61 * l2 >> 12) : (uint32_t)((far + l2) >> 12);
            const int32_t w = ONE / 2 - (int32_t)((uint32_t)l2 / sum);          // 20.12, -.5 .. .5
            const int fixed_s = i == 0, fixed_t = i == CORD - 2;
            for (int k = 0; k < 3; k++)
            {
                const int32_t e = mul(d[k], w);
                if (!fixed_s) s[k] += fixed_t ? 2 * e : e;
                if (!fixed_t) t[k] -= fixed_s ? 2 * e : e;
            }
        }
        if (pass == PASSES / 2 || pass == PASSES - 1)
        {
            const int32_t v = push_out(c, m, half);
            if (v > hard) hard = v;
        }
    }
    return hard;
}
