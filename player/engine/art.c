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
    // Pictures inside Ogg packets: what is left of the page, of the coded block and of
    // the image, and the bytes of an open base64 group
    unsigned coding, held;
    uint32_t serial, left, rest, image, group;
    bool (*enough)(void);   // In pieces: stops between two blocks and nothing is given up
} reader_t;

struct art_job {
    reader_t r;             // First: the decoders only know the reader
    JDEC jd;
    void *pool, *png;
    int box;
    uint16_t bg;
};

static bool interrupted(reader_t *r)
{
    if (!r->aborted && !r->enough && art_yield && art_yield()) r->aborted=true;
    return r->aborted;
}

static size_t file_bytes(reader_t *r, uint8_t *dst, size_t n)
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

// Moves to the next page of the stream, or to the one that starts at r->pos.
static bool next_page(reader_t *r,bool first)
{
    uint8_t h[27], lace[255];
    for (int i=0;i<64;i++)
    {
        if (file_bytes(r,h,27)!=27 || memcmp(h,"OggS",4) || file_bytes(r,lace,h[26])!=h[26]) return false;
        uint32_t serial=h[14]|h[15]<<8|h[16]<<16|(uint32_t)h[17]<<24;
        r->left=0;
        for (unsigned k=0;k<h[26];k++) r->left+=lace[k];
        if (first) r->serial=serial;
        if (serial==r->serial && r->left) return true;
        r->pos+=r->left;
    }
    return false;
}

// The coded block without the page headers
static size_t page_bytes(reader_t *r,uint8_t *dst,size_t n)
{
    size_t done=0;
    if (n>r->rest) n=r->rest;
    while (done<n)
    {
        if (!r->left && !next_page(r,false)) break;
        size_t k=n-done<r->left ? n-done : r->left;
        if (file_bytes(r,dst+done,k)!=k) break;
        done+=k;
        r->left-=k;
        r->rest-=k;
    }
    return done;
}

static size_t block_bytes(reader_t *r,uint8_t *dst,size_t n)
{
    if (r->coding!=ART_OGG_BASE64) return page_bytes(r,dst,n);
    size_t done=0;
    while (done<n)
    {
        if (r->held)
        {
            dst[done++]=r->group>>16;
            r->group<<=8;
            r->held--;
            continue;
        }
        uint8_t t[128];
        size_t want=(n-done+2)/3*4, got=page_bytes(r,t,want<sizeof(t) ? want : sizeof(t));
        if (got<4) break;
        for (size_t i=0;i+4<=got;i+=4)
        {
            uint32_t v=0;
            unsigned real=3;
            for (unsigned k=0;k<4;k++)
            {
                unsigned c=t[i+k], d=c>='A' && c<='Z' ? c-'A' : c>='a' && c<='z' ? c-'a'+26 :
                    c>='0' && c<='9' ? c-'0'+52 : c=='+' ? 62 : c=='/' ? 63 : 64;
                if (d==64) { if (c!='=' || k<2) return done; real--; d=0; }
                v=v<<6|d;
            }
            r->group=v;
            r->held=real;
            while (r->held && done<n)
            {
                dst[done++]=r->group>>16;
                r->group<<=8;
                r->held--;
            }
        }
    }
    return done;
}

static size_t get_bytes(reader_t *r,uint8_t *dst,size_t n)
{
    if (!r->coding) return file_bytes(r,dst,n);
    if (n>r->image) n=r->image;
    size_t done=0;
    uint8_t skipped[64];
    while (done<n)
    {
        size_t k=n-done;
        if (!dst && k>sizeof(skipped)) k=sizeof(skipped);
        size_t got=block_bytes(r,dst ? dst+done : skipped,k);
        done+=got;
        if (got!=k) break;
    }
    r->image-=done;
    return done;
}

// To the start of the image
static bool rewind_image(reader_t *r,const art_src_t *src)
{
    r->pos=src->offset;
    if (!src->coding) return true;
    r->coding=src->coding;
    r->pos=src->page;
    r->rest=src->size;
    r->held=0;
    if (!next_page(r,true) || src->offset<(uint32_t)r->pos || src->offset-r->pos>=r->left) return false;
    r->left-=src->offset-r->pos;
    r->pos=src->offset;
    // Kind, type, description, four numbers, size
    r->image=UINT32_MAX;
    uint8_t h[4];
    if (get_bytes(r,NULL,4)!=4) return false;
    for (int i=0;i<3;i++)
    {
        if (i==2 && get_bytes(r,NULL,16)!=16) return false;
        if (get_bytes(r,h,4)!=4) return false;
        uint32_t n=(uint32_t)h[0]<<24|h[1]<<16|h[2]<<8|h[3];
        if (n>src->size) return false;
        if (i==2) r->image=n;
        else if (get_bytes(r,NULL,n)!=n) return false;
    }
    return r->image>0;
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

static int jpeg_enough(JDEC *jd)
{
    const reader_t *r=jd->device;
    return r->enough && r->enough();
}

static bool jpeg_begin(art_job_t *job)
{
    reader_t *r=&job->r;
    JDEC *jd=&job->jd;
    job->pool=malloc(16*1024);
    if (!job->pool) return false;
    JRESULT jr=jd_prepare(jd,jpeg_read,job->pool,16*1024,r);
    art_last_error=100+jr;
    if (jr!=JDR_OK || !jd->width || !jd->height || jd->width>8192 || jd->height>8192 ||
        !jd->msx || !jd->msy || jd->msx>2 || jd->msy>2) return false;
    // TJpgDec drops incomplete groups at the right and bottom edges.
    unsigned s=0, longest=jd->width>jd->height?jd->width:jd->height;
    while (s<3 && (longest>>(s+1))>=r->box &&
           (jd->width>>(s+1)) && (jd->height>>(s+1))) s++;
    if (!begin(r,jd->width>>s,jd->height>>s)) return false;
    r->stripe_height=(jd->msy*8u)>>s;
    if (r->stripe_height>r->ih) r->stripe_height=r->ih;
    r->stripe=malloc(r->iw*r->stripe_height*3);
    // A quarter of the size comes straight from the lowest waves of a block.
    jd->quick=1;
    jr=r->stripe ? jd_start(jd,(uint8_t)s) : JDR_MEM1;
    art_last_error=200+jr;
    return jr==JDR_OK;
}

static bool png_read(void *ctx,uint8_t *p,size_t n)
{
    return get_bytes(ctx,p,n)==n;
}

static void *png_setup(void *ctx,uint32_t width,uint32_t height,size_t workspace)
{
    reader_t *r=ctx;
    if (r->stripe || r->cells || !workspace || workspace>256*1024 || !begin(r,width,height)) return NULL;
    // The Rust decoder borrows this allocation until art_end.
    r->stripe=calloc(1,workspace);
    return r->stripe;
}

static bool png_row(void *ctx,const uint8_t *p) { return row(ctx,p); }
static bool png_enough(void *ctx)
{
    const reader_t *r=ctx;
    return r->enough && r->enough();
}
extern void *music_png_open(void *ctx,uint16_t background,
                            bool (*read_exact)(void *,uint8_t *,size_t),
                            void *(*setup)(void *,uint32_t,uint32_t,size_t),
                            bool (*emit_row)(void *,const uint8_t *));
extern int music_png_more(void *png,bool (*enough)(void *));

bool art_find(const char *path,const track_info_t *info,art_src_t *src)
{
    if (!src || !path || !*path || strlen(path)>=sizeof(src->path)) return false;
    if (info && info->art_size)
    {
        strcpy(src->path,path);
        // The number of a song in its file is not part of the name.
        char *song=strrchr(src->path,'*');
        if (song) *song='\0';
        src->offset=info->art_offset;
        src->size=info->art_size;
        src->page=info->art_page;
        src->coding=info->art_coding;
        return true;
    }
    src->coding=ART_PLAIN;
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

static void blank(const art_job_t *job)
{
    for (int i=0;i<job->box*job->box;i++) job->r.out[i]=job->bg;
}

void art_end(art_job_t *job)
{
    if (!job) return;
    free(job->pool);
    free(job->r.cells);
    free(job->r.stripe);
    free(job->r.buf);
    if (job->r.fd>=0) close(job->r.fd);
    free(job);
}

art_job_t *art_begin(const art_src_t *src,uint16_t *out,int box,uint16_t bg,bool (*enough)(void))
{
    art_last_error=0;
    if (!src || !out || box<=0 || box>256 || !memchr(src->path,0,sizeof(src->path))) return NULL;
    for (int i=0;i<box*box;i++) out[i]=bg;
    art_job_t *job=calloc(1,sizeof(*job));
    if (!job) return NULL;
    reader_t *r=&job->r;
    job->box=box;
    job->bg=bg;
    r->out=out;
    r->box=(unsigned)box;
    r->enough=enough;
    bool ok=false;
    r->fd=open(src->path,O_RDONLY);
    struct stat st;
    if (r->fd<0 || fstat(r->fd,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>0x7fffffff ||
        src->offset>=(uint32_t)st.st_size || src->size>(uint32_t)st.st_size-src->offset) goto done;
    r->end=src->size && !src->coding ? src->offset+src->size : (uint32_t)st.st_size;
    r->buf=aligned_alloc(32,BUF_SIZE);
    uint8_t magic[8];
    if (!r->buf || !rewind_image(r,src) || get_bytes(r,magic,sizeof(magic))!=sizeof(magic) || !rewind_image(r,src)) goto done;
    if (magic[0]==0xff && magic[1]==0xd8) ok=jpeg_begin(job);
    else if (!memcmp(magic,"\x89PNG\r\n\x1a\n",8))
    {
        job->png=music_png_open(r,bg,png_read,png_setup,png_row);
        ok=job->png!=NULL;
        art_last_error=301;
    }
done:
    if (r->aborted) art_last_error=-1;
    if (ok) return job;
    blank(job);
    art_end(job);
    return NULL;
}

int art_more(art_job_t *job)
{
    reader_t *r=&job->r;
    int done;
    if (job->png)
    {
        done=music_png_more(job->png,png_enough);
        art_last_error=done?300:301;
    }
    else
    {
        JRESULT jr=jd_more(&job->jd,jpeg_write,r->enough ? jpeg_enough : NULL);
        art_last_error=200+jr;
        done=jr==JDR_MORE ? -1 : jr==JDR_OK;
    }
    if (done<0) return -1;
    if (r->dy!=r->dh || r->y!=r->ih || r->aborted) done=0;
    if (r->aborted) art_last_error=-1;
    if (!done) blank(job);
    return done;
}

bool art_decode(const art_src_t *src,uint16_t *out,int box,uint16_t bg)
{
    art_job_t *job=art_begin(src,out,box,bg,NULL);
    if (!job) return false;
    const bool ok=art_more(job)>0;
    art_end(job);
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
