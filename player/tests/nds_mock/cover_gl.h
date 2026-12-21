// Only the 3D commands issued by flow.c. The host test checks bank switching,
// projected positions and texture use. It cannot establish DS raster timings.
#ifndef COVER_GL_H
#define COVER_GL_H
#include <stdint.h>
#include <stdbool.h>
typedef struct { uint16_t pixels[65536]; } mock_bank_t;
extern mock_bank_t mock_b, mock_d;
extern uint32_t GFX_TEX_FORMAT, GFX_COLOR, REG_BLDCNT, REG_DISPCNT;
extern unsigned mock_uploads, mock_draws, mock_flushes;
#define VRAM_B (mock_b.pixels)
#define VRAM_D (mock_d.pixels)
#define DEGREES_IN_CIRCLE 32768
#define floattof32(n) ((int)((n)*4096))
#define mulf32(x,y) ((int32_t)(((int64_t)(x)*(y))>>12))
#define RGB15(r,g,b) ((r)|((g)<<5)|((b)<<10))
#define POLY_ALPHA(a) ((uint32_t)(a)<<16)
#define POLY_ID(i) ((uint32_t)(i)<<24)
enum { VRAM_B_LCD=0, VRAM_D_LCD=0, VRAM_B_TEXTURE_SLOT0=1, VRAM_D_TEXTURE_SLOT1=2,
       GL_RGBA=7, TEXTURE_SIZE_64=3, GL_TEXTURE_2D=1, GL_ANTIALIAS=2, GL_BLEND=4,
       GL_PROJECTION=1, GL_MODELVIEW=2, GL_TRANS_MANUALSORT=1, DISPLAY_BG0_ACTIVE=256,
       BLEND_ALPHA=1, BLEND_SRC_BG0=2, BLEND_DST_BG1=4, BLEND_DST_BG2=8, BLEND_DST_BACKDROP=16,
       POLY_CULL_NONE=192, GL_QUADS=1 };
int sinLerp(int angle);
int cosLerp(int angle);
void glInit(void);
void vramSetBankB(int v);
void vramSetBankD(int v);
void glEnable(unsigned v);
void glClearColor(int r,int g,int b,int a);
void glClearPolyID(int id);
void glClearDepth(int v);
void glViewport(int x,int y,int x1,int y1);
void glMatrixMode(int m);
void glFrustumf32(int l,int r,int b,int t,int n,int f);
void glLoadIdentity(void);
void glPushMatrix(void);
void glPopMatrix(int n);
void glTranslatef32(int x,int y,int z);
void glRotateYi(int angle);
void glPolyFmt(uint32_t fmt);
void glBegin(int mode);
void glTexCoord2t16(int s,int t);
void glVertex3v16(int x,int y,int z);
void glEnd(void);
void glFlush(int mode);
void mock_compose(uint16_t *dst);
#endif
