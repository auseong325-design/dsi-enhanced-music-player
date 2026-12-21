#include "movie_avc.h"
#include "../../codecs/h264bsd/h264bsd_decoder.h"
#include <stdlib.h>

// 8-bit limited-range YUV spans -35..66 after the 11-bit shift.
// A small biased table replaces six saturation tests per pixel.
static inline uint16_t rgb555(unsigned y, int r, int g, int b)
{
    static const uint8_t clip[128]={
        [40]=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
        16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,
        [72 ... 127]=31
    };
    int light=298*((int)y-16)+40*2048;
    return 0x8000 | clip[(light+r)>>11] | clip[(light+g)>>11]<<5 | clip[(light+b)>>11]<<10;
}

// Limit the reference planes before allocation. Support landscape and
// portrait CIF, fitting the LCD without a source-sized RGB intermediate.
bool movie_fit(unsigned w, unsigned h, unsigned *ow, unsigned *oh)
{
    if (!w || !h || ((w|h)&1) || w>640 || h>640 || w*h>640u*480) return false;
    if (w<=256 && h<=192) { *ow=w; *oh=h; }
    else if (3*w>=4*h) { *ow=256; *oh=2*((128*h+w/2)/w); }
    else { *ow=2*((96*w+h/2)/h); *oh=192; }
    return *ow && *oh;
}

static __attribute__((noinline)) void scaled_yuv(uint16_t *dst, const uint8_t *const *planes,
                                                 unsigned w, unsigned h, unsigned stride)
{
    unsigned width, height;
    if (!movie_fit(w,h,&width,&height)) return;
    uint16_t cols[256];
    for (unsigned x=0;x<width;x++) cols[x]=(2*x+1)*w/(2*width);
    for (unsigned y=0;y<height;y+=2)
    {
        unsigned a=(2*y+1)*h/(2*height), b=(2*y+3)*h/(2*height);
        const uint8_t *first=planes[0]+a*stride, *second=planes[0]+b*stride;
        unsigned row=((a+b+1)>>2)*(stride/2);
        for (unsigned x=0;x<width;x+=2)
        {
            unsigned i=cols[x], j=cols[x+1], c=row+((i+j+1)>>2);
            int cb=planes[1][c]-128, cr=planes[2][c]-128;
            int red=409*cr+128, green=-100*cb-208*cr+128, blue=516*cb+128;
            dst[x]=rgb555(first[i],red,green,blue);
            if (first[i]==first[j] && first[i]==second[i] && first[i]==second[j])
            {
                dst[x+1]=dst[width+x]=dst[width+x+1]=dst[x];
                continue;
            }
            dst[x+1]=rgb555(first[j],red,green,blue);
            dst[width+x]=rgb555(second[i],red,green,blue);
            dst[width+x+1]=rgb555(second[j],red,green,blue);
        }
        dst+=2*width;
    }
}

void movie_yuv(uint16_t *dst, const uint8_t *const *planes, unsigned w, unsigned h, unsigned stride)
{
    if (w>256 || h>192) { scaled_yuv(dst,planes,w,h,stride); return; }
    for (unsigned y=0; y<h; y+=2) {
        const uint8_t *luma=planes[0]+y*stride;
        const uint8_t *u=planes[1]+(y/2)*(stride/2);
        const uint8_t *v=planes[2]+(y/2)*(stride/2);
        for (unsigned x=0;x<w;x+=2) {
            int cb=u[x/2]-128, cr=v[x/2]-128;
            int r=409*cr+128, g=-100*cb-208*cr+128, b=516*cb+128;
            dst[x]=rgb555(luma[x],r,g,b);
            if (luma[x]==luma[x+1] && luma[x]==luma[stride+x] && luma[x]==luma[stride+x+1])
            {
                dst[x+1]=dst[w+x]=dst[w+x+1]=dst[x];
                continue;
            }
            dst[x+1]=rgb555(luma[x+1],r,g,b);
            dst[w+x]=rgb555(luma[stride+x],r,g,b);
            dst[w+x+1]=rgb555(luma[stride+x+1],r,g,b);
        }
        dst+=2*w;
    }
}

struct avc_reader {
    storage_t dec;
    unsigned w, h, stride, rows, nal_bytes;
    const uint8_t *picture;
    bool idr;
};

// h264bsd returns HDRS_RDY before consuming the corresponding VCL unit.
// Never loop on a corrupt NAL that claims to consume zero input.
static bool unit(avc_reader_t *v, uint8_t *src, unsigned len, bool picture)
{
    for (unsigned pass=0; pass<2; ++pass)
    {
        u32 count=0;
        u32 status=h264bsdDecode(&v->dec,src,len,0,&count);
        if (status==H264BSD_HDRS_RDY && !count && picture)
        {
            u32 crop=0, x=0, y=0, w=0, h=0;
            v->stride=h264bsdPicWidth(&v->dec)*16;
            v->rows=h264bsdPicHeight(&v->dec)*16;
            if (v->w>v->stride || v->h>v->rows || v->stride>640 || v->rows>640 ||
                v->stride*v->rows>640u*480) return false;
            h264bsdCroppingParams(&v->dec,&crop,&x,&w,&y,&h);
            if (crop && (x || y || w!=v->w || h!=v->h)) return false;
            if (!crop && (v->w!=v->stride || v->h!=v->rows)) return false;
            continue;
        }
        if (count!=len) return false;
        if (status==H264BSD_RDY) return true;
        if (!picture || status!=H264BSD_PIC_RDY || !v->stride || v->picture) return false;
        u32 id=0, idr=0, errors=0;
        v->picture=h264bsdNextOutputPicture(&v->dec,&id,&idr,&errors);
        v->idr=idr!=0;
        return v->picture && !errors;
    }
    return false;
}

void avc_close(avc_reader_t *v)
{
    if (v) h264bsdShutdown(&v->dec);
    free(v);
}

// avc1 stores its SPS and PPS in the avcC atom. Accept exactly one pair
// and keep geometry and decoded-picture memory fixed throughout the file.
avc_reader_t *avc_open(uint8_t *cfg, unsigned len, unsigned w, unsigned h)
{
    if (len<11 || cfg[0]!=1 || cfg[1]!=66 || (cfg[5]&31)!=1 || (w|h)&1) return NULL;
    avc_reader_t *v=calloc(1,sizeof(*v));
    if (!v) return NULL;
    if (h264bsdInit(&v->dec,1)!=0) { free(v); return NULL; }
    v->w=w;
    v->h=h;
    v->nal_bytes=(cfg[4]&3)+1;
    unsigned pos=6;
    for (unsigned type=7; type<=8; ++type)
    {
        if (type==8 && (pos>=len || cfg[pos++]!=1)) goto bad;
        if (len-pos<3) goto bad;
        unsigned n=(cfg[pos]<<8)|cfg[pos+1];
        pos+=2;
        if (!n || n>len-pos || (cfg[pos]&31)!=type || !unit(v,cfg+pos,n,false)) goto bad;
        pos+=n;
    }
    return v;
bad:
    avc_close(v);
    return NULL;
}

bool avc_dimensions(uint8_t *config, unsigned len, uint32_t *w, uint32_t *h)
{
    return avc_probe(config,len,w,h,NULL,NULL);
}

bool avc_probe(uint8_t *config, unsigned len, uint32_t *w, uint32_t *h, uint32_t *rate, uint32_t *scale)
{
    avc_reader_t *v=avc_open(config,len,0,0);
    if (!v) return false;
    bool ok=false;
    for (unsigned i=0;i<MAX_NUM_SEQ_PARAM_SETS;i++)
    {
        const seqParamSet_t *s=v->dec.sps[i];
        if (!s || s->frameCropLeftOffset || s->frameCropTopOffset ||
            s->frameCropRightOffset>=s->picWidthInMbs*8 ||
            s->frameCropBottomOffset>=s->picHeightInMbs*8) continue;
        *w=s->picWidthInMbs*16-s->frameCropRightOffset*2;
        *h=s->picHeightInMbs*16-s->frameCropBottomOffset*2;
        if (rate && scale && s->vuiParametersPresentFlag && s->vuiParameters &&
            s->vuiParameters->timingInfoPresentFlag)
        {
            uint32_t ticks=s->vuiParameters->numUnitsInTick;
            uint32_t hz=s->vuiParameters->timeScale;
            if (!ticks || ticks>1000000 || hz<2*ticks || hz>120*ticks) continue;
            unsigned a=hz,b=ticks*2;
            while (b) {unsigned rem=a%b; a=b; b=rem;}
            if (hz/a>1000000) continue;
            *rate=hz/a;
            *scale=ticks*2/a;
        }
        ok=true;
        break;
    }
    avc_close(v);
    return ok;
}

bool avc_picture(avc_reader_t *v, uint8_t *data, unsigned len, bool reset, bool annex, uint16_t *dst)
{
    v->picture=NULL;
    for (unsigned i=0; len; ++i)
    {
        if (i>=256) return false;
        unsigned n=0;
        if (annex)
        {
            if (len<4 || data[0] || data[1] || data[2]!=1) return false;
            data+=3;
            len-=3;
            while (n+3<=len && (data[n] || data[n+1] || data[n+2]!=1)) n++;
            if (n+3>len) n=len;
        }
        else
        {
            if (len<v->nal_bytes) return false;
            for (unsigned j=0; j<v->nal_bytes; ++j) n=(n<<8)|*data++;
            len-=v->nal_bytes;
        }
        if (!n || n>len || (data[0]&128)) return false;
        unsigned type=data[0]&31;
        if (type==1 || type==5)
        {
            unsigned used=n;
            if (annex) while (used && !data[used-1]) --used;
            if (!used || (reset && type!=5) || !unit(v,data,used,true)) return false;
        }
        else if (type!=6 && type!=9 && type!=12) return false;
        len-=n;
        data+=n;
    }
    if (!v->picture || (reset && !v->idr)) return false;
    if (dst)
    {
        unsigned area=v->stride*v->rows;
        const uint8_t *planes[]={v->picture,v->picture+area,v->picture+area+area/4};
        movie_yuv(dst,planes,v->w,v->h,v->stride);
    }
    return true;
}
