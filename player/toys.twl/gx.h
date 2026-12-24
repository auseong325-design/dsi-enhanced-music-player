// The 3D side of the toys: positions in 20.12, parts as ready lists, a
// camera, and finding what the stylus touches. The 3D circuit is shared with
// the cover flow (flow.c): gx_open() takes it, the page gives it back.
#ifndef TOY_GX_H
#define TOY_GX_H

#include <stdbool.h>
#include <stdint.h>
#include <nds.h>

typedef struct { int32_t m[3][4]; } mt;
typedef struct { float m[9]; } rot_t;                       // a turn, row by row
typedef struct { uint32_t list; uint16_t polys, verts; } part_t;    // made by tools/toys

typedef struct { float r, half, heavy, tall; uint8_t soft; } box_form_t;    // its outline in the drawer (tools/toys/box.py)

extern const mt mt_one;
mt mt_mul(const mt *a, const mt *b);
mt mt_move(float x, float y, float z);
mt mt_turn(int axis, float degrees);                        // 0 x, 1 y, 2 z
mt mt_scale(float x, float y, float z);
mt mt_rot(const rot_t *r, float x, float y, float z);
rot_t rot_id(void);
rot_t rot_axis(int axis, float degrees);
rot_t rot_mul(const rot_t *a, const rot_t *b);
rot_t rot_rest(float x, float y);                          // seen a little from the side, but its lines of writing stay level: letters keep all their rows
void rot_spin(rot_t *r, const float w[3], float dt);        // by w: radians/s, axes of the picture
void rot_home(const rot_t *r, const rot_t *home, float out[3]);     // the turn that would bring r back

void gx_open(void);                     // the 3D circuit for the toys, dark at first
void gx_close(void);
void gx_show(bool on);                  // the 3D layer
// The lists, pictures (at most 128 KB, kept in main RAM until the next call
// returns) and palettes that gx_part() draws with.
void gx_skin(const void *lists, const void *tex, uint32_t tex_size, const void *pal, uint32_t pal_size);
// A 15-bit picture drawn while running, into the second bank at byte at.
// Only in the pause of the display: false = not now, try the next frame.
bool gx_live(uint32_t at, const uint16_t *pix, uint32_t bytes);

// The eye stands in front, a little above the middle, because the title
// strip covers the top of the picture. dist: from the eye to z = 0.
void gx_begin(float dist, float shift_x, float shift_y);
// Any other eye: look is the picture's space seen from it (it looks along -z).
void gx_look(const mt *look, float near, float far, float lift);
void gx_part(const mt *m, const part_t *p);
void gx_end(void);
bool gx_ready(void);                    // the last picture has been taken over by the display

// Another shine and glow for a material of a part: at = a number NAME_LIT
// of the generated header, the word of these two. The colour itself is a word
// or two before it: write that with gx_word (capsule.c, color_at). It stays
// until the toy is loaded again.
void gx_tint(uint32_t at, uint16_t rgb);
void gx_word(uint32_t at, uint32_t value);      // any other word of the lists (palette, plain colour)

// Shapes the program makes itself: gx_plain(), then gx_strip(...), nrm(), vtx(), gx_done().
// Positions reach 16 units either way.
enum { QUADS = 1, TRIANGLES = 0, TRIANGLE_STRIP = 2, QUAD_STRIP = 3 };
#define SOLID (3u | 2u << 6 | 31u << 16 | 1u << 13)         // both lights, front faces
#define BOTH (3u | 3u << 6 | 31u << 16 | 1u << 13)          // both lights, both faces
#define GLASSY(alpha, id) (3u | 3u << 6 | (uint32_t)(alpha) << 16 | (uint32_t)(id) << 24 | 1u << 13)
void gx_plain(const mt *m, uint32_t attr, uint16_t rgb, uint16_t glow);
// The same with a picture: format and palette words come from the generated header (NAME_TEX, NAME_TPAL).
void gx_image(const mt *m, uint32_t attr, uint16_t rgb, uint16_t glow, uint32_t format, uint32_t palette);

#ifndef MUSIC_UI_TEST
static inline void gx_strip(int kind) { GFX_BEGIN = kind; }
static inline void gx_done(void) { GFX_END = 0; }
static inline void vtx(float x, float y, float z)
{
    GFX_VERTEX16 = ((uint32_t)(int32_t)(x * 2048) & 0xFFFF) | (uint32_t)(int32_t)(y * 2048) << 16;
    GFX_VERTEX16 = (uint32_t)(int32_t)(z * 2048) & 0xFFFF;
}
// The same in 1/2048 units, for shapes with many points.
static inline void vtxi(int x, int y, int z) { GFX_VERTEX16 = ((uint32_t)x & 0xFFFF) | (uint32_t)y << 16; GFX_VERTEX16 = (uint32_t)z & 0xFFFF; }
static inline void nrm(float x, float y, float z)
{
    GFX_NORMAL = ((uint32_t)(int32_t)(x * 511) & 0x3FF) | ((uint32_t)(int32_t)(y * 511) & 0x3FF) << 10 | ((uint32_t)(int32_t)(z * 511) & 0x3FF) << 20;
}
static inline void nrmi(int x, int y, int z) { GFX_NORMAL = ((uint32_t)x & 0x3FF) | ((uint32_t)y & 0x3FF) << 10 | ((uint32_t)z & 0x3FF) << 20; }
static inline void texel(float u, float v) { GFX_TEX_COORD = ((uint32_t)(int32_t)(u * 16) & 0xFFFF) | (uint32_t)(int32_t)(v * 16) << 16; }
static inline void gx_color(uint16_t rgb, uint16_t glow)     // between two strips, without a new position
{
    uint32_t dim = ((rgb & 31) * 13 >> 5) | ((rgb >> 5 & 31) * 13 >> 5) << 5 | ((rgb >> 10 & 31) * 13 >> 5) << 10;
    GFX_DIFFUSE_AMBIENT = (rgb & 0x7FFF) | 0x8000 | dim << 16;
    GFX_SPECULAR_EMISSION = (uint32_t)glow << 16;
}
#else
static inline void gx_strip(int kind) { (void)kind; }
static inline void gx_done(void) {}
static inline void vtx(float x, float y, float z) { (void)x; (void)y; (void)z; }
static inline void vtxi(int x, int y, int z) { (void)x; (void)y; (void)z; }
static inline void nrm(float x, float y, float z) { (void)x; (void)y; (void)z; }
static inline void nrmi(int x, int y, int z) { (void)x; (void)y; (void)z; }
static inline void texel(float u, float v) { (void)u; (void)v; }
static inline void gx_color(uint16_t rgb, uint16_t glow) { (void)rgb; (void)glow; }
#endif

// Where the stylus meets the plane z = z0 of a thing standing at m. False
// when the plane is seen edge on or lies behind the eye.
bool gx_pick(const mt *m, int px, int py, float z0, float *x, float *y);
void gx_where(const mt *m, float x, float y, float z, float *px, float *py);
extern bool gx_count;                   // count what a picture holds; costs time
extern unsigned gx_polys, gx_verts;     // of the last picture then: at most 2048 and 6144

#endif
