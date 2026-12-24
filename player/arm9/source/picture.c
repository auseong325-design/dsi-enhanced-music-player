// The music path supplies bounded scanline PNG and scaled JPEG. For the
// other formats only one Wuffs decoder and one frame are live at a time.
#include "picture.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define WUFFS_IMPLEMENTATION
#define WUFFS_CONFIG__STATIC_FUNCTIONS
#define WUFFS_CONFIG__AVOID_CPU_ARCH
#define WUFFS_CONFIG__MODULES
#define WUFFS_CONFIG__MODULE__BASE
#define WUFFS_CONFIG__MODULE__BMP
#define WUFFS_CONFIG__MODULE__GIF
#define WUFFS_CONFIG__MODULE__LZW
#define WUFFS_CONFIG__MODULE__JPEG
#define WUFFS_CONFIG__MODULE__PNG
#define WUFFS_CONFIG__MODULE__ADLER32
#define WUFFS_CONFIG__MODULE__CRC32
#define WUFFS_CONFIG__MODULE__DEFLATE
#define WUFFS_CONFIG__MODULE__ZLIB
#define WUFFS_CONFIG__MODULE__QOI
#define WUFFS_CONFIG__MODULE__VP8
#define WUFFS_CONFIG__MODULE__WEBP
#define WUFFS_CONFIG__MODULE__WBMP
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wattributes"
#endif
#include "../../codecs/wuffs/wuffs-v0.4.inc"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#ifdef MUSIC_NTR
#define PHOTO_PIXELS (256u*256u)
#else
#define PHOTO_PIXELS (1024u*1024u)
#endif
#define PHOTO_WORK (5u*1024u*1024u)
#define PHOTO_MAX_FILE (32u*1024u*1024u)

static bool feed(view_stream_t *s)
{
    if (s->pump) s->pump();
    return !view_cancelled();
}

typedef struct {
    view_stream_t *stream;
    picture_t *out;
    unsigned pos, end, row, shift;
    void *work;
} row_context_t;

extern bool music_png(void *ctx, uint16_t background,
                      bool (*read_exact)(void *,uint8_t *,size_t),
                      void *(*setup)(void *,uint32_t,uint32_t,size_t),
                      bool (*emit_row)(void *,const uint8_t *));

static bool png_bytes(void *ctx, uint8_t *data, size_t n)
{
    row_context_t *r = ctx;
    if (n > r->end - r->pos || !view_read(r->stream,r->pos,data,n)) return false;
    r->pos += n;
    return true;
}

static void *png_start(void *ctx, uint32_t w, uint32_t h, size_t bytes)
{
    row_context_t *r = ctx;
    picture_t *p = r->out;
    if (!w || !h || w > 8192 || h > 8192 || bytes > 512*1024 || r->work) return NULL;
    p->width=w;
    p->height=h;
    // Scaling while receiving the scanlines bounds the retained picture to
    // two MiB. A tall or narrow page keeps its aspect ratio to within a pixel.
    while (w*h > PHOTO_PIXELS || w > 2048 || h > 2048)
    {
        r->shift++;
        w=(w+1)/2;
        h=(h+1)/2;
    }
    p->pixels=(view_image_t){.px=malloc(2*w*h),.w=w,.h=h,.capacity=w*h};
    if (!p->pixels.px) return NULL;
    return r->work=calloc(1,bytes);
}

static bool png_emit(void *ctx, const uint8_t *row)
{
    row_context_t *r=ctx;
    unsigned y=r->row++;
    if (!(y&7) && !feed(r->stream)) return false;
    if (y & ((1u<<r->shift)-1)) return true;
    view_image_t *im=&r->out->pixels;
    uint16_t *out=im->px+(y>>r->shift)*im->w;
    for (unsigned x=0; x<im->w; x++)
    {
        const uint8_t *rgb=row+((x<<r->shift)*3);
        out[x]=0x8000|(rgb[0]>>3)|((rgb[1]>>3)<<5)|((rgb[2]>>3)<<10);
    }
    return true;
}

static uint16_t be16(const uint8_t *p) { return ((unsigned)p[0]<<8)|p[1]; }
static uint32_t read32(const uint8_t *p, bool le)
{
    return le ? view_u32(p) : ((uint32_t)be16(p)<<16)|be16(p+2);
}

static void orientation(picture_t *p, unsigned orient)
{
    // Mirror horizontally in source space before the clockwise rotation.
    static const uint8_t turn[8]={0,0,2,2,3,1,1,3};
    if (orient>0 && orient<=8)
    {
        p->mirror=orient==2 || orient==4 || orient==5 || orient==7;
        p->turn=turn[orient-1];
    }
}

static void exif(picture_t *p, view_stream_t *s, unsigned off, unsigned n)
{
    uint8_t h[14];
    if (n<16 || !view_read(s,off,h,14) || memcmp(h,"Exif\0\0",6)) return;
    bool le=!memcmp(h+6,"II*\0",4);
    if (!le && memcmp(h+6,"MM\0*",4)) return;
    uint32_t table=read32(h+10,le);
    if (table<8 || table>n-8 || !view_read(s,off+6+table,h,2)) return;
    unsigned count=le ? view_u16(h) : be16(h);
    if (count>512 || count*12>n-8-table) return;
    for (unsigned i=0;i<count;i++)
    {
        if (!view_read(s,off+8+table+12*i,h,12)) return;
        if ((le ? view_u16(h) : be16(h))==274 && (le ? view_u16(h+2) : be16(h+2))==3 &&
            read32(h+4,le)==1)
        {
            orientation(p,le ? view_u16(h+8) : be16(h+8));
            return;
        }
    }
}

// Read the SOF before allocating. Use TJpgDec's 1/2, 1/4 and 1/8 transforms
// for ordinary photos, avoiding an unscaled RGB work surface.
static int jpeg_header(picture_t *p, view_stream_t *s, uint32_t start, uint32_t length)
{
    uint32_t pos=start+2, end=start+length;
    uint8_t h[9];
    for (unsigned i=0; i<1024 && pos+4<=end; i++)
    {
        if (!view_read(s,pos,h,4) || h[0]!=255) break;
        if (h[1]==255) {pos++; continue;}
        unsigned size=be16(h+2);
        if (size<2 || size>end-pos-2) break;
        if (h[1]==0xe1) exif(p,s,pos+4,size-2);
        if (h[1]>=0xc0 && h[1]<=0xc2)
        {
            if (size<8 || !view_read(s,pos,h,9) || h[4]!=8) return 0;
            p->height=be16(h+5); p->width=be16(h+7);
            if (!p->width || !p->height || p->width>16384 || p->height>16384 ||
                p->width*p->height>64u*1024*1024) return 0;
            return h[1];
        }
        pos+=size+2;
    }
    return 0;
}

typedef struct {
    wuffs_base__image_decoder *dec;
    wuffs_base__image_decoder *(*create)(void);
    wuffs_base__io_buffer io;
    wuffs_base__pixel_buffer buf;
    wuffs_base__slice_u8 work;
    wuffs_base__frame_config frame;
    view_stream_t *stream;
    unsigned begin, at, end;
    uint16_t *canvas, *backup;
    uint8_t input[8192];
} codec_t;

static void release_codec(codec_t *c)
{
    if (!c) return;
    free(c->dec);
    free(c->work.ptr);
    free(c->canvas);
    free(c->backup);
    free(c);
}

void picture_dispose(picture_t *p)
{
    view_dispose(&p->pixels);
    release_codec(p->animation);
    *p=(picture_t){0};
}

static bool more(codec_t *c)
{
    if (!feed(c->stream) || c->io.meta.closed) return false;
    wuffs_base__io_buffer__compact(&c->io);
    unsigned len=sizeof(c->input)-c->io.meta.wi;
    if (len>c->end-c->at) len=c->end-c->at;
    if (!len || !view_read(c->stream,c->at,c->input+c->io.meta.wi,len)) return false;
    c->at+=len; c->io.meta.wi+=len;
    c->io.meta.closed=c->at==c->end;
    return true;
}

#define READ_CODEC(expr) do { \
    wuffs_base__status st; \
    do { st=(expr); } while (st.repr==wuffs_base__suspension__short_read && more(c)); \
    if (st.repr) return false; \
} while (0)

static bool header(codec_t *c, picture_t *p)
{
    wuffs_base__image_config ic;
    c->at=c->begin;
    c->io=(wuffs_base__io_buffer){.data=wuffs_base__make_slice_u8(c->input,sizeof(c->input))};
    if (!c->dec || !more(c)) return false;
    READ_CODEC(wuffs_base__image_decoder__decode_image_config(c->dec,&ic,&c->io));
    unsigned w=wuffs_base__pixel_config__width(&ic.pixcfg);
    unsigned h=wuffs_base__pixel_config__height(&ic.pixcfg);
    if (!w || !h || w>4096 || h>4096 || w*h>1536u*1024) return false;
#ifdef MUSIC_NTR
    if (w*h>128u*1024) return false;
#endif
    uint64_t need=wuffs_base__image_decoder__workbuf_len(c->dec).min_incl;
#ifdef MUSIC_NTR
    if (need>128u*1024) return false;
#endif
    if (need > PHOTO_WORK-2*w*h) return false;
    if (c->canvas)
    {
        // The stream could have changed between animation loops.
        if (p->width!=w || p->height!=h || need>c->work.len) return false;
        memset(c->canvas,0,2*w*h);
    }
    else
    {
        p->width=w; p->height=h;
        c->work=wuffs_base__make_slice_u8(calloc(1,need ? (size_t)need : 1),need);
        c->canvas=calloc(w*h,2);
        if (!c->work.ptr || !c->canvas) return false;
    }
    wuffs_base__pixel_config cfg;
    wuffs_base__pixel_config__set(&cfg,WUFFS_BASE__PIXEL_FORMAT__BGR_565,
                                   WUFFS_BASE__PIXEL_SUBSAMPLING__NONE,w,h);
    return !wuffs_base__pixel_buffer__set_from_slice(&c->buf,&cfg,
                     wuffs_base__make_slice_u8((uint8_t *)c->canvas,2*w*h)).repr;
}

static bool frame(codec_t *c, picture_t *p, bool animation)
{
    unsigned pixels=p->width*p->height;
    if (animation && wuffs_base__frame_config__disposal(&c->frame)==WUFFS_BASE__ANIMATION_DISPOSAL__RESTORE_PREVIOUS)
    {
        if (!c->backup && !(c->backup=malloc(pixels*2))) return false;
        memcpy(c->backup,c->canvas,2*pixels);
    }
    unsigned blend=animation && !wuffs_base__frame_config__overwrite_instead_of_blend(&c->frame)
                        ? WUFFS_BASE__PIXEL_BLEND__SRC_OVER : WUFFS_BASE__PIXEL_BLEND__SRC;
    READ_CODEC(wuffs_base__image_decoder__decode_frame(c->dec,&c->buf,&c->io,blend,c->work,NULL));
    view_image_t *im=&p->pixels;
    im->w=p->width; im->h=p->height; im->capacity=pixels;
    if (!animation)
    {
        im->px=c->canvas;
        c->canvas=NULL;
    }
    else if (!im->px && !(im->px=malloc(2*pixels))) return false;
    uint16_t *src=animation ? c->canvas : im->px;
    for (unsigned i=0; i<pixels; i++)
    {
        if (!(i&16383) && !feed(c->stream)) return false;
        uint16_t q=src[i];
        im->px[i]=0x8000 | (q>>11) | ((q>>1)&0x3e0) | ((q&31)<<10);
    }
    if (animation)
    {
        uint64_t delay=wuffs_base__frame_config__duration(&c->frame)/(WUFFS_BASE__FLICKS_PER_SECOND/1000);
        p->delay_ms=delay < 65 ? 65 : delay > 60000 ? 60000 : delay;
        switch (wuffs_base__frame_config__disposal(&c->frame))
        {
        case WUFFS_BASE__ANIMATION_DISPOSAL__RESTORE_PREVIOUS:
            memcpy(c->canvas,c->backup,2*pixels);
            break;
        case WUFFS_BASE__ANIMATION_DISPOSAL__RESTORE_BACKGROUND:
        {
            wuffs_base__rect_ie_u32 b=wuffs_base__frame_config__bounds(&c->frame);
            if (b.min_incl_x>b.max_excl_x || b.max_excl_x>im->w || b.max_excl_y>im->h) return false;
            for (unsigned y=b.min_incl_y; y<b.max_excl_y; y++)
                memset(c->canvas+y*im->w+b.min_incl_x,0,2*(b.max_excl_x-b.min_incl_x));
            break;
        }
        }
    }
    return true;
}

static const char *next_frame(codec_t *c)
{
    wuffs_base__status st;
    do {
        st=wuffs_base__image_decoder__decode_frame_config(c->dec,&c->frame,&c->io);
    } while (st.repr==wuffs_base__suspension__short_read && more(c));
    return st.repr;
}

bool picture_advance(picture_t *p)
{
    codec_t *c=p->animation;
    if (!c) return false;
    bool ok=frame(c,p,true);
    const char *result=ok ? next_frame(c) : "bad";
    if (result==wuffs_base__note__end_of_data && !view_cancelled())
    {
        free(c->dec);
        c->dec=c->create();
        if (header(c,p)) result=next_frame(c);
    }
    if (result) { release_codec(c); p->animation=NULL; }
    return ok;
}

typedef wuffs_base__image_decoder *(*alloc_codec_t)(void);

static bool decode(picture_t *p, view_stream_t *s, alloc_codec_t create,
                   unsigned offset, unsigned size, bool animate)
{
    codec_t *c=calloc(1,sizeof(*c));
    if (!c) return false;
    c->stream=s; c->at=c->begin=offset; c->end=offset+size;
    c->create=create;
    c->dec=create();
    bool ok=header(c,p) && !next_frame(c);
    // Above this size stick to frame one. Animated compositing may need
    // three 16-bit surfaces and repeated decoding competes with the music.
    animate=animate && ok && p->width*p->height<=256*256;
    if (ok) ok=frame(c,p,animate);
    if (ok && animate && !next_frame(c)) p->animation=c;
    else release_codec(c);
    return ok;
}

#define D(name) wuffs_##name##__decoder__alloc_as__wuffs_base__image_decoder

// acTL precedes IDAT in an animated PNG, irrespective of file suffix.
// Use the light row decoder for ordinary and high-resolution PNG files.
static bool apng(view_stream_t *s)
{
    uint8_t chunk[8];
    if (!view_read(s,16,chunk,8)) return false;
    uint32_t w=read32(chunk,false), h=read32(chunk+4,false);
    if (!w || !h || w>4096 || h>4096 || w*h>65536) return false;
    unsigned pos=33;
    for (int i=0;i<256 && pos<s->size && s->size-pos>=12;i++)
    {
        if (!view_read(s,pos,chunk,8)) return false;
        uint32_t n=read32(chunk,false);
        if (n>s->size-pos-12 || !memcmp(chunk+4,"IDAT",4)) return false;
        if (n==8 && !memcmp(chunk+4,"acTL",4)) return true;
        pos+=12+n;
    }
    return false;
}

static bool png(picture_t *p, view_stream_t *s, uint32_t pos, uint32_t size)
{
    row_context_t ctx={.stream=s,.out=p,.pos=pos,.end=pos+size};
    uint8_t type;
    if (!view_read(s,pos+28,&type,1)) return false;
    if (type==1) return decode(p,s,D(png),pos,size,false); // Adam7
    bool ok=music_png(&ctx,0xffff,png_bytes,png_start,png_emit);
    free(ctx.work);
    return ok && ctx.row==p->height;
}

#ifdef MUSIC_NTR
bool ntr_picture(picture_t *p, view_stream_t *s, bool gif)
{
    if (s->size<29 || s->size>8u*1024*1024) return false;
    return gif ? decode(p,s,D(gif),0,s->size,true) : png(p,s,0,s->size);
}
#endif

static bool icon(picture_t *p, view_stream_t *s, unsigned n)
{
    // Prefer the largest PNG or ordinary uncompressed DIB entry.
    if (!n || n>256 || n*16+6>s->size) return false;
    uint32_t best=0, start=0, size=0;
    uint8_t block[40];
    for (unsigned i=0;i<n;i++)
    {
        if (!view_read(s,6+16*i,block,16)) return false;
        unsigned w=block[0] ? block[0] : 256, h=block[1] ? block[1] : 256;
        uint32_t at=view_u32(block+12), len=view_u32(block+8);
        if (len<40 || at>s->size || len>s->size-at || w*h<=best) continue;
        if (!view_read(s,at,block,40)) return false;
        unsigned bits=view_u16(block+14);
        if (memcmp(block,"\211PNG\r\n\032\n",8) &&
            (view_u32(block)!=40 || (bits!=24 && bits!=32) || view_u32(block+16))) continue;
        best=w*h; start=at; size=len;
    }
    if (!best || !view_read(s,start,block,40)) return false;
    if (block[0]==137) return png(p,s,start,size);
    unsigned w=view_u32(block+4), h=view_u32(block+8)/2, step=view_u16(block+14)/8;
    if (!w || !h || w>256 || h>256 || w*h!=best || (step!=3 && step!=4)) return false;
    unsigned stride=(w*step+3)&~3u, mask=((w+31)/32)*4;
    if (size-40<stride*h) return false;
    uint8_t *row=malloc(stride+mask);
    uint16_t *dst=malloc(w*h*2);
    if (!row || !dst) {free(row); free(dst); return false;}
    bool ok=true, and_mask=size-40>=h*(stride+mask);
    for (unsigned y=0;y<h;y++)
    {
        if (!view_read(s,start+40+y*stride,row,stride) ||
            (and_mask && !view_read(s,start+40+h*stride+mask*y,row+stride,mask)))
        { ok=false; break; }
        for (unsigned x=0;x<w;x++)
        {
            uint8_t *rgb=row+x*step;
            dst[(h-1-y)*w+x]=and_mask && (row[stride+x/8] & (128>>(x&7))) ? 0xffff :
                                0x8000|(rgb[2]>>3)|((rgb[1]>>3)<<5)|((rgb[0]>>3)<<10);
        }
    }
    free(row);
    if (!ok) {free(dst);return false;}
    p->width=w;p->height=h;
    p->pixels=(view_image_t){.px=dst,.w=w,.h=h,.capacity=w*h};
    return true;
}

// Common TIFF photos, including those produced by scanners. Only chunky
// strips and a bounded first IFD are accepted.
static unsigned t16(const uint8_t *b, bool le) { return le ? view_u16(b) : be16(b); }
static bool t_field(view_stream_t *s, uint8_t *entry, bool le, unsigned idx, unsigned *out)
{
    unsigned len=read32(entry+4,le), type=t16(entry+2,le);
    if (idx>=len || len>65536 || (type!=3 && type!=4)) return false;
    unsigned bytes=type==3 ? 2 : 4, start=read32(entry+8,le);
    uint8_t data[4];
    if (len*bytes<=4) memcpy(data,entry+8+bytes*idx,bytes);
    else if (start>s->size || len*bytes>s->size-start ||
             !view_read(s,start+bytes*idx,data,bytes)) return false;
    *out=bytes==2 ? t16(data,le) : read32(data,le);
    return true;
}

typedef struct {
    view_stream_t *file;
    view_image_t *im;
    unsigned width, planes, bits, photo, predictor, step, row, length, used;
    bool le;
    uint8_t *data;
    uint16_t *palette;
} strip_t;
extern size_t music_tiff_work(void);
extern bool music_tiff_strip(void *,bool (*)(void *,uint32_t,uint8_t *,size_t),
                             bool (*)(void *,const uint8_t *,size_t),void *,
                             uint32_t,uint32_t,size_t,bool);

static bool t_input(void *ctx, uint32_t at, uint8_t *data, size_t n)
{
    strip_t *r=ctx;
    return feed(r->file) && view_read(r->file,at,data,n);
}

static void t_line(strip_t *r)
{
    unsigned y=r->row++;
    if (y%r->step) return;
    unsigned depth=r->bits, units=depth==16 ? 2 : 1;
    uint8_t *p=r->data;
    if (r->predictor==2)
    {
        unsigned delta=units*r->planes;
        if (depth==8)
            for (unsigned j=delta;j<r->length;j++) p[j]+=p[j-delta];
        else for (unsigned j=delta;j<r->length;j+=2)
        {
            unsigned v=t16(p+j,r->le)+t16(p+j-delta,r->le);
            p[j+!r->le]=v;
            p[j+r->le]=v>>8;
        }
    }
    uint16_t *dst=r->im->px+(y/r->step)*r->im->w;
    unsigned high=(depth==16 && r->le);
    for (unsigned x=0;x<r->width;x+=r->step)
    {
        uint8_t *q=p+(x*r->planes*depth)/8;
        if (r->photo==2)
        {
            q+=high;
            *dst++=0x8000|(q[0]>>3)|((q[units]>>3)<<5)|((q[2*units]>>3)<<10);
        }
        else
        {
            unsigned value=depth>=8 ? q[high] : (q[0]>>(8-depth-x*depth%8))&((1u<<depth)-1);
            if (r->palette) *dst++=r->palette[value];
            else
            {
                if (depth<8) value*=255/((1u<<depth)-1);
                *dst++=0x8000|((r->photo ? value : 255-value)>>3)*1057;
            }
        }
    }
}

static bool t_emit(void *ctx,const uint8_t *data,size_t n)
{
    strip_t *r=ctx;
    if (!feed(r->file)) return false;
    while (n)
    {
        unsigned take=r->length-r->used;
        if (take>n) take=n;
        memcpy(r->data+r->used,data,take);
        data+=take;
        r->used+=take;
        n-=take;
        if (r->used==r->length)
        {
            r->used=0;
            t_line(r);
        }
    }
    return true;
}

static bool t_packbits(view_stream_t *s, unsigned *pos, unsigned end, uint8_t *dst, unsigned size)
{
    unsigned at=*pos;
    while (size)
    {
        uint8_t b;
        if (at>=end || !view_read(s,at++,&b,1)) return false;
        if (b==128) continue;
        unsigned len=b>128 ? 257-b : b+1;
        if (len>size) return false;
        if (b>128)
        {
            if (at>=end || !view_read(s,at++,&b,1)) return false;
            memset(dst,b,len);
        }
        else
        {
            if (len>end-at || !view_read(s,at,dst,len)) return false;
            at+=len;
        }
        dst+=len;
        size-=len;
    }
    *pos=at;
    return true;
}

static bool tiff(picture_t *p, view_stream_t *s, const uint8_t *head)
{
    bool le=head[0]=='I';
    unsigned off=read32(head+4,le);
    uint8_t e[12], offsets[12]={0}, lengths[12]={0}, map[12]={0};
    if (!view_read(s,off,e,2)) return false;
    unsigned count=t16(e,le);
    if (!count || count>512 || count*12>s->size-off-2) return false;
    unsigned w=0,h=0,bits=1,photo=0,planes=1,rows=0,comp=1,predictor=1;
    for (unsigned i=0;i<count;i++)
    {
        if (!view_read(s,off+2+i*12,e,12)) return false;
        unsigned tag=t16(e,le), v=0;
        if (tag==273) memcpy(offsets,e,12);
        else if (tag==279) memcpy(lengths,e,12);
        else if (tag==320) memcpy(map,e,12);
        else if (tag==256 || tag==257 || tag==258 || tag==259 || tag==262 ||
                 tag==274 || tag==277 || tag==278 || tag==284 || tag==317 || tag==266 || tag==339)
        {
            if (!t_field(s,e,le,0,&v)) return false;
            switch (tag)
            {
            case 256:w=v;break;
            case 257:h=v;break;
            case 258:
                bits=v;
                if (read32(e+4,le)>4) return false;
                for (unsigned k=1;k<read32(e+4,le);k++)
                    if (!t_field(s,e,le,k,&v) || v!=bits) return false;
                break;
            case 259:comp=v;break;
            case 262:photo=v;break;
            case 274:orientation(p,v);break;
            case 277:planes=v;break;
            case 278:rows=v;break;
            case 317:predictor=v;break;
            case 266:case 284:case 339:if (v!=1) return false;break;
            }
        }
    }
    if (!w || !h || w>8192 || h>8192 || w*h>16*1024*1024 ||
        !(bits==1 || bits==2 || bits==4 || bits==8 || bits==16) ||
        !(comp==1 || comp==5 || comp==8 || comp==32946 || comp==32773) ||
        !(predictor==1 || (predictor==2 && bits>=8)) ||
        !((photo<2 && planes==1) || (photo==3 && planes==1 && bits<=8) ||
          (photo==2 && (planes==3 || planes==4) && bits>=8))) return false;
    if (!rows || rows>h) rows=h;
    unsigned step=1,dw=w,dh=h;
    while (dw*dh>PHOTO_PIXELS || dw>2048 || dh>2048) {step*=2;dw=(dw+1)/2;dh=(dh+1)/2;}
    p->width=w;p->height=h;
    p->pixels=(view_image_t){.px=malloc(dw*dh*2),.w=dw,.h=dh,.capacity=dw*dh};
    if (!p->pixels.px) return false;
    unsigned n=(w*planes*bits+7)/8;
    strip_t strip={.file=s,.im=&p->pixels,.width=w,.planes=planes,.bits=bits,.photo=photo,
                   .predictor=predictor,.step=step,.le=le,.length=n,.data=malloc(n)};
    if (!strip.data) return false;
    bool compressed=comp!=1 && comp!=32773,ok=false;
    void *work=compressed ? calloc(1,music_tiff_work()) : NULL;
    if (compressed && !work) goto done;
    if (photo==3)
    {
        unsigned colors=1u<<bits;
        strip.palette=calloc(colors,2);
        if (!strip.palette || t16(map+2,le)!=3 || read32(map+4,le)!=3*colors) goto done;
        for (unsigned i=0;i<3*colors;i++)
        {
            unsigned value;
            if (!t_field(s,map,le,i,&value)) goto done;
            strip.palette[i%colors]|=0x8000|((value>>11)<<(5*(i/colors)));
        }
    }
    for (unsigned y=0;y<h;y+=rows)
    {
        unsigned pos,len,lines=rows<h-y ? rows : h-y;
        if (!t_field(s,offsets,le,y/rows,&pos) || !t_field(s,lengths,le,y/rows,&len) ||
            pos>s->size || len>s->size-pos) goto done;
        if (compressed)
        {
            if (!music_tiff_strip(&strip,t_input,t_emit,work,pos,len,n*lines,comp==5) ||
                strip.row!=y+lines || strip.used) goto done;
            continue;
        }
        unsigned end=pos+len;
        for (unsigned i=0;i<lines;i++)
        {
            if (!(i&15) && !feed(s)) goto done;
            if (comp==1)
            {
                if (n>end-pos || (!(strip.row%step) && !view_read(s,pos,strip.data,n))) goto done;
                pos+=n;
            }
            else if (!t_packbits(s,&pos,end,strip.data,n)) goto done;
            t_line(&strip);
        }
    }
    ok=true;
done:
    free(strip.palette);
    free(strip.data);
    free(work);
    return ok;
}

// Camera originals can be much larger than the photo budget. Follow only
// small TIFF directories and explicit JPEG ranges, never decode sensor data.
typedef struct {
    uint32_t pos,len;
    unsigned area,sof;
    picture_t pic;
} embedded_t;

static void candidate(embedded_t *best, view_stream_t *s, unsigned pos, unsigned size,unsigned orient)
{
    uint8_t head[3];
    if (size<12 || size>PHOTO_MAX_FILE || pos>s->size || size>s->size-pos ||
        !view_read(s,pos,head,3) || memcmp(head,"\xff\xd8\xff",3)) return;
    picture_t found={0};
    orientation(&found,orient);
    int sof=jpeg_header(&found,s,pos,size);
    if (sof!=0xc0 && sof!=0xc2) return;
    unsigned area=found.width*found.height;
    if (sof==0xc2 && area>PHOTO_PIXELS) return;
    if (area>best->area) *best=(embedded_t){pos,size,area,sof,found};
}

static bool camera_preview(picture_t *p,view_stream_t *s,const uint8_t *h)
{
    embedded_t best={0};
    if (!memcmp(h,"FUJIFILMCCD-RAW ",16))
    {
        uint8_t pair[8];
        if (!view_read(s,84,pair,8)) return false;
        candidate(&best,s,read32(pair,false),read32(pair+4,false),1);
    }
    else
    {
        bool le=h[0]=='I';
        if ((!le && h[0]!='M') || h[1]!=h[0]) return false;
        unsigned magic=t16(h+2,le);
        if (magic!=42 && magic!=85 && magic!=0x4f52 && magic!=0x5352) return false;
        uint32_t queue[24]={read32(h+4,le)};
        unsigned count=1,orient=1,remaining=4096;
        for (unsigned index=0;index<count && !view_cancelled();index++)
        {
            unsigned pos=queue[index];
            bool seen=false;
            for (unsigned j=0;j<index;j++) if (queue[j]==pos) seen=true;
            uint8_t e[12];
            if (seen || pos<8 || !view_read(s,pos,e,2)) continue;
            unsigned num=t16(e,le);
            if (num>remaining || s->size-pos<6+num*12) continue;
            remaining-=num;
            unsigned jpg=0,size=0,strip=0,length=0,local=orient;
            for (unsigned k=0;k<num;k++)
            {
                if (!(k&63) && s->pump) s->pump();
                if (view_cancelled() || !view_read(s,pos+2+k*12,e,12)) return false;
                unsigned tag=t16(e,le),n=read32(e+4,le);
                if (tag==330)
                {
                    for (unsigned z=0;z<n && count<24;z++)
                    {
                        unsigned off;
                        if (!t_field(s,e,le,z,&off)) break;
                        if (off) queue[count++]=off;
                    }
                }
                else if (tag==46 && magic==85 && t16(e+2,le)==7)
                {jpg=read32(e+8,le);size=n;}
                else if (n==1 && (tag==513 || tag==514 || tag==273 || tag==279 || tag==274))
                {
                    unsigned v;
                    if (!t_field(s,e,le,0,&v)) continue;
                    if (tag==513) jpg=v;
                    else if (tag==514) size=v;
                    else if (tag==273) strip=v;
                    else if (tag==279) length=v;
                    else if (v>=1 && v<=8) local=v;
                }
            }
            if (!index) orient=local;
            if (jpg && size) candidate(&best,s,jpg,size,local);
            if (strip && length) candidate(&best,s,strip,length,local);
            if (count<24 && view_read(s,pos+2+num*12,e,4))
            {
                uint32_t next=read32(e,le);
                if (next) queue[count++]=next;
            }
        }
    }
    if (!best.area || view_cancelled()) return false;
    *p=best.pic;
    p->codec="RAW / JPEG";
    if (best.sof==0xc2) return decode(p,s,D(jpeg),best.pos,best.len,false);
    unsigned scale=0;
    while (scale<3 && (p->width>>scale)*(p->height>>scale)>PHOTO_PIXELS) scale++;
    bool ok=view_jpeg(&p->pixels,s,best.pos,best.len,p->width,p->height,scale);
    free(p->pixels.work);
    p->pixels.work=NULL;
    return ok;
}

bool picture_jpeg(picture_t *p, view_stream_t *s)
{
    uint8_t h[3];
    *p=(picture_t){0};
    return s->size>=4 && s->size<=PHOTO_MAX_FILE && view_read(s,0,h,3) && !memcmp(h,"\xff\xd8\xff",3) &&
           jpeg_header(p,s,0,s->size)==0xc0;
}

bool picture_refine(picture_t *p, view_stream_t *s)
{
    if (!p->preview) return false;
    // Keep the first view valid on cancellation or memory pressure.
    view_image_t im={0};
    if (!view_jpeg(&im,s,0,s->size,p->width,p->height,2))
    {
        view_dispose(&im);
        return false;
    }
    free(im.work); im.work=NULL;
    view_dispose(&p->pixels);
    p->pixels=im;
    p->preview=false;
    return true;
}

bool picture_load(picture_t *p, view_stream_t *s, const char *name, bool animate)
{
    picture_dispose(p);
    uint8_t h[16]={0};
    if (s->size<4 ||
        !view_read(s,0,h,s->size>sizeof(h) ? sizeof(h) : s->size)) return false;
    const char *ext=strrchr(name,'.');
    ext=ext ? ext+1 : "";
    bool ok=false;
    alloc_codec_t create=NULL;
    if ((!memcmp(h,"FUJIFILMCCD-RAW ",16) || !memcmp(h,"II",2) || !memcmp(h,"MM",2)) &&
        strcasecmp(ext,"tif") && strcasecmp(ext,"tiff"))
        ok=camera_preview(p,s,h);
    else if (s->size>PHOTO_MAX_FILE) return false;
    else if (!memcmp(h,"\xff\xd8\xff",3))
    {
        int sof=jpeg_header(p,s,0,s->size);
        p->codec=sof==0xc2 ? "JPEG P" : "JPEG";
        if (sof==0xc0)
        {
            unsigned scale=0;
            while (scale<3 && (p->width>>scale)*(p->height>>scale)>PHOTO_PIXELS) scale++;
            if (animate && scale==2 && p->width>=1536 && p->height>=1536)
            {
                p->preview=true;
                scale=3;
            }
            ok=view_jpeg(&p->pixels,s,0,s->size,p->width,p->height,scale);
            free(p->pixels.work); p->pixels.work=NULL;
            if (!ok && !view_cancelled() && p->width*p->height<=PHOTO_PIXELS)
            {
                view_dispose(&p->pixels);
                create=D(jpeg);
            }
        }
        else if (sof) create=D(jpeg);
    }
    else if (!memcmp(h,"\211PNG\r\n\032\n",8)) {
        if (animate && apng(s)) {p->codec="APNG";create=D(png);}
        else {p->codec="PNG";ok=png(p,s,0,s->size);}
    }
    else if (!memcmp(h,"GIF87a",6) || !memcmp(h,"GIF89a",6)) { p->codec="GIF"; create=D(gif); }
    else if (!memcmp(h,"BM",2)) { p->codec="BMP"; create=D(bmp); }
    else if (!memcmp(h,"RIFF",4) && !memcmp(h+8,"WEBP",4)) { p->codec="WebP"; create=D(webp); }
    else if (!memcmp(h,"qoif",4)) { p->codec="QOI"; create=D(qoi); }
    else if (!memcmp(h,"II*\0",4) || !memcmp(h,"MM\0*",4)) { p->codec="TIFF"; ok=tiff(p,s,h); }
    else if (!view_u16(h) && (view_u16(h+2)==1 || view_u16(h+2)==2) && view_u16(h+4))
    { p->codec="ICO"; ok=icon(p,s,view_u16(h+4)); }
    else if (!strcasecmp(ext,"wbmp")) { p->codec="WBMP"; create=D(wbmp); }
    else ok=raster_load(p,s,ext);
    if (create) ok=decode(p,s,create,0,s->size,animate && (create==D(gif) || create==D(png)));
    if (!ok || !p->pixels.px || !p->pixels.w || !p->pixels.h || view_cancelled())
    {
        picture_dispose(p);
        return false;
    }
    return true;
}
