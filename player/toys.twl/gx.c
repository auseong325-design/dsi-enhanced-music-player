#include <math.h>
#include <string.h>
#include "gx.h"

#define F(v) ((int32_t)((v) * 4096.f))
const mt mt_one = {{{4096, 0, 0, 0}, {0, 4096, 0, 0}, {0, 0, 4096, 0}}};

mt mt_mul(const mt *a, const mt *b)
{
    mt o;
    for (int r = 0; r < 3; r++)
    {
        const int32_t x = a->m[r][0], y = a->m[r][1], z = a->m[r][2];
        for (int c = 0; c < 4; c++)
            o.m[r][c] = (int32_t)(((int64_t)x * b->m[0][c] + (int64_t)y * b->m[1][c] + (int64_t)z * b->m[2][c]) >> 12);
        o.m[r][3] += a->m[r][3];
    }
    return o;
}

mt mt_move(float x, float y, float z) { mt o = mt_one; o.m[0][3] = F(x); o.m[1][3] = F(y); o.m[2][3] = F(z); return o; }
mt mt_scale(float x, float y, float z) { mt o = {{{0}}}; o.m[0][0] = F(x); o.m[1][1] = F(y); o.m[2][2] = F(z); return o; }

mt mt_turn(int axis, float degrees)
{
    const int a = (int)(degrees * (32768.f / 360)) & 32767, c = cosLerp(a), s = sinLerp(a);
    const int i = axis == 0 ? 1 : axis == 1 ? 2 : 0, j = axis == 0 ? 2 : axis == 1 ? 0 : 1;
    mt o = mt_one;
    o.m[i][i] = o.m[j][j] = c;
    o.m[i][j] = -s;
    o.m[j][i] = s;
    return o;
}

mt mt_rot(const rot_t *r, float x, float y, float z)
{
    mt o;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) o.m[i][j] = F(r->m[i * 3 + j]);
    o.m[0][3] = F(x); o.m[1][3] = F(y); o.m[2][3] = F(z);
    return o;
}

rot_t rot_id(void) { return (rot_t){{1, 0, 0, 0, 1, 0, 0, 0, 1}}; }

rot_t rot_axis(int axis, float degrees)
{
    const float a = degrees * (3.14159265f / 180), c = cosf(a), s = sinf(a);
    const int i = axis == 0 ? 1 : axis == 1 ? 2 : 0, j = axis == 0 ? 2 : axis == 1 ? 0 : 1;
    rot_t o = rot_id();
    o.m[i * 3 + i] = o.m[j * 3 + j] = c;
    o.m[i * 3 + j] = -s;
    o.m[j * 3 + i] = s;
    return o;
}

rot_t rot_mul(const rot_t *a, const rot_t *b)
{
    rot_t o;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            o.m[i * 3 + j] = a->m[i * 3] * b->m[j] + a->m[i * 3 + 1] * b->m[3 + j] + a->m[i * 3 + 2] * b->m[6 + j];
    return o;
}

rot_t rot_rest(float x, float y)
{
    rot_t a = rot_axis(0, x), b = rot_axis(1, y);
    a = rot_mul(&a, &b);
    b = rot_axis(2, -atan2f(a.m[3], a.m[4]) * 57.29578f);
    return rot_mul(&a, &b);
}

void rot_spin(rot_t *r, const float w[3], float dt)
{
    const float x = w[0] * dt, y = w[1] * dt, z = w[2] * dt;
    float *m = r->m;
    if (x * x + y * y + z * z < 1e-12f) return;
    for (int c = 0; c < 3; c++)
    {
        const float a = m[c], b = m[3 + c], d = m[6 + c];
        m[c] = a + y * d - z * b;
        m[3 + c] = b + z * a - x * d;
        m[6 + c] = d + x * b - y * a;
    }
    // Keep it a turn: straighten the rows.
    float n = 1.5f - .5f * (m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    for (int i = 0; i < 3; i++) m[i] *= n;
    const float k = m[0] * m[3] + m[1] * m[4] + m[2] * m[5];
    for (int i = 0; i < 3; i++) m[3 + i] -= k * m[i];
    n = 1.5f - .5f * (m[3] * m[3] + m[4] * m[4] + m[5] * m[5]);
    for (int i = 0; i < 3; i++) m[3 + i] *= n;
    m[6] = m[1] * m[5] - m[2] * m[4];
    m[7] = m[2] * m[3] - m[0] * m[5];
    m[8] = m[0] * m[4] - m[1] * m[3];
}

void rot_home(const rot_t *r, const rot_t *home, float out[3])
{
    // e = home * r^T; its skew part is the axis times the sine.
    float e[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            e[i * 3 + j] = home->m[i * 3] * r->m[j * 3] + home->m[i * 3 + 1] * r->m[j * 3 + 1] + home->m[i * 3 + 2] * r->m[j * 3 + 2];
    out[0] = (e[7] - e[5]) * .5f;
    out[1] = (e[2] - e[6]) * .5f;
    out[2] = (e[3] - e[1]) * .5f;
    const float c = (e[0] + e[4] + e[8] - 1) * .5f;
    if (c >= 0) return;
    // More than a quarter turn away: full speed, any axis if exactly opposite.
    const float s = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (s < .05f) { out[0] = 0; out[1] = 1; out[2] = 0; return; }
    for (int i = 0; i < 3; i++) out[i] *= (2 - s) / s;
}

// ---------------------------------------------------------------------------
// The camera

static float near_ = 10, half_ = 2.3f, lift_;               // half height of the near plane
static mt view;
static uint32_t *list_ram;
unsigned gx_polys, gx_verts;

static void ray(int px, int py, float d[3])
{
    const float t = half_ / near_;
    d[0] = ((px + .5f) / 128 - 1) * t * 4 / 3;
    d[1] = ((1 - (py + .5f) / 96) + lift_) * t;
    d[2] = -1;
}

bool gx_pick(const mt *m, int px, int py, float z0, float *x, float *y)
{
    const mt mv = mt_mul(&view, m);
    float d[3], o[3], l[3];
    ray(px, py, d);
    for (int c = 0; c < 3; c++)
    {
        o[c] = l[c] = 0;
        for (int r = 0; r < 3; r++)
        {
            const float v = mv.m[r][c] / 4096.f;
            o[c] -= v * (mv.m[r][3] / 4096.f);
            l[c] += v * d[r];
        }
    }
    if (fabsf(l[2]) < .06f) return false;
    const float t = (z0 - o[2]) / l[2];
    *x = o[0] + l[0] * t;
    *y = o[1] + l[1] * t;
    return t > 0;
}

void gx_where(const mt *m, float x, float y, float z, float *px, float *py)
{
    const mt mv = mt_mul(&view, m);
    float v[3];
    for (int r = 0; r < 3; r++) v[r] = (mv.m[r][0] * x + mv.m[r][1] * y + mv.m[r][2] * z + mv.m[r][3]) / 4096.f;
    const float t = half_ / near_, w = v[2] < -.1f ? -v[2] : .1f;
    *px = 128 + v[0] / w / (t * 4 / 3) * 128;
    *py = 96 - (v[1] / w / t - lift_) * 96;
}

void gx_begin(float dist, float shift_x, float shift_y)
{
    const mt look = mt_move(shift_x, shift_y, -dist);
    gx_look(&look, dist - 11 < 1.5f ? 1.5f : dist - 11, dist + 13, .12f);
}

void gx_word(uint32_t at, uint32_t value) { if (list_ram) list_ram[at] = value; }
void gx_tint(uint32_t at, uint16_t rgb)
{
    const uint32_t dim = ((rgb & 31) * 14 >> 5) | ((rgb >> 5 & 31) * 14 >> 5) << 5 | ((rgb >> 10 & 31) * 14 >> 5) << 10;
    gx_word(at, (rgb & 0x7FFF) | 0x8000 | dim << 16);
}

#ifndef MUSIC_UI_TEST
static bool open_;

void gx_look(const mt *look, float near, float far, float lift)
{
    near_ = near;
    half_ = near * .2309f;                                  // 26 degrees high
    lift_ = lift;
    m4x4 p;
    memset(&p, 0, sizeof(p));
    p.m[0] = F(near / (half_ * 4 / 3));
    p.m[5] = F(near / half_);
    p.m[9] = F(lift);
    p.m[10] = F(-(far + near) / (far - near));
    p.m[11] = -4096;
    p.m[14] = F(-2 * far * near / (far - near));
    glMatrixMode(GL_PROJECTION);
    glLoadMatrix4x4(&p);
    view = *look;
    glMatrixMode(GL_MODELVIEW);
}

void gx_open(void)
{
    // glInit() has been called once, by the cover flow.
    glEnable(GL_TEXTURE_2D | GL_ANTIALIAS | GL_BLEND);
    glClearColor(0, 0, 0, 0);
    glClearPolyID(63);
    glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);
    uint32_t table[32];
    for (int i = 0; i < 128; i++)
    {
        float v = i / 127.f;
        v = v * v * v * v * v * 255;
        ((uint8_t *)table)[i] = (uint8_t)v;
    }
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    static const float dir[2][3] = {{-.45f, -.75f, -.6f}, {.8f, .1f, -.45f}};
    static const uint16_t col[2] = {RGB15(28, 27, 26), RGB15(7, 8, 11)};
    for (int i = 0; i < 2; i++)
    {
        const float n = 511 / sqrtf(dir[i][0] * dir[i][0] + dir[i][1] * dir[i][1] + dir[i][2] * dir[i][2]);
        uint32_t v = 0;
        for (int k = 0; k < 3; k++) v |= ((uint32_t)(int32_t)(dir[i][k] * n) & 0x3FF) << (10 * k);
        GFX_LIGHT_VECTOR = v | (uint32_t)i << 30;
        GFX_LIGHT_COLOR = col[i] | (uint32_t)i << 30;
    }
    for (int i = 0; i < 32; i++) GFX_SHININESS = table[i];
    // Nothing of a toy is drawn over the title strip.
    windowEnable(WINDOW_0);
    windowSetBounds(WINDOW_0, 0, 0, 255, 22);
    WIN_IN = 0x3E;
    WIN_OUT = 0x3F;
    open_ = true;
}

void gx_close(void)
{
    if (!open_) return;
    gx_show(false);
    windowDisable(WINDOW_0);
    WIN_IN = WIN_OUT = 0x3F;
    vramSetBankE(VRAM_E_LCD);
    list_ram = NULL;
    open_ = false;
}

void gx_show(bool on)
{
    if (on) REG_DISPCNT |= DISPLAY_BG0_ACTIVE;
    else REG_DISPCNT &= ~DISPLAY_BG0_ACTIVE;
}

static void copy(void *to, const void *from, uint32_t bytes)
{
    if (!bytes) return;
    DC_FlushRange(from, bytes);
    dmaCopyWords(3, from, to, (bytes + 3) & ~3u);
}

void gx_skin(const void *lists, const void *tex, uint32_t tex_size, const void *pal, uint32_t pal_size)
{
    list_ram = (uint32_t *)lists;
    vramSetBankB(VRAM_B_LCD);
    vramSetBankD(VRAM_D_LCD);
    vramSetBankE(VRAM_E_LCD);
    copy(VRAM_B, tex, tex_size);
    copy(VRAM_E, pal, pal_size);
    dmaFillWords(0, VRAM_D, 131072);
    vramSetBankB(VRAM_B_TEXTURE_SLOT0);
    vramSetBankD(VRAM_D_TEXTURE_SLOT1);
    vramSetBankE(VRAM_E_TEX_PALETTE);
}

bool gx_live(uint32_t at, const uint16_t *pix, uint32_t bytes)
{
    // The pause begins at line 192, and from line 214 on the circuit fetches pictures for the
    // next one: this bank must be back by then. About 2 KB pass in a line. Rather one torn
    // picture than none for long.
    static int refused;
    const int line = REG_VCOUNT;
    if ((line < 192 || line > 213 - (int)(bytes >> 11)) && ++refused < 12) return false;
    refused = 0;
    vramSetBankD(VRAM_D_LCD);
    copy((uint8_t *)VRAM_D + at, pix, bytes);
    vramSetBankD(VRAM_D_TEXTURE_SLOT1);
    return true;
}

static void place(const mt *mv)
{
    MATRIX_CONTROL = GL_MODELVIEW;
    for (int c = 0; c < 4; c++) for (int r = 0; r < 3; r++) MATRIX_LOAD4x3 = mv->m[r][c];
    MATRIX_CONTROL = GL_POSITION;                           // the points are kept halved
    for (int c = 0; c < 4; c++) for (int r = 0; r < 3; r++) MATRIX_LOAD4x3 = c == 3 ? mv->m[r][c] : mv->m[r][c] * 2;
}

void gx_part(const mt *m, const part_t *p)
{
    if (!list_ram) return;
    const mt mv = mt_mul(&view, m);
    place(&mv);
    MATRIX_CONTROL = GL_TEXTURE;                            // the window mirrored in shiny plastic turns with it
    for (int c = 0; c < 4; c++)
    {
        MATRIX_LOAD4x4 = c < 3 ? mv.m[0][c] * 496 : 0;
        MATRIX_LOAD4x4 = c < 3 ? -mv.m[1][c] * 496 : 0;
        MATRIX_LOAD4x4 = c == 2 ? 4096 : 0;
        MATRIX_LOAD4x4 = c == 3 ? 4096 : 0;
    }
    MATRIX_CONTROL = GL_MODELVIEW;
    glCallList((const uint8_t *)list_ram + p->list);
}

void gx_image(const mt *m, uint32_t attr, uint16_t rgb, uint16_t glow, uint32_t format, uint32_t palette)
{
    const mt mv = mt_mul(&view, m);
    place(&mv);
    MATRIX_CONTROL = GL_MODELVIEW;
    GFX_POLY_FORMAT = attr;
    GFX_TEX_FORMAT = format;
    GFX_PAL_FORMAT = palette;
    gx_color(rgb, glow);
}

void gx_plain(const mt *m, uint32_t attr, uint16_t rgb, uint16_t glow) { gx_image(m, attr, rgb, glow, 0, 0); }

bool gx_count;
void gx_end(void)
{
    if (gx_count)                                           // for tests: waits until everything has arrived
    {
        while (GFX_BUSY);
        gx_polys = GFX_POLYGON_RAM_USAGE;
        gx_verts = GFX_VERTEX_RAM_USAGE;
    }
    glFlush(GL_TRANS_MANUALSORT);
}

bool gx_ready(void) { return !GFX_BUSY; }
#else
void gx_look(const mt *look, float near, float far, float lift) { (void)far; near_ = near; half_ = near * .2309f; lift_ = lift; view = *look; }
void gx_open(void) {}
void gx_close(void) { list_ram = NULL; }
void gx_show(bool on) { (void)on; }
void gx_skin(const void *lists, const void *tex, uint32_t tex_size, const void *pal, uint32_t pal_size) { (void)tex; (void)tex_size; (void)pal; (void)pal_size; list_ram = (uint32_t *)lists; }
bool gx_live(uint32_t at, const uint16_t *pix, uint32_t bytes) { (void)at; (void)pix; (void)bytes; return true; }
void gx_part(const mt *m, const part_t *p) { (void)m; (void)p; }
void gx_image(const mt *m, uint32_t attr, uint16_t rgb, uint16_t glow, uint32_t format, uint32_t palette) { (void)m; (void)attr; (void)rgb; (void)glow; (void)format; (void)palette; }
void gx_plain(const mt *m, uint32_t attr, uint16_t rgb, uint16_t glow) { (void)m; (void)attr; (void)rgb; (void)glow; }
void gx_end(void) {}
bool gx_ready(void) { return true; }
#endif
