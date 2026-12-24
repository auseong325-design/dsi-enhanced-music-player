// Optional upper LCD views. Only one view owns memory at a time.
// File reads are aligned and bounded. Return to the audio pump between blocks.
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "codecs.h"
#include "library.h"
#include "pages.h"
#include "pocket.h"
#include "../../arm9/source/lyrics.h"
#include "tjpgd.h"
#include "../../arm9/source/picture.h"
extern bool ntr_picture(picture_t *,view_stream_t *,bool);
static picture_t image;
static view_stream_t source={.fd=-1};
static uint32_t next_frame;

extern int music_document(const void *,size_t,char *,size_t,const uint16_t *,void (*)(void));
extern const uint16_t cp949_table[];
enum { BLOCK=4096, MAX_DOC=128*1024 };
static void (*service)(void);
static char filename[512];
static char *book;
static unsigned *offsets;
static uint16_t *photo;
static lyrics_t lyrics;
static uint32_t current;
ui_page_t page;

void pages_service(void) { service(); }
void pages_init(void (*fn)(void)) { service=fn; }

void pages_close(void)
{
    pocket_leave();
    if (page.mode==VIEW_FILM) film_stop();
    free(book); book=NULL;
    free(offsets); offsets=NULL;
    picture_dispose(&image);
    view_close(&source);
    free(photo); photo=NULL;
    lyrics_free(&lyrics);
    page=(ui_page_t){0};
}

static bool spare(unsigned bytes)
{
    void *volatile p=malloc(bytes+LIB_HEAP_RESERVE);
    bool ok=p!=NULL;
    free(p);
    return ok;
}

static char *document(int fd,long size)
{
    if (size<=0 || size>MAX_DOC || !spare(3*size+BLOCK)) return NULL;
    char *raw=aligned_alloc(32,(size/BLOCK+1)*BLOCK);
    if (!raw) return NULL;
    for (long i=0;i<size;i+=BLOCK)
    {
        service();
        if (read(fd,raw+i,BLOCK)!=(size-i<BLOCK ? size-i : BLOCK)) { free(raw); return NULL; }
    }
    raw[size]=0;
    int need=music_document(raw,size,NULL,0,cp949_table,service);
    if (!need) return raw;
    char *out=need>0 ? malloc(need) : NULL;
    if (out && music_document(raw,size,out,need,cp949_table,service)<=0)
    {
        free(out); out=NULL;
    }
    free(raw);
    return out;
}

// No line copies or full-file scan on a page turn. Index only page starts.
static const char *wrap(const char *s,int *bytes)
{
    int n=ui_text_fit(s,232), k=0;
    while (k<n && s[k]!='\r' && s[k]!='\n') k++;
    *bytes=k;
    s+=k;
    if (*s=='\r') s++;
    if (*s=='\n') s++;
    return s;
}

void pages_turn(int delta)
{
    if (page.mode!=VIEW_BOOK) return;
    page.page+=delta;
    if (page.page<0) page.page=0;
    if (page.page>=page.pages) page.page=page.pages-1;
    const char *s=book+offsets[page.page];
    for (int i=0;i<PAGE_LINES;i++)
    {
        page.line[i]=s;
        s=wrap(s,&page.length[i]);
    }
}

static bool open_book(void)
{
    const char *s=book;
    if (!strncmp(s,"\xef\xbb\xbf",3)) s+=3;
    size_t cap=strlen(s)/PAGE_LINES+1;
    if (!*s || !(offsets=malloc(cap*sizeof(*offsets)))) return false;
    while (*s)
    {
        service();
        offsets[page.pages++]=s-book;
        for (int i=0;i<PAGE_LINES && *s;i++)
        {
            int len;
            const char *next=wrap(s,&len);
            if (next==s) return false;
            s=next;
        }
    }
    page.mode=VIEW_BOOK;
    pages_turn(0);
    return true;
}

typedef struct {
    int fd;
    unsigned at,used,remaining;
    unsigned w,h,width,height;
    uint16_t *pixels;
    uint16_t xs[2049],ys[2049];
    uint8_t data[BLOCK] __attribute__((aligned(32)));
} stream_t;

static size_t take(stream_t *s,uint8_t *dst,size_t n)
{
    if (n>s->remaining) n=s->remaining;
    size_t done=0;
    while (done<n)
    {
        if (s->at==s->used)
        {
            service();
            int got=read(s->fd,s->data,BLOCK);
            if (got<=0) break;
            s->at=0; s->used=got;
        }
        size_t part=s->used-s->at;
        if (part>n-done) part=n-done;
        if (dst) memcpy(dst+done,s->data+s->at,part);
        s->at+=part;
        done+=part;
    }
    s->remaining-=done;
    return done;
}

// Precompute edge positions once. The decoder never allocates a source bitmap.
static void fit(stream_t *s,unsigned w,unsigned h)
{
    unsigned dw=s->width,dh=s->height;
    if (w*dh>=h*dw) dh=(h*dw+w/2)/w;
    else dw=(w*dh+h/2)/h;
    if (!dw) dw=1;
    if (!dh) dh=1;
    s->w=w; s->h=h;
    for (unsigned x=0;x<=w;x++) s->xs[x]=(s->width-dw)/2+(x*dw+w/2)/w;
    for (unsigned y=0;y<=h;y++) s->ys[y]=(s->height-dh)/2+(y*dh+h/2)/h;
    for (unsigned i=0;i<s->width*s->height;i++) s->pixels[i]=UI_RGB(0,0,0);
}

static void pixel(stream_t *s,unsigned x,unsigned y,unsigned r,unsigned g,unsigned b)
{
    uint16_t v=UI_RGB(r>>3,g>>3,b>>3);
    for (unsigned yy=s->ys[y];yy<s->ys[y+1];yy++)
        for (unsigned xx=s->xs[x];xx<s->xs[x+1];xx++)
            s->pixels[yy*s->width+xx]=v;
}

static size_t input(JDEC *jd,uint8_t *dst,size_t n) { return take(jd->device,dst,n); }

static int output(JDEC *jd,void *block,JRECT *rect)
{
    stream_t *s=jd->device;
    if (rect->right>=s->w || rect->bottom>=s->h) return 0;
    if (!rect->left) service();
    const uint8_t *p=block;
    for (unsigned y=rect->top;y<=rect->bottom;y++)
        for (unsigned x=rect->left;x<=rect->right;x++,p+=3)
            pixel(s,x,y,p[0],p[1],p[2]);
    return 1;
}

static bool jpeg(stream_t *s)
{
    JDEC jd={0};
    void *pool=malloc(16384);
    if (!pool) return false;
    bool ok=jd_prepare(&jd,input,pool,16384,s)==JDR_OK && jd.width && jd.height &&
            jd.width<=2048 && jd.height<=2048;
    if (s->height==96 && (jd.width>1024 || jd.height>1024)) ok=false;
    if (ok)
    {
        int shift=0;
        while (shift<3 && (jd.width>>(shift+1)) && (jd.height>>(shift+1)) &&
               ((jd.width>>(shift+1))>=s->width || (jd.height>>(shift+1))>=s->height)) shift++;
        fit(s,jd.width>>shift,jd.height>>shift);
        jd.quick=s->height!=96;         // the cover is seen longest: not that one
        ok=jd_decomp(&jd,output,shift)==JDR_OK;
    }
    free(pool);
    return ok;
}

static unsigned u32(const uint8_t *p)
{
    return p[0] | p[1]<<8 | p[2]<<16 | (unsigned)p[3]<<24;
}

static bool bmp(stream_t *s)
{
    uint8_t header[54];
    if (take(s,header,54)!=54 || memcmp(header,"BM",2) || u32(header+14)<40 ||
        u32(header+30) || header[26]!=1 || header[27] || header[29]) return false;
    unsigned bits=header[28], start=u32(header+10), w=u32(header+18), h=u32(header+22);
    bool top=h>>31;
    if (top) h=0u-h;
    if ((bits!=24 && bits!=32) || !w || !h || w>1024 || h>1024 ||
        start<54 || start>65536 || take(s,NULL,start-54)!=start-54) return false;
    fit(s,w,h);
    unsigned stride=(w*(bits/8)+3)&~3u;
    uint8_t *row=malloc(stride);
    if (!row) return false;
    bool ok=true;
    for (unsigned i=0;i<h;i++)
    {
        if (take(s,row,stride)!=stride) { ok=false; break; }
        unsigned y=top ? i : h-1-i;
        if (s->ys[y]==s->ys[y+1]) continue;
        for (unsigned x=0;x<w;x++)
        {
            const uint8_t *p=row+x*(bits/8);
            pixel(s,x,y,p[2],p[1],p[0]);
        }
    }
    free(row);
    return ok;
}

// Decode only once per audible track and only with a healthy ring.
// TJpgDec writes directly to the 96px sleeve, never through a full photo.
// Last 32 KiB of bank D follows the 256 x 192 lyric backdrop.
#define sleeve ((uint16_t *)0x06878000u)
static bool art_valid, attempted;
static uint32_t art_serial;

const uint16_t *pages_art(uint32_t serial)
{
    return art_valid && art_serial==serial ? sleeve : NULL;
}

static bool cover_jpeg(const char *path,unsigned offset,unsigned size)
{
    if (!size || size>512*1024 || offset>0x7fffffff-size) return false;
    int fd=open(path,O_RDONLY);
    if (fd<0) return false;
    bool ok=false;
    stream_t *s=aligned_alloc(32,sizeof(*s));
    if (s && lseek(fd,offset&~511u,SEEK_SET)>=0)
    {
        memset(s,0,sizeof(*s));
        s->fd=fd;
        s->width=s->height=96;
        s->pixels=sleeve;
        unsigned skip=offset&511;
        s->remaining=size+skip;
        if (take(s,NULL,skip)==skip) ok=jpeg(s);
    }
    free(s);
    close(fd);
    return ok;
}

bool pages_cover(const pl_now_t *now)
{
    if (!now->loaded || !now->info || (attempted && art_serial==now->serial)) return false;
    attempted=true;
    art_serial=now->serial;
    art_valid=false;
    if (!spare(32768)) return false;
    static char path[512];
    strcpy(path,now->path);
    art_valid=cover_jpeg(path,now->info->art_offset,now->info->art_size);
    char *base=strrchr(path,'/');
    if (!art_valid && base && (size_t)(base+1-path)+sizeof("cover.jpg")<=sizeof(path))
    {
        strcpy(base+1,"cover.jpg");
        art_valid=cover_jpeg(path,0,512*1024);
    }
    return art_valid;
}

bool pages_jpeg(const char *path,uint16_t *px,int w,int h)
{
    int fd=open(path,O_RDONLY);
    if (fd<0) return false;
    stream_t *s=aligned_alloc(32,sizeof(*s));
    bool ok=false;
    if (s)
    {
        memset(s,0,sizeof(*s));
        s->fd=fd;
        s->remaining=8*1024*1024;
        s->width=w;
        s->height=h;
        s->pixels=px;
        ok=jpeg(s);
    }
    free(s);
    close(fd);
    return ok;
}

static void fit_image(void)
{
    unsigned w=image.pixels.w,h=image.pixels.h,dw=256,dh=192;
    if (w*dh>=h*dw) dh=(h*dw+w/2)/w;
    else dw=(w*dh+h/2)/h;
    if (!dw) dw=1;
    if (!dh) dh=1;
    uint16_t cols[256];
    for (unsigned x=0;x<dw;x++) cols[x]=(2*x+1)*w/(2*dw);
    for (unsigned y=0;y<dh;y++)
    {
        if (!(y&31)) service();
        uint16_t *src=image.pixels.px+((2*y+1)*h/(2*dh))*w;
        uint16_t *dst=photo+(y+(192-dh)/2)*256+(256-dw)/2;
        for (unsigned x=0;x<dw;x++) dst[x]=src[cols[x]];
    }
}

bool pages_animate(uint32_t t)
{
    if (!image.animation) return false;
    if (!next_frame) next_frame=t+image.delay_ms;
    if ((int32_t)(t-next_frame)<0 || !picture_advance(&image)) return false;
    fit_image();
    next_frame=t+image.delay_ms;
    return true;
}

bool pages_open(const char *path,int kind)
{
    pages_close();
    codecs_trim();
    service();
    const char *ext=strrchr(path,'.');
    if (kind==UI_ROW_PHOTO && ext && (!strcasecmp(ext,".png") || !strcasecmp(ext,".gif")))
    {
        if (!spare(600*1024) || !view_open(&source,path,service) ||
            !ntr_picture(&image,&source,!strcasecmp(ext,".gif")) ||
            !(photo=malloc(256*192*2)))
        {
            pages_close();
            return false;
        }
        for (unsigned i=0;i<256*192;i++) photo[i]=0x8000;
        fit_image();
        next_frame=0;
        if (!image.animation) { picture_dispose(&image); view_close(&source); }
        page.mode=VIEW_PHOTO;
        page.picture=photo;
        return true;
    }
    int fd=open(path,O_RDONLY);
    if (fd<0) return false;
    bool ok=false;
    if (kind==UI_ROW_PHOTO)
    {
        stream_t *s=spare(144*1024) ? aligned_alloc(32,sizeof(*s)) : NULL;
        if (s && (photo=malloc(256*192*sizeof(*photo))))
        {
            memset(s,0,sizeof(*s));
            s->fd=fd;
            s->remaining=8*1024*1024;
            s->width=256;
            s->height=192;
            s->pixels=photo;
            ok=!strcasecmp(strrchr(path,'.'),".bmp") ? bmp(s) : jpeg(s);
        }
        free(s);
        page.mode=VIEW_PHOTO;
        page.picture=photo;
    }
    else
    {
        long size=lseek(fd,0,SEEK_END);
        if (!lseek(fd,0,SEEK_SET)) book=document(fd,size);
        if (book && kind==UI_ROW_LIST)
        {
            ok=lib_playlist(path,book);
            free(book); book=NULL;
        }
        else if (book) ok=open_book();
    }
    close(fd);
    if (!ok) pages_close();
    else
    {
        strcpy(filename,path);
        page.name=strrchr(filename,'/')+1;
        if (page.mode==VIEW_BOOK) pocket_book(path);
    }
    return ok;
}

void pages_words(const pl_now_t *now)
{
    pages_close();
    page.mode=VIEW_WORDS;
    page.page=-2;
    current=now->serial;
    if (now->loaded && spare(192*1024)) lyrics_load(&lyrics,now->path);
}

bool pages_sync(const pl_now_t *now)
{
    if (page.mode!=VIEW_WORDS) return false;
    if (current!=now->serial) pages_words(now);
    int index=lyrics_find(&lyrics,now->elapsed_ms);
    if (index==page.page) return false;
    page.page=index;
    page.pages=lyrics.count;
    for (int i=0;i<7;i++)
    {
        int k=index+i-3;
        page.line[i]=k>=0 && k<lyrics.count ? lyrics.lines[k].text : "";
    }
    return true;
}
