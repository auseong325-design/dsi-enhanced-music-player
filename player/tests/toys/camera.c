// The strap of the camera on a PC: it keeps its length, stays out of the body and comes to rest.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phys_camera.c"

static double turn[9];
static void rot(double ax, double ay, double az)
{
    const double a = cos(ax), b = sin(ax), c = cos(ay), d = sin(ay), e = cos(az), f = sin(az);
    const double r[9] = {c * e, -c * f, d, a * f + b * d * e, a * e - b * d * f, -b * c, b * f - a * d * e, b * e + a * d * f, a * c};
    memcpy(turn, r, sizeof(turn));
}

int main(void)
{
    const int32_t half[3] = {(int32_t)(5.45 * 4096), (int32_t)(2.75 * 4096), (int32_t)(1.3 * 4096)};
    const double tie[2][3] = {{5.61, 2.18, 0}, {5.61, 1.62, 0}};
    cord_t c;
    double worst = 0, wild_worst = 0, deepest = 0, still = 0, loudest = 0;
    int knocks = 0;
    srand(5);
    for (int run = 0; run < 40; run++)
    {
        double ax = .4, ay = -.2, az = 0, wx = 0, wy = 0, wz = 0, x = 0, y = 0;
        int32_t m[3][4], a[3], b[3];
        for (int i = 0; i < 1200; i++)
        {
            const int wild = i < 800;
            if (wild && !(i % 40)) { wx = (rand() % 200 - 100) * .0008; wy = (rand() % 200 - 100) * .0012; wz = (rand() % 200 - 100) * .0006; }
            if (!wild) wx = wy = wz = 0;
            ax += wx; ay += wy; az += wz;
            if (wild) { x = sin(i * .11 + run) * .6; y = sin(i * .17) * .4; }
            rot(ax, ay, az);
            const double at[3] = {x, y, 0};
            for (int r = 0; r < 3; r++)
            {
                for (int k = 0; k < 3; k++) m[r][k] = (int32_t)lrint(turn[r * 3 + k] * 4096);
                m[r][3] = (int32_t)lrint(at[r] * 4096);
                a[r] = (int32_t)lrint((turn[r * 3] * tie[0][0] + turn[r * 3 + 1] * tie[0][1] + turn[r * 3 + 2] * tie[0][2] + at[r]) * 4096);
                b[r] = (int32_t)lrint((turn[r * 3] * tie[1][0] + turn[r * 3 + 1] * tie[1][1] + turn[r * 3 + 2] * tie[1][2] + at[r]) * 4096);
            }
            if (!i) cord_reset(&c, a, b);
            const int32_t hard = cord_step(&c, a, b, (const int32_t (*)[4])m, half);
            if (hard > 300) knocks++;
            if (hard / 4096. > loudest) loudest = hard / 4096.;
            double move = 0;
            for (int k = 0; k < CORD - 1; k++)
            {
                double d = 0;
                for (int r = 0; r < 3; r++) { const double e = (c.p[k + 1][r] - c.p[k][r]) / 4096.; d += e * e; }
                d = sqrt(d) / .42;
                if (i > 60 && fabs(d - 1) > wild_worst) wild_worst = fabs(d - 1);
                if (i > 1000 && fabs(d - 1) > worst) worst = fabs(d - 1);
            }
            for (int k = 1; k < CORD - 1; k++)
            {
                double in = 1e9;
                for (int q = 0; q < 3; q++)
                {
                    double l = 0;
                    for (int r = 0; r < 3; r++) l += (c.p[k][r] / 4096. - at[r]) * turn[r * 3 + q];
                    const double e = half[q] / 4096. - fabs(l);
                    if (e < in) in = e;
                }
                if (in > deepest) deepest = in;
                for (int r = 0; r < 3; r++) move += fabs((c.p[k][r] - c.q[k][r]) / 4096.);
            }
            if (i == 1199 && move > still) still = move;
        }
    }
    const int ok = worst < .3 && wild_worst < 3 && deepest < .02 && still < .12;
    printf("camera %s: the cord stretches by %.0f %% at rest, %.0f %% while it is whirled about, is %.3f units inside the body, moves %.4f at rest, %d knocks, the hardest %.2f\n",
           ok ? "ok" : "BAD", worst * 100, wild_worst * 100, deepest, still, knocks, loudest);
    return !ok;
}
