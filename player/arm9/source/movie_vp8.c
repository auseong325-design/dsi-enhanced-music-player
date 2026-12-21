// VP8 is built with the portable, single-threaded libvpx backend.
// No postprocessing or full-size RGB frame is required.
#include "movie_vp8.h"
#include "movie_avc.h"
#include "vpx/vp8dx.h"
#include "vpx/vpx_decoder.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    vpx_codec_ctx_t ctx;
    unsigned width, height;
} vp8_reader_t;

void *movie_vp8_open(unsigned w, unsigned h)
{
    vp8_reader_t *v=calloc(1,sizeof(*v));
    if (!v) return NULL;
    vpx_codec_dec_cfg_t cfg={.threads=1,.w=w,.h=h};
    if (vpx_codec_dec_init(&v->ctx,vpx_codec_vp8_dx(),&cfg,0)!=VPX_CODEC_OK)
    {free(v);return NULL;}
    v->width=w;
    v->height=h;
    return v;
}

void movie_vp8_close(void *codec)
{
    vp8_reader_t *v=codec;
    if (v) vpx_codec_destroy(&v->ctx);
    free(v);
}

bool movie_vp8_decode(void *codec, const uint8_t *src, unsigned n, bool reset, uint16_t *dst)
{
    vp8_reader_t *v=codec;
    if (!v || n<3 || (src[0]&8) || !(src[0]&16)) return false;
    if (!(src[0]&1))
    {
        if (n<10 || memcmp(src+3,"\x9d\x01\x2a",3) ||
            view_u16(src+6)!=v->width || view_u16(src+8)!=v->height) return false;
    }
    else if (reset) return false;
    if (vpx_codec_decode(&v->ctx,src,n,NULL,0)!=VPX_CODEC_OK) return false;
    vpx_codec_iter_t it=NULL;
    const vpx_image_t *im=vpx_codec_get_frame(&v->ctx,&it);
    if (!im || im->fmt!=VPX_IMG_FMT_I420 || im->d_w!=v->width || im->d_h!=v->height ||
        im->stride[0]<(int)v->width || im->stride[1]*2!=im->stride[0] || im->stride[1]!=im->stride[2])
        return false;
    if (dst)
    {
        const uint8_t *planes[]={im->planes[0],im->planes[1],im->planes[2]};
        movie_yuv(dst,planes,v->width,v->height,im->stride[0]);
    }
    return true;
}

static bool dimensions(iso_info_t *i)
{
    unsigned w,h;
    return i->rate && i->scale && i->rate<=1000000 && i->scale<=100000 &&
           i->rate>=i->scale && i->rate<=60*i->scale &&
           movie_fit(i->width,i->height,&w,&h);
}

bool ivf_read(view_stream_t *s, iso_movie_t *mov)
{
    uint8_t h[32];
    if (!view_read(s,0,h,sizeof(h)) || memcmp(h,"DKIF\0\0\x20\0VP80",12)) return false;
    iso_info_t *i=&mov->info;
    i->video=ISO_VP8;
    i->width=view_u16(h+12);
    i->height=view_u16(h+14);
    i->rate=view_u32(h+16);
    i->scale=view_u32(h+20);
    i->frames=view_u32(h+24);
    if (!dimensions(i) || !i->frames || i->frames>200000 || i->frames>(s->size-32)/15) return false;
    mov->video=malloc(i->frames*sizeof(*mov->video));
    if (!mov->video) return false;
    uint32_t pos=32, initial=0;
    for (unsigned j=0;j<i->frames;j++)
    {
        if (!view_read(s,pos,h,15)) return false;
        unsigned bytes=view_u32(h);
        pos+=12;
        if (!j) initial=view_u32(h+4);
        if (view_u32(h+8) || view_u32(h+4)-initial!=j || bytes<3 || bytes>128*1024 || bytes>s->size-pos)
            return false;
        mov->video[j]=(iso_packet_t){pos,bytes|((h[12]&1) ? 0 : 0x80000000u)};
        pos+=bytes;
    }
    return pos==s->size;
}

static unsigned number(char **s)
{
    unsigned n=0;
    while (**s>='0' && **s<='9')
    {
        if (n>100000) return 0;
        n=10*n+**s-'0'; ++*s;
    }
    return n;
}

// Plain YUV4MPEG2, constant frame size and 8-bit progressive 4:2:0.
// An optional per-frame tag line is bounded before advancing to its data.
bool y4m_read(view_stream_t *s, iso_movie_t *mov)
{
    char line[512];
    unsigned n=s->size<sizeof(line) ? s->size : sizeof(line);
    if (n<16 || !view_read(s,0,line,n) || memcmp(line,"YUV4MPEG2 ",10)) return false;
    char *limit=memchr(line,'\n',n);
    if (!limit || limit<line+10) return false;
    *limit=0;
    iso_info_t *i=&mov->info;
    i->video=ISO_Y4M;
    for (char *p=line+10;*p;)
    {
        char *next=strchr(p,' ');
        if (next) *next++=0;
        char *val=p+1;
        switch (*p)
        {
        case 'W': i->width=number(&val);break;
        case 'H': i->height=number(&val);break;
        case 'F':
            i->rate=number(&val);
            if (*val++!=':') return false;
            i->scale=number(&val);
            break;
        case 'I': if (strcmp(val,"p") && strcmp(val,"?")) return false;break;
        case 'C':
            if (strcmp(val,"420") && strcmp(val,"420jpeg") && strcmp(val,"420mpeg2") &&
                strcmp(val,"420paldv")) return false;
            break;
        }
        if (!next) break;
        p=next;
    }
    if (!dimensions(i)) return false;
    unsigned bytes=i->width*i->height*3/2;
    unsigned pos=(unsigned)(limit-line)+1, max=(s->size-pos)/(6+bytes);
    if (!max || max>200000 || !(mov->video=malloc(max*sizeof(*mov->video)))) return false;
    while (pos<s->size)
    {
        if (i->frames>=max || !view_read(s,pos,line,6) || memcmp(line,"FRAME",5)) return false;
        if (line[5]=='\n') pos+=6;
        else
        {
            n=s->size-pos<sizeof(line) ? s->size-pos : sizeof(line);
            if (line[5]!=' ' || !view_read(s,pos,line,n) || !(limit=memchr(line,'\n',n))) return false;
            pos+=(unsigned)(limit-line)+1;
        }
        if (bytes>s->size-pos) return false;
        mov->video[i->frames++]=(iso_packet_t){pos,bytes|0x80000000u};
        pos+=bytes;
    }
    return i->frames>0;
}
