// Album art is a low-priority consumer of the SD bus. Read complete aligned
// sectors, keep at most one JPEG MCU stripe or two PNG scanlines, and give
// the player a chance to refill or cancel throughout the operation.
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "art.h"
#include "tjpgd.h"

#define BUF_SIZE 4096

int art_last_error;
bool (*art_yield)(void);

typedef struct {
    uint32_t red, green, blue;
    unsigned x;
} cell_t;

typedef struct {
    int fd;
    uint8_t *buf, *stripe;
    long base, len, pos, end;
    bool aborted;
    uint16_t *out;
    unsigned box, iw, ih, dw, dh, ox, oy;
    unsigned y, dy, stripe_height;
    cell_t *cells;
} reader_t;

static bool interrupted(reader_t *r)
{
    if (!r->aborted && art_yield && art_yield()) r->aborted=true;
    return r->aborted;
}

static size_t get_bytes(reader_t *r, uint8_t *dst, size_t n)
{
    if (r->pos >= r->end || interrupted(r)) return 0;
    if (n > (size_t)(r->end - r->pos)) n = r->end - r->pos;
    if (!dst) { r->pos += n; return n; }
    size_t done = 0;
    while (done < n)
    {
        long off = r->pos - r->base;
        if (off < 0 || off >= r->len)
        {
            long base = r->pos & ~511L;
            if (base != r->base+r->len && lseek(r->fd, base, SEEK_SET) != base) break;
            long got = read(r->fd, r->buf, BUF_SIZE);
            if (got <= 0 || r->pos - base >= got || (got<BUF_SIZE && base+got<r->end)) break;
            r->base = base;
            r->len = got;
            off = r->pos - base;
        }
        size_t k = (size_t)(r->len - off);
        if (k > n - done) k = n - done;
        memcpy(dst + done, r->buf + off, k);
        done += k;
        r->pos += k;
    }
    return done;
}

static uint16_t bgr555(unsigned r, unsigned g, unsigned b)
{
    return 0x8000u | ((b*31+127)/255)<<10 | ((g*31+127)/255)<<5 | ((r*31+127)/255);
}

// A single accumulator per destination column. For reduction each source
// pixel is visited once. For enlargement repeat the nearest source pixel.
static bool begin(reader_t *r,unsigned w,unsigned h)
{
    if (!w || !h || w>8192 || h>8192 || w*h>16777216u) return false;
    unsigned dw=r->box, dh=r->box;
    if (w>=h) dh=(r->box*h+w/2)/w;
    else dw=(r->box*w+h/2)/h;
    if (!dh) dh=1;
    if (!dw) dw=1;
    r->iw=w; r->ih=h; r->dw=dw; r->dh=dh;
    r->ox=(r->box-dw)/2; r->oy=(r->box-dh)/2;
    r->cells=calloc(dw+1,sizeof(cell_t));
    if (!r->cells) return false;
    for (unsigned x=0;x<=dw;x++) r->cells[x].x=x*w/dw;
    return true;
}

static bool row(reader_t *r,const uint8_t *rgb)
{
    if (r->y>=r->ih || r->dy>=r->dh || (!(r->y&7) && interrupted(r))) return false;
    do
    {
        unsigned y0=r->dy*r->ih/r->dh, y1=(r->dy+1)*r->ih/r->dh;
        if (y1==y0) y1++;
        bool complete=r->y+1==y1;
        uint16_t *dst=r->out+(r->oy+r->dy)*r->box+r->ox;
        for (unsigned x=0;x<r->dw;x++)
        {
            cell_t *c=&r->cells[x];
            unsigned start=c->x, end=c[1].x;
            if (end==start) end++;
            const uint8_t *p=rgb+start*3;
            uint32_t red=c->red, green=c->green, blue=c->blue;
            for (unsigned n=start;n<end;n++,p+=3)
            {
                red+=p[0]; green+=p[1]; blue+=p[2];
            }
            if (complete)
            {
                unsigned count=(end-start)*(y1-y0);
                if (count>1) { red/=count; green/=count; blue/=count; }
                dst[x]=bgr555(red,green,blue);
                c->red=c->green=c->blue=0;
            }
            else
            {
                c->red=red; c->green=green; c->blue=blue;
            }
        }
        if (!complete) break;
        r->dy++;
    } while (r->dy<r->dh && r->dy*r->ih/r->dh==r->y);
    r->y++;
    return true;
}

static size_t jpeg_read(JDEC *jd,uint8_t *dst,size_t n)
{
    return get_bytes(jd->device,dst,n);
}

static int jpeg_write(JDEC *jd,void *pixels,JRECT *rect)
{
    reader_t *r=jd->device;
    if (rect->left>rect->right || rect->right>=r->iw || rect->top!=r->y ||
        rect->bottom<rect->top || rect->bottom>=r->ih) return 0;
    unsigned w=rect->right+1-rect->left, h=rect->bottom+1-rect->top;
    if (h>r->stripe_height) return 0;
    const uint8_t *p=pixels;
    for (unsigned i=0;i<h;i++,p+=w*3)
        memcpy(r->stripe+(i*r->iw+rect->left)*3,p,w*3);
    if ((unsigned)rect->right+1==r->iw)
        for (unsigned i=0;i<h;i++)
            if (!row(r,r->stripe+i*r->iw*3)) return 0;
    return 1;
}

static bool jpeg(reader_t *r)
{
    void *pool=malloc(16*1024);
    if (!pool) return false;
    JDEC jd;
    JRESULT jr=jd_prepare(&jd,jpeg_read,pool,16*1024,r);
    art_last_error=100+jr;
    bool ok=false;
    if (jr==JDR_OK && jd.width && jd.height && jd.width<=8192 && jd.height<=8192 &&
        jd.msx && jd.msy && jd.msx<=2 && jd.msy<=2)
    {
        // TJpgDec drops incomplete groups at the right and bottom edges.
        unsigned s=0, longest=jd.width>jd.height?jd.width:jd.height;
        while (s<3 && (longest>>(s+1))>=r->box &&
               (jd.width>>(s+1)) && (jd.height>>(s+1))) s++;
        if (begin(r,jd.width>>s,jd.height>>s))
        {
            r->stripe_height=(jd.msy*8u)>>s;
            if (r->stripe_height>r->ih) r->stripe_height=r->ih;
            r->stripe=malloc(r->iw*r->stripe_height*3);
            jr=r->stripe ? jd_decomp(&jd,jpeg_write,(uint8_t)s) : JDR_MEM1;
            art_last_error=200+jr;
            ok=jr==JDR_OK;
        }
    }
    free(pool);
    return ok;
}

static bool png_read(void *ctx,uint8_t *p,size_t n)
{
    return get_bytes(ctx,p,n)==n;
}

static void *png_setup(void *ctx,uint32_t width,uint32_t height,size_t workspace)
{
    reader_t *r=ctx;
    if (r->stripe || r->cells || !workspace || workspace>256*1024 || !begin(r,width,height)) return NULL;
    // The Rust decoder borrows this allocation for this call only.
    r->stripe=calloc(1,workspace);
    return r->stripe;
}

static bool png_row(void *ctx,const uint8_t *p) { return row(ctx,p); }
extern bool music_png(void *ctx,uint16_t background,
                      bool (*read_exact)(void *,uint8_t *,size_t),
                      void *(*setup)(void *,uint32_t,uint32_t,size_t),
                      bool (*emit_row)(void *,const uint8_t *));

bool art_find(const char *path,const track_info_t *info,art_src_t *src)
{
    if (!src || !path || !*path || strlen(path)>=sizeof(src->path)) return false;
    if (info && info->art_size)
    {
        strcpy(src->path,path);
        src->offset=info->art_offset;
        src->size=info->art_size;
        return true;
    }
    static const char *names[]={"cover.jpg","folder.jpg","front.jpg","album.jpg",
                               "cover.png","folder.png","front.png","album.png",
                               "cover.jpeg","folder.jpeg","Cover.jpg","Folder.jpg","Cover.png"};
    const char *slash=strrchr(path,'/');
    size_t n=slash?(size_t)(slash-path+1):0;
    memcpy(src->path,path,n);
    for (unsigned i=0;i<sizeof(names)/sizeof(names[0]);i++)
    {
        if ((i&3)==3 && art_yield && art_yield()) { art_last_error=-1; return false; }
        if (strlen(names[i])>=sizeof(src->path)-n) continue;
        strcpy(src->path+n,names[i]);
        struct stat st;
        if (!stat(src->path,&st) && S_ISREG(st.st_mode) && st.st_size>0)
        {
            src->offset=src->size=0;
            return true;
        }
    }
    return false;
}

bool art_decode(const art_src_t *src,uint16_t *out,int box,uint16_t bg)
{
    art_last_error=0;
    if (!src || !out || box<=0 || box>256 || !memchr(src->path,0,sizeof(src->path))) return false;
    for (int i=0;i<box*box;i++) out[i]=bg;
    reader_t r={.out=out,.box=(unsigned)box};
    r.fd=open(src->path,O_RDONLY);
    if (r.fd<0) return false;
    bool ok=false;
    struct stat st;
    if (fstat(r.fd,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>0x7fffffff ||
        src->offset>=(uint32_t)st.st_size || src->size>(uint32_t)st.st_size-src->offset) goto done;
    r.pos=src->offset;
    r.end=src->size ? src->offset+src->size : (uint32_t)st.st_size;
    r.buf=aligned_alloc(32,BUF_SIZE);
    uint8_t magic[8];
    if (!r.buf || get_bytes(&r,magic,sizeof(magic))!=sizeof(magic)) goto done;
    r.pos=src->offset;
    if (magic[0]==0xff && magic[1]==0xd8) ok=jpeg(&r);
    else if (!memcmp(magic,"\x89PNG\r\n\x1a\n",8))
    {
        ok=music_png(&r,bg,png_read,png_setup,png_row);
        art_last_error=ok?300:301;
    }
    ok=ok && r.dy==r.dh && r.y==r.ih && !r.aborted;
done:
    if (r.aborted) art_last_error=-1;
    if (!ok) for (int i=0;i<box*box;i++) out[i]=bg;
    free(r.cells);
    free(r.stripe);
    free(r.buf);
    close(r.fd);
    return ok;
}

bool art_load(const char *path,const track_info_t *info,uint16_t *out,int box,uint16_t bg,
              art_renderer_t render)
{
    static art_src_t src;
    art_last_error=0;
    if (!render || !art_find(path,info,&src)) return false;
    if (render(&src,out,box,bg)) return true;
    return art_last_error!=-1 && info && info->art_size && art_find(path,NULL,&src) &&
           render(&src,out,box,bg);
}
