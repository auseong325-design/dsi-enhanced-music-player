// AVC byte streams (with or without AUD) and the elementary sound tracks
// carried by TS. Do not expand the file to a second stream on disk or in RAM.
#include "movie_annex.h"
#include "movie_avc.h"
#include "../../codecs/kjmp2/mp2.h"
#include "decoder.h"
#include <stdlib.h>
#include <string.h>

static bool put(iso_packet_t **v, uint32_t *n, uint32_t *capacity, uint32_t at, uint32_t size)
{
    if (*n==*capacity)
    {
        if (*capacity>=131072) return false;
        unsigned count=*capacity ? 2* *capacity : 256;
        void *p=realloc(*v,count*sizeof(**v));
        if (!p) return false;
        *v=p;
        *capacity=count;
    }
    (*v)[(*n)++]=(iso_packet_t){at,size};
    return true;
}

// at points to the final 00 00 01 of either a 3- or 4-byte prefix.
// first_mb_in_slice is Exp-Golomb coded. A leading one means MB zero.
bool annex_mark(annex_t *a, uint32_t at, const uint8_t *unit)
{
    iso_movie_t *m=a->movie;
    unsigned type=unit ? unit[0]&31 : 0;
    bool slice=type==1 || type==5;
    if (unit && ((unit[0]&0x80) || (!slice && (type<6 || type>12)))) return false;
    if (a->first==7 && !a->sps.size) a->sps=(iso_packet_t){a->nal,at-a->nal};
    if (a->first==8 && !a->pps.size) a->pps=(iso_packet_t){a->nal,at-a->nal};
    a->first=type;
    a->nal=at+3;
    if (slice && !(unit[1]&128))
        return a->picture && a->idr==(type==5); // another slice of the current frame
    if (a->picture)
    {
        uint32_t size=at-a->picture;
        if (size<5 || size>128*1024 || m->info.frames+m->info.packets>=200000 ||
            !put(&m->video,&m->info.frames,&a->video_cap,a->picture,
                 size|(a->idr ? 0x80000000u : 0))) return false;
        a->picture=0;
    }
    if (slice)
    {
        if (!a->sps.size || !a->pps.size || (!m->info.frames && type!=5)) return false;
        a->picture=at;
        a->idr=type==5;
    }
    return true;
}

static bool param(uint8_t *dst, unsigned *at, iso_packet_t src, const dpg_t *d, view_stream_t *file)
{
    if (src.size<2 || src.size>4096-2-*at ||
        !dpg_read_video(d,file,src.offset,dst+*at+2,src.size)) return false;
    while (src.size && !dst[*at+1+src.size]) --src.size;
    if (src.size<2) return false;
    dst[*at]=src.size>>8;
    dst[*at+1]=src.size;
    *at+=2+src.size;
    return true;
}

bool annex_finish(annex_t *a, dpg_t *d, view_stream_t *file)
{
    iso_movie_t *m=a->movie;
    iso_info_t *i=&m->info;
    if (!annex_mark(a,d->video_end,NULL) || !i->frames || a->sps.size<4 ||
        a->sps.size>4000 || a->pps.size>4000 || a->sps.size+a->pps.size+11>4096) return false;
    unsigned pos=6;
    uint8_t *config=calloc(1,a->sps.size+a->pps.size+11+16);
    if (!(m->config=config) || !param(config,&pos,a->sps,d,file) || pos<12) return false;
    config[0]=1;
    memcpy(config+1,config+9,3);
    config[4]=0xff;
    config[5]=0xe1;
    config[pos++]=1;
    if (!param(config,&pos,a->pps,d,file)) return false;
    i->bytes=pos;
    i->video=ISO_AVC;
    // A raw Annex B stream without VUI timing has no presentation clock.
    i->rate=25;
    i->scale=1;
    // h264bsd removes emulation-prevention bytes in place; keep a clean
    // configuration for all subsequent random seeks.
    memcpy(d->data,config,pos+16);
    if (!avc_probe(d->data,pos,&i->width,&i->height,&i->rate,&i->scale)) return false;
    free(d->data);
    d->data=NULL;
    return true;
}

static bool sound_frame(annex_t *a)
{
    iso_movie_t *m=a->movie;
    iso_info_t *i=&m->info;
    uint8_t *p=a->audio_header;
    unsigned n,hz=0,channels,type,skip=0;
    if (p[0]!=255) return false;
    if ((p[1]&0xf6)==0xf0)
    {
        static const uint16_t rates[]={0,0,0,48000,44100,32000,24000,22050,16000,12000,11025,8000};
        unsigned rate=(p[2]>>2)&15;
        if ((p[2]>>6)!=1 || rate>=12 || !(hz=rates[rate]) || (p[6]&3)) return false;
        channels=((p[2]&1)<<2)|(p[3]>>6);
        if (channels!=1 && channels!=2) return false;
        n=((p[3]&3)<<11)|(p[4]<<3)|(p[5]>>5);
        skip=(p[1]&1) ? 7 : 9;
        type=ISO_AAC;
    }
    else if ((n=mp2_packet(p,&hz)))
    {
        type=ISO_MP2;
        channels=2; // kjmp2 always emits stereo
    }
    else
    {
        unsigned index=(p[2]>>2)&3, version=(p[1]>>3)&3;
        static const unsigned rates[]={44100,48000,32000};
        if (index==3 || version==1) return false;
        hz=rates[index]>>(version==3 ? 0 : version==2 ? 1 : 2);
        channels=(p[3]>>6)==3 ? 1 : 2;
        n=mp3_packet_size(p,hz,channels);
        type=ISO_MP3;
    }
    if (n<=skip || n<7 || n-skip>2048 || i->frames+i->packets>=200000 ||
        (i->packets && (i->audio!=type || i->frequency!=hz || i->channels!=channels))) return false;
    i->audio=type;
    i->channels=channels;
    i->frequency=hz;
    if (!put(&m->audio,&i->packets,&a->audio_cap,a->audio_at+skip,n-skip)) return false;
    a->audio_at+=n;
    a->skip=n-7;
    a->have=0;
    return true;
}

// A PES or TS boundary may occur in any byte, including in the ADTS header.
bool annex_audio(annex_t *a, const uint8_t *data, size_t len)
{
    while (len)
    {
        unsigned n;
        if (a->skip)
        {
            n=a->skip<len ? a->skip : len;
            a->skip-=n;
        }
        else
        {
            n=7-a->have;
            if (n>len) n=len;
            memcpy(a->audio_header+a->have,data,n);
            a->have+=n;
            if (a->have==7 && !sound_frame(a)) return false;
        }
        data+=n;
        len-=n;
    }
    return true;
}
