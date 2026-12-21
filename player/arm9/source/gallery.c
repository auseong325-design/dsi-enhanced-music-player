#include "gallery.h"
#include "reader.h"

static unsigned turn(const gallery_t *g) { return (g->pic.turn+g->rotation)&3; }

static unsigned clamp(int n, int hi)
{
    return n<0 || hi<0 ? 0 : n>hi ? (unsigned)hi : (unsigned)n;
}

static void fit(const gallery_t *g, unsigned width, unsigned height, unsigned *w, unsigned *h)
{
    const view_image_t *im=&g->pic.pixels;
    unsigned a=(turn(g)&1)?im->h:im->w, b=(turn(g)&1)?im->w:im->h;
    if (!a || !b) { *w=*h=0; return; }
    if (width*b>height*a) width=(a*height+b/2)/b;
    else height=(b*width+a/2)/a;
    *w=width ? width : 1;
    *h=height ? height : 1;
}

void gallery_layout(gallery_t *g, bool reset)
{
    unsigned h=g->dual?384:192;
    unsigned w0=g->w,h0=g->h;
    unsigned x=g->x+128,y=g->y+h/2;
    fit(g,256u<<g->zoom,h<<g->zoom,&g->w,&g->h);
    // Preserve the centre of the visible region when magnifying.
    g->x=clamp(!reset && w0>256 ? (int)(x*g->w/w0)-128 : ((int)g->w-256)/2,(int)g->w-256);
    g->y=clamp(!reset && h0>h ? (int)(y*g->h/h)-(int)h/2 : ((int)g->h-(int)h)/2,(int)g->h-(int)h);
    ++g->revision;
}

void gallery_move(gallery_t *g, int action)
{
    if (action==READ_ZOOM) { g->zoom=(g->zoom+1)%4; gallery_layout(g,false); }
    else if (action==READ_STYLE) { g->rotation=(g->rotation+1)&3; gallery_layout(g,true); }
    else if (action==READ_DUAL) { g->dual=!g->dual; gallery_layout(g,true); }
    else if (action==READ_PLAY) { g->paused=!g->paused; ++g->revision; }
    else
    {
        int dx=action==READ_LEFT ? -40 : action==READ_RIGHT ? 40 : 0;
        int dy=action==READ_UP ? -48 : action==READ_DOWN ? 48 : 0;
        if (action>=READ_DRAG)
        {
            dx=((action>>9)&511)-256;
            dy=(action&511)-256;
        }
        unsigned x=clamp((int)g->x+dx,(int)g->w-256);
        unsigned y=clamp((int)g->y+dy,(int)g->h-(g->dual ? 384 : 192));
        if (x!=g->x || y!=g->y) { g->x=x; g->y=y; ++g->revision; }
    }
}

// Split the inverse transform into independent row and column offsets.
// Even for quarter turns the inner loop is a halfword load and store.
static void blit(const gallery_t *g, uint16_t *dst, unsigned w, unsigned h,
                 unsigned x0, unsigned y0, unsigned width, unsigned height, void (*pump)(void))
{
    const view_image_t *im=&g->pic.pixels;
    unsigned t=turn(g);
    int dx=(t&1) ? -(int)im->w : 1, dy=(t&1) ? 1 : (int)im->w;
    if (t&2) {dx=-dx; dy=-dy;}
    if (g->pic.mirror) {if (t&1) dy=-dy; else dx=-dx;}
    unsigned a=(t&1) ? im->h : im->w, b=(t&1) ? im->w : im->h;
    const uint16_t *src=im->px+(dx<0 ? (a-1)*(-dx) : 0)+(dy<0 ? (b-1)*(-dy) : 0);
    int cols[256];
    for (unsigned x=0; x<w; ++x) cols[x]=dx*(int)(((x0+x)*a+a/2)/width);
    for (unsigned y=0;y<h;y++,dst+=256)
    {
        if (pump && !(y&63)) pump();
        const uint16_t *row=src+dy*(int)(((y0+y)*b+b/2)/height);
        for (unsigned x=0;x<w;x++) dst[x]=row[cols[x]];
    }
}

void gallery_blit(const gallery_t *g, uint16_t *lcd, bool bottom, void (*pump)(void))
{
    if (!g->pic.pixels.px || !g->w || !g->h) return;
    unsigned h=g->dual ? 384 : 192;
    unsigned x=g->w<256 ? (256-g->w)/2 : 0, top=g->h<h ? (h-g->h)/2 : 0;
    unsigned start=bottom ? 192 : 0, end=start+192;
    unsigned y=top>start ? top : start;
    if (top+g->h<end) end=top+g->h;
    if (end<=y) return;
    blit(g,lcd+(y-start)*256+x,g->w<256?g->w:256,end-y,g->x,g->y+y-top,g->w,g->h,pump);
}

void gallery_preview(const gallery_t *g, uint16_t *lcd, int x, int y, int w, int h, uint16_t border)
{
    unsigned a,b;
    fit(g,w,h,&a,&b);
    if (!g->pic.pixels.px || !a || !b) return;
    uint16_t *dst=lcd+(y+(h-b)/2)*256+x+(w-a)/2;
    blit(g,dst,a,b,0,0,a,b,NULL);
    if (g->w<=256 && g->h<=192) return;
    unsigned l=g->x*a/g->w, t=g->y*b/g->h;
    unsigned r=g->w>256 ? (g->x+256)*a/g->w : a;
    unsigned f=g->h>192 ? (g->y+192)*b/g->h : b;
    if (r<=l) r=l+1;
    if (f<=t) f=t+1;
    for (unsigned i=l;i<r;i++) dst[t*256+i]=dst[(f-1)*256+i]=border;
    for (unsigned j=t;j<f;j++) dst[j*256+l]=dst[j*256+r-1]=border;
}
