// The picture before the pretended camera: a cat with headphones at the sea
// in the evening. Any size; it moves with the frame number.
#include <math.h>
#include <stdint.h>
static double scene_in(double x, double y, double cx, double cy, double rx, double ry)
{
    const double a = (x - cx) / rx, b = (y - cy) / ry;
    return a * a + b * b;
}
static int scene_tri(double x, double y, double ax, double ay, double bx, double by, double cx, double cy)
{
    const double a = (bx - ax) * (y - ay) - (by - ay) * (x - ax), b = (cx - bx) * (y - by) - (cy - by) * (x - bx),
                 c = (ax - cx) * (y - cy) - (ay - cy) * (x - cx);
    return (a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0);
}
static void scene(uint8_t *c, int px, int py, int w, int h, unsigned frame, int which)
{
    const double x = (px + .5) * 100 / w, y = (py + .5) * 75 / h, t = frame * .12;
    double r, g, b;
    // Sky from violet to orange, the sea below.
    const double k = y / 45;
    r = 70 + 175 * k; g = 52 + 96 * k * k; b = 110 + 10 * k;
    if (scene_in(x, y, 78, 13, 6, 6) < 1) { r = 255; g = 236; b = 178; }
    for (int i = 0; i < 9; i++) if (scene_in(x, y, (i * 37 + 11) % 97, (i * 23 + 5) % 26, .4, .4) < 1) r = g = b = 240;
    if (y > 45)
    {
        const double d = (y - 45) / 30, wave = sin(y * 5.1 + sin(x * .4 + t) * 1.2);
        r = 78 - 30 * d; g = 62 - 14 * d; b = 124 - 26 * d;
        if (wave > .82) { r += 90 - 60 * d; g += 60 - 40 * d; b += 40; }
    }
    // The lighthouse on its rock.
    if (y > 41 && y < 50 && fabs(x - 82) < 9 - (50 - y) * .6) { r = 52; g = 40; b = 62; }
    if (y > 20 && y < 43 && fabs(x - 82) < 2.6 + (y - 20) * .06) { const int red = (int)((y - 20) / 4.6) & 1; r = red ? 214 : 246; g = red ? 60 : 240; b = red ? 66 : 232; }
    if (y > 15.5 && y <= 20 && fabs(x - 82) < 2.4) { r = 255; g = 226; b = 120; }
    if (y > 13 && y <= 15.5 && fabs(x - 82) < 3.2 - (15.5 - y)) { r = 60; g = 44; b = 70; }
    // The cat.
    static const double fur[3][3] = {{246, 196, 104}, {244, 240, 232}, {150, 128, 116}};
    const double *f = fur[(which + frame / 40) % 3];
    const double cx = 38 + 2.5 * sin(t), cy = 44 + 1.5 * sin(t * 1.7), wink = sin(t * .9) > .9;
    const int ear = scene_tri(x, y, cx - 18, cy - 5, cx - 15, cy - 24, cx - 3, cy - 13) || scene_tri(x, y, cx + 18, cy - 5, cx + 15, cy - 24, cx + 3, cy - 13);
    const int in = scene_tri(x, y, cx - 14, cy - 10, cx - 13.5, cy - 19, cx - 7, cy - 13) || scene_tri(x, y, cx + 14, cy - 10, cx + 13.5, cy - 19, cx + 7, cy - 13);
    const double head = scene_in(x, y, cx, cy, 19, 15.5), body = scene_in(x, y, cx, cy + 32, 21, 24);
    if (body < 1 || ear || head < 1) { r = f[0]; g = f[1]; b = f[2]; }
    if ((body < 1 && body > .9) || (head < 1 && head > .9)) { r *= .72; g *= .66; b *= .66; }
    if (in) { r = 250; g = 170; b = 180; }
    const double band = scene_in(x, y, cx, cy - 2, 21.5, 19.5);
    if (y < cy - 6 && band < 1.02 && band > .84) { r = 214; g = 48; b = 62; }
    if (scene_in(x, y, cx - 20, cy, 4.6, 8) < 1 || scene_in(x, y, cx + 20, cy, 4.6, 8) < 1) { r = 220; g = 52; b = 64; }
    if (scene_in(x, y, cx - 21, cy - 2, 1.6, 3.4) < 1) { r = 255; g = 150; b = 150; }
    for (int s = -1; s <= 1; s += 2)
    {
        if (wink && s > 0) { if (fabs(x - cx - 7) < 2.6 && fabs(y - cy - 1 + fabs(x - cx - 7) * .3) < .7) r = 40, g = 30, b = 40; }
        else if (scene_in(x, y, cx + 7 * s, cy, 2, 2.7) < 1) { r = 40; g = 30; b = 40; if (scene_in(x, y, cx + 7 * s - .7, cy - 1, .7, .8) < 1) r = g = b = 255; }
        if (scene_in(x, y, cx + 12 * s, cy + 5.5, 2.6, 1.5) < 1) { r = 250; g = 150; b = 150; }
        if (fabs(scene_in(x, y, cx + 2 * s, cy + 5.6, 2, 2) - 1) < .45 && y > cy + 5.6) { r = 70; g = 46; b = 50; }
    }
    if (scene_in(x, y, cx, cy + 4.6, 1.4, 1) < 1) { r = 226; g = 92; b = 104; }
    c[0] = r < 0 ? 0 : r > 255 ? 255 : r; c[1] = g < 0 ? 0 : g > 255 ? 255 : g; c[2] = b < 0 ? 0 : b > 255 ? 255 : b;
}
