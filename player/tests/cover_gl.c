// Host projection of the actual vertical quads emitted by flow.c.
// No emulation of clipping outside those quads, edge AA, timing or DS depth.
#include "nds_mock/cover_gl.h"
#include <assert.h>
#include <math.h>
#include <string.h>

typedef struct { double x,y,z,cos,sin; } transform_t;
typedef struct { double x,y,depth,s,t; } vertex_t;
typedef struct { vertex_t v[4]; uint32_t tex, tint, alpha; } quad_t;

mock_bank_t mock_b, mock_d;
uint32_t GFX_TEX_FORMAT, GFX_COLOR, REG_BLDCNT, REG_DISPCNT;
unsigned mock_uploads, mock_draws, mock_flushes;
static transform_t tx,saved;
static int bank_b,bank_d,mode,depth,vertices;
static double left,right,bottom,top,near_plane,s,t;
static unsigned alpha, count;
static quad_t quads[100];

int sinLerp(int angle) { return (int)round(4096*sin(angle*2*M_PI/DEGREES_IN_CIRCLE)); }
int cosLerp(int angle) { return (int)round(4096*cos(angle*2*M_PI/DEGREES_IN_CIRCLE)); }
void glInit(void) { assert(bank_b==1 && bank_d==2); }
void vramSetBankB(int v) {
    assert(v==0 || v==1);
    if (!v) { assert(bank_b==1); mock_uploads++; }
    bank_b=v;
}
void vramSetBankD(int v) {
    assert(v==0 || v==2);
    if (!v) { assert(bank_d==2); mock_uploads++; }
    bank_d=v;
}
void glEnable(unsigned v) { assert(v==7); }
void glClearColor(int r,int g,int b,int a) { assert(!a); }
void glClearPolyID(int id) { assert(id==63); }
void glClearDepth(int v) { assert(v==32767); }
void glViewport(int x,int y,int x1,int y1) { assert(!x && !y && x1==255 && y1==191); }
void glMatrixMode(int m) { mode=m; }
void glFrustumf32(int l,int r,int b,int t0,int n,int f)
{
    assert(mode==GL_PROJECTION && l<r && b<t0 && n>0 && f>n);
    left=l/4096.; right=r/4096.; bottom=b/4096.; top=t0/4096.; near_plane=n/4096.;
}
void glLoadIdentity(void)
{
    assert(!depth && !vertices);
    if (mode==GL_PROJECTION) count=0;
    else tx=(transform_t){.cos=1};
}
void glPushMatrix(void) { assert(!depth); depth++; saved=tx; }
void glPopMatrix(int n) { assert(n==1 && depth==1); depth--; tx=saved; }
void glTranslatef32(int x,int y,int z)
{
    assert(mode==GL_MODELVIEW);
    tx.x+=(tx.cos*x+tx.sin*z)/4096.;
    tx.y+=y/4096.;
    tx.z+=(tx.cos*z-tx.sin*x)/4096.;
}
void glRotateYi(int angle)
{
    assert(depth && tx.cos==1);
    double radians=angle*(2*M_PI/DEGREES_IN_CIRCLE);
    tx.sin=sin(radians);
    tx.cos=cos(radians);
}
void glPolyFmt(uint32_t fmt) { alpha=fmt>>16 & 31; }
void glBegin(int primitive)
{
    assert(depth && primitive==GL_QUADS && !vertices && count<100 && alpha);
    assert(bank_b==1 && bank_d==2);
    quads[count]=(quad_t){.tex=GFX_TEX_FORMAT,.tint=GFX_COLOR,.alpha=alpha};
}
void glTexCoord2t16(int u,int v) { s=u/16.; t=v/16.; }
void glVertex3v16(int x,int y,int z)
{
    double px=tx.x+(x*tx.cos+z*tx.sin)/4096.;
    double py=tx.y+y/4096.;
    double d=-tx.z+(x*tx.sin-z*tx.cos)/4096.;
    assert(d>=near_plane && d<10 && vertices<4);
    quads[count].v[vertices++]=(vertex_t){
        256*(near_plane*px/d-left)/(right-left),
        192*(top-near_plane*py/d)/(top-bottom),d,s,t};
}
void glEnd(void)
{
    assert(vertices==4);
    vertices=0;
    mock_draws++;
    count++;
}
void glFlush(int m)
{
    assert(!depth && !vertices && bank_b && bank_d && count<=91);
    mock_flushes++;
}

static double lerp(double a,double b,double u) { return a+(b-a)*u; }
static uint16_t sample(uint32_t tex,int x,int y)
{
    if (!tex) return 0xffff;
    assert((tex>>26&7)==GL_RGBA && (tex>>20&7)==3 && (tex>>23&7)==3);
    unsigned start=(tex&0xffff)*4;
    assert(start%(64*64)==0 && start<26*64*64);
    if (x<0) x=0;
    if (x>63) x=63;
    if (y<0) y=0;
    if (y>63) y=63;
    unsigned p=start+y*64+x;
    return p>=65536 ? VRAM_D[p-65536] : VRAM_B[p];
}

void mock_compose(uint16_t *dst)
{
    if (!(REG_DISPCNT&DISPLAY_BG0_ACTIVE)) return;
    for (unsigned i=0;i<count;i++)
    {
        const quad_t *q=&quads[i];
        const vertex_t *p=q->v;
        assert(p[0].x<p[1].x && p[0].y<p[3].y && p[1].y<p[2].y);
        assert(p[0].x==p[3].x && p[1].x==p[2].x);
        for (int x=0;x<256;x++)
        {
            double f=(x+.5-p[0].x)/(p[1].x-p[0].x);
            if (f<0 || f>=1) continue;
            double u=f*p[0].depth/lerp(p[1].depth,p[0].depth,f);
            double y0=lerp(p[0].y,p[1].y,f), y1=lerp(p[3].y,p[2].y,f);
            for (int y=0;y<192;y++)
            {
                double v=(y+.5-y0)/(y1-y0);
                if (v<0 || v>=1) continue;
                unsigned px=sample(q->tex,lerp(p[0].s,p[1].s,u),lerp(p[0].t,p[3].t,v));
                if (!(px&0x8000)) continue;
                unsigned result=0x8000, prior=dst[256*y+x];
                for (int c=0;c<15;c+=5)
                {
                    unsigned rgb=(((px>>c)&31)*((q->tint>>c)&31)+15)/31;
                    result|=((rgb*q->alpha+((prior>>c)&31)*(31-q->alpha)+15)/31)<<c;
                }
                dst[256*y+x]=(uint16_t)result;
            }
        }
    }
}
