// PCM WAV. Read packed samples straight into the caller's output buffer.
// Widen backwards, so even 24-bit stereo needs no second staging buffer.
#include "decoder.h"
#include <stdlib.h>
#include <string.h>

typedef struct { long start, end; unsigned stride, bytes; } wave_t;
static unsigned le16(const uint8_t *p) { return p[0] | p[1]<<8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p+2)<<16; }

static bool wav_open(decoder_t *d, track_info_t *info)
{
    uint8_t b[40];
    if (dio_read(d,b,12)!=12 || memcmp(b,"RIFF",4) || memcmp(b+8,"WAVE",4)) return false;
    uint32_t size=le32(b+4);
    if (size<4 || size>(uint32_t)(d->file_size-8)) return false;
    long end=size+8;
    unsigned stride=0;
    for (unsigned i=0;i<256 && dio_tell(d)<=end-8;i++)
    {
        if (dio_read(d,b,8)!=8) return false;
        uint32_t n=le32(b+4);
        long pos=dio_tell(d);
        if (n>(uint32_t)(end-pos)) return false;
        if (!memcmp(b,"fmt ",4))
        {
            if (n<16 || dio_read(d,b,16)!=16) return false;
            unsigned format=le16(b),ch=le16(b+2),rate=le32(b+4),bits=le16(b+14);
            stride=le16(b+12);
            if (format==0xfffe)
            {
                static const uint8_t pcm[]={1,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
                if (n<40 || dio_read(d,b+16,24)!=24 || le16(b+16)<22 ||
                    le16(b+18)!=bits || memcmp(b+24,pcm,16)) return false;
            }
            else if (format!=1) return false;
            if (ch<1 || ch>2 || rate<8000 || rate>48000 || !bits || bits>32 ||
                bits%8 || stride!=bits/8*ch || le32(b+8)!=rate*stride) return false;
            info->rate=rate;
            info->channels=ch;
            info->bits=bits;
        }
        else if (!memcmp(b,"data",4))
        {
            if (!stride || !n || n%stride) return false;
            wave_t *w=malloc(sizeof(*w));
            if (!w) return false;
            *w=(wave_t){pos,pos+n,stride,info->bits/8};
            d->priv=w;
            strcpy(info->codec,"WAV");
            info->total_frames=n/stride;
            info->kbps=info->rate*stride*8/1000;
            info->gapless=true;
            return true;
        }
        if (dio_seek(d,pos+n+(n&1),SEEK_SET)) return false;
    }
    return false;
}

static int pcm_read(decoder_t *d,void *out,int frames)
{
    wave_t *w=d->priv;
    unsigned left=(w->end-dio_tell(d))/w->stride;
    if (frames<=0 || !left) return 0;
    if ((unsigned)frames>left) frames=left;
    unsigned n=frames*w->stride;
    return dio_read(d,out,n)==n ? frames : -1;
}

static int wav_read(decoder_t *d,int32_t *out,int frames)
{
    wave_t *w=d->priv;
    int got=pcm_read(d,out,frames);
    if (got<=0 || w->bytes==4) return got; // native little-endian ARM9
    for (unsigned i=got*w->stride/w->bytes;i--;)
    {
        const uint8_t *p=(const uint8_t *)out+i*w->bytes;
        uint32_t v=w->bytes==1 ? (uint32_t)(p[0]^128)<<24 :
                   w->bytes==2 ? (uint32_t)le16(p)<<16 :
                   ((uint32_t)p[2]<<24 | (uint32_t)le16(p)<<8);
        out[i]=(int32_t)v;
    }
    return got;
}

static int wav_s16(decoder_t *d,int16_t *out,int frames)
{
    wave_t *w=d->priv;
    if (w->bytes>2) return -1;
    int got=pcm_read(d,out,frames);
    if (got>0 && w->bytes==1)
        for (unsigned i=got*w->stride;i--;)
            out[i]=((int)((uint8_t *)out)[i]-128)*256;
    return got;
}

static uint64_t wav_seek(decoder_t *d,uint64_t frame)
{
    wave_t *w=d->priv;
    unsigned count=(w->end-w->start)/w->stride;
    if (frame>count) frame=count;
    dio_seek(d,w->start+(uint32_t)frame*w->stride,SEEK_SET);
    return frame;
}
static void wav_close(decoder_t *d) { free(d->priv); }
const decoder_ops_t wav_ops={wav_open,wav_read,wav_seek,wav_close,wav_s16};
