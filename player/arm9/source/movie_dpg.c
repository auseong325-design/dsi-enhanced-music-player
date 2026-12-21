// MoonShell DPG0..4. The container supplies the clock, not the nominal
// frame rate in the MPEG elementary stream. Thumbnail files are never used.
// https://dpg4x.sourceforge.net/dpg.html
#include "movie_dpg.h"
#include "movie_avc.h"
#include "movie_annex.h"
#include "../../codecs/kjmp2/mp2.h"
#include <stdlib.h>
#include <string.h>

enum { CAP=128*1024, CHUNK=32*1024 };

// MPEG program streams interleave packet fragments, even within a single
// MP2 frame. Translate logical ES reads into the original file's byte ranges.
typedef struct { uint32_t video, audio; int32_t lead; } program_t;
_Static_assert(sizeof(program_t)==12 && sizeof(mpeg_piece_t)==8, "MPEG Rust layout");
extern bool music_program(void *,bool (*)(void *,uint32_t,uint8_t *,size_t),
                          bool (*)(void *,uint32_t,uint32_t),uint32_t,program_t *,mpeg_piece_t *,size_t,bool);

extern bool music_transport(void *,bool (*)(void *,uint32_t,uint8_t *,size_t),
                            bool (*)(void *,bool,const uint8_t *,size_t),uint32_t,uint32_t,
                            program_t *,mpeg_piece_t *,size_t,bool);

typedef struct {
    view_stream_t *file;
    annex_t annex;
    bool avc;
    dpg_t *d;
    uint32_t total, last, capacity;
} scan_t;

static bool read_index(void *ctx, uint32_t at, uint8_t *dst, size_t n)
{
    return view_read(((scan_t *)ctx)->file,at,dst,n);
}

// Consume pictures while Rust indexes the PES headers, so each FAT
// window is read once. Keep five bytes for a split picture start/type.
static bool video_bytes(scan_t *scan, uint32_t pos, const uint8_t *src, uint32_t n)
{
    dpg_t *d=scan->d;
    while (n)
    {
        unsigned tail=scan->total<5 ? scan->total : 5;
        unsigned take=n<CHUNK ? n : CHUNK;
        if (src) { memcpy(d->data+tail,src,take); src+=take; }
        else if (!view_read(scan->file,pos,d->data+tail,take)) return false;
        unsigned end=tail+take;
        for (unsigned i=0;i+6<=end;)
        {
            const uint8_t *b=d->data+i;
            if (b[2]>1) { i+=3; continue; }
            if (b[0] || b[1] || b[2]!=1) { ++i; continue; }
            uint32_t at=scan->total-tail+i;
            i+=4;
            if (at<=1 && b[3]!=0xb3) scan->avc=true;
            if (scan->avc)
            {
                if (!annex_mark(&scan->annex,at,b+3)) return false;
                continue;
            }
            if (b[3]) continue;
            unsigned type=(b[5]>>3)&7;
            if (!type || type>3 || (!d->frames && type!=1) || d->frames>=1000000 ||
                at-scan->last>CAP || (d->frames && at-scan->last<12)) return false;
            if (type==1)
            {
                if (d->keys==scan->capacity)
                {
                    if (scan->capacity>=65536) return false;
                    scan->capacity=scan->capacity ? 2*scan->capacity : 256;
                    void *more=realloc(d->index,scan->capacity*sizeof(*d->index));
                    if (!more) return false;
                    d->index=more;
                }
                d->index[d->keys++]=(mpeg_key_t){d->frames,at};
            }
            scan->last=at;
            ++d->frames;
        }
        if (end>5) memmove(d->data,d->data+end-5,5);
        scan->total+=take;
        pos+=take;
        n-=take;
    }
    return true;
}

static bool scan_video(void *ctx, uint32_t pos, uint32_t n)
{
    return video_bytes(ctx,pos,NULL,n);
}

static bool receive(void *ctx, bool audio, const uint8_t *data, size_t n)
{
    scan_t *scan=ctx;
    return audio ? annex_audio(&scan->annex,data,n) : video_bytes(scan,0,data,n);
}

static bool stream_read(const dpg_t *d, view_stream_t *s, uint32_t at, void *out, uint32_t n, bool audio)
{
    if (!d->pieces) return view_read(s,at,out,n);
    const mpeg_piece_t *p=d->pieces+(audio ? d->video_count : 0);
    unsigned count=audio ? d->audio_count : d->video_count;
    unsigned lo=0, hi=count;
    while (lo<hi)
    {
        unsigned mid=lo+(hi-lo)/2;
        if (p[mid].end>at) hi=mid;
        else lo=mid+1;
    }
    uint8_t *dst=out;
    while (n)
    {
        if (lo>=count || p[lo].end<=at) return false;
        uint32_t start=lo ? p[lo-1].end : 0;
        uint32_t take=p[lo].end-at;
        if (take>n) take=n;
        if (start>at) return false;
        uint32_t offset=p[lo].offset;
        if (offset&0x80000000)
        {
            // Full TS packets in one physical run. Skip the 4- or 8-byte
            // header between payloads, even when seeking into the middle.
            unsigned from=at-start, copied=0;
            offset=(offset&0x7fffffff)+from/184*d->stride;
            for (unsigned inner=from%184; copied<take; inner=0)
            {
                unsigned part=184-inner;
                if (part>take-copied) part=take-copied;
                if (!view_read(s,offset+inner,dst+copied,part)) return false;
                copied+=part;
                offset+=d->stride;
            }
        }
        else if (!view_read(s,offset+(at-start),dst,take)) return false;
        n-=take;
        at+=take;
        dst+=take;
        ++lo;
    }
    return true;
}

bool dpg_read_video(const dpg_t *d, view_stream_t *s, uint32_t pos, void *dst, uint32_t n)
{
    return stream_read(d,s,pos,dst,n,false);
}

bool dpg_read_audio(const dpg_t *d, view_stream_t *s, uint32_t pos, void *dst, uint32_t n)
{
    return stream_read(d,s,pos,dst,n,true);
}


void dpg_close(dpg_t *d)
{
    mpeg1_close(d->decoder);
    free(d->data);
    free(d->pieces);
    free(d->index);
    *d=(dpg_t){0};
}

bool dpg_audio(const dpg_t *d, view_stream_t *s, uint32_t *pos, uint32_t *size)
{
    uint8_t header[4];
    unsigned hz;
    if (*pos<d->audio_start || *pos>d->audio_end || d->audio_end-*pos<4 ||
        !dpg_read_audio(d,s,*pos,header,sizeof(header))) return false;
    *size=mp2_packet(header,&hz);
    return *size && hz==d->frequency && *size<=d->audio_end-*pos;
}

static bool range(uint32_t offset, uint32_t n, uint32_t size)
{
    return offset>=36 && offset<size && n && n<=size-offset;
}

static void restart(dpg_t *d, unsigned frame, unsigned pos)
{
    d->next=frame;
    d->origin=pos;
    d->limit=d->offset=0;
}

bool dpg_open(dpg_t *d, view_stream_t *s)
{
    uint8_t h[48];
    if (!view_read(s,0,h,sizeof(h)) || memcmp(h,"DPG",3) || h[3]<'0' || h[3]>'4') return false;
    d->scale=256;
    d->frames=view_u32(h+4);
    d->rate=view_u32(h+8);
    if (d->rate<=60) d->rate*=256;
    if (!d->frames || d->frames>1000000 || d->rate<256 || d->rate>60*256) return false;
    uint32_t a=view_u32(h+20), an=view_u32(h+24);
    uint32_t v=view_u32(h+28), vn=view_u32(h+32);
    if (!range(v,vn,s->size) || vn<16) return false;
    d->video_start=v;
    d->video_end=v+vn;
    if (an && !d->silent)
    {
        uint32_t n;
        if (!range(a,an,s->size) || (a<v+vn && v<a+an)) return false;
        d->audio_start=a;
        d->audio_end=a+an;
        d->frequency=view_u32(h+12);
        if (!dpg_audio(d,s,&a,&n)) return false;
    }
    if (h[3]>='2')
    {
        uint32_t at=view_u32(h+36), bytes=view_u32(h+40);
        if (range(at,bytes,s->size) && bytes%8==0 && bytes/8<=d->frames)
        {
            d->table=at;
            d->keys=bytes/8;
        }
    }
    d->data=malloc(CAP);
    if (!d->data) return false;
    unsigned n=vn<CHUNK ? vn : CHUNK;
    if (!view_read(s,v,d->data,n) || memcmp(d->data,"\0\0\1\xb3",4)) return false;
    d->w=(d->data[4]<<4)|(d->data[5]>>4);
    d->h=((d->data[5]&15)<<8)|d->data[6];
    d->decoder=mpeg1_open(d->data+4,n-4,d->w,d->h);
    restart(d,0,v);
    d->limit=n;
    return d->decoder!=NULL;
}

// Read one access unit, preserving unused input. The next picture may
// cross a packet or FAT cache boundary. DPG needs no initial pass.
static bool packet(dpg_t *d, view_stream_t *s, const uint8_t **src, unsigned *size)
{
    if (d->offset>CAP-CHUNK)
    {
        d->origin+=d->offset;
        d->limit-=d->offset;
        memmove(d->data,d->data+d->offset,d->limit);
        d->offset=0;
    }
    unsigned p=d->offset, first=0;
    for (;;)
    {
        while (p+4<=d->limit)
        {
            const uint8_t *b=d->data+p;
            if (b[2]>1) { p+=3; continue; }
            if (b[0] || b[1] || b[2]!=1) { ++p; continue; }
            if (!b[3])
            {
                if (first) goto found;
                first=p+4;
            }
            p+=4;
        }
        unsigned remaining=d->video_end-d->origin-d->limit;
        if (!remaining) { p=d->limit; break; }
        if (d->limit==CAP)
        {
            if (!d->offset) return false;
            d->origin+=d->offset;
            d->limit-=d->offset;
            p-=d->offset;
            if (first) first-=d->offset;
            memmove(d->data,d->data+d->offset,d->limit);
            d->offset=0;
        }
        unsigned n=CAP-d->limit;
        if (n>CHUNK) n=CHUNK;
        if (n>remaining) n=remaining;
        if (!stream_read(d,s,d->origin+d->limit,d->data+d->limit,n,false)) return false;
        d->limit+=n;
    }
found:
    if (!first || p-first<8) return false;
    *src=d->data+first;
    *size=p-first;
    d->offset=p;
    return true;
}

// MPEG-1 elementary and program streams have no DPG frame count.
// Index picture boundaries once, without buffering the file's contents.
bool mpeg_open(dpg_t *d, view_stream_t *s, bool program, iso_movie_t *mov)
{
    if (s->size>128*1024*1024) return false;
    d->data=malloc(CAP);
    if (!d->data) return false;
    scan_t scan={.file=s, .d=d, .annex={.movie=mov}};
    d->video_end=s->size;
    if (program || d->stride)
    {
        uint32_t capacity=s->size/128+16;
        if (capacity>131072) capacity=131072;
        d->pieces=malloc(capacity*sizeof(*d->pieces));
        program_t p;
        if (!d->pieces) return false;
        bool ok=d->stride ?
            music_transport(&scan,read_index,receive,s->size,d->stride,&p,d->pieces,capacity,d->silent) :
            music_program(&scan,read_index,scan_video,s->size,&p,d->pieces,capacity,d->silent);
        if (!ok || !p.video || p.video>capacity || p.audio>capacity-p.video) return false;
        void *small=realloc(d->pieces,(p.video+p.audio)*sizeof(*d->pieces));
        if (small) d->pieces=small;
        d->video_count=p.video;
        d->audio_count=p.audio;
        d->video_end=d->pieces[p.video-1].end;
        if (p.audio)
        {
            uint8_t a[4];
            d->audio_end=d->pieces[p.video+p.audio-1].end;
            if (d->stride)
            {
                if (scan.annex.skip || scan.annex.have || scan.annex.audio_at!=d->audio_end) return false;
                mov->info.delay=(int64_t)p.lead*mov->info.frequency/90000;
                d->delay=mov->info.delay;
            }
            else
            {
                if (!dpg_read_audio(d,s,0,a,4) || !mp2_packet(a,&d->frequency)) return false;
                d->delay=(int64_t)p.lead*d->frequency/90000;
            }
        }
    }
    else if (!scan_video(&scan,0,s->size)) return false;
    if (scan.avc) return scan.total==d->video_end && annex_finish(&scan.annex,d,s);
    if (!d->frames || scan.total!=d->video_end || scan.total-scan.last<12 ||
        scan.total-scan.last>CAP) return false;
    unsigned n=d->video_end<CHUNK ? d->video_end : CHUNK;
    if (n<16 || !stream_read(d,s,0,d->data,n,false) || memcmp(d->data,"\0\0\1\xb3",4))
        return false;
    d->w=(d->data[4]<<4)|(d->data[5]>>4);
    d->h=((d->data[5]&15)<<8)|d->data[6];
    unsigned code=d->data[7]&15;
    static const uint16_t rates[]={0,24000,24,25,30000,30,50,60000,60};
    if (!code || code>8) return false;
    d->rate=rates[code];
    d->scale=d->rate>=1000 ? 1001 : 1;
    d->decoder=mpeg1_open(d->data+4,n-4,d->w,d->h);
    if (!d->decoder) return false;
    restart(d,0,0);
    d->limit=n;
    return true;
}

static unsigned key_number(const dpg_t *d, unsigned target)
{
    unsigned lo=0, hi=d->keys;
    while (lo+1<hi)
    {
        unsigned mid=lo+(hi-lo)/2;
        if (d->index[mid].frame>target) hi=mid;
        else lo=mid;
    }
    return lo;
}

unsigned mpeg_key(const dpg_t *d, unsigned frame)
{
    return d->index ? d->index[key_number(d,frame)].frame : 0;
}

// Prefer a checked DPG2+ GOP entry. Early DPG files have no table. In
// those, scan the compressed bytes and decode only from the last I frame.
static bool jump(dpg_t *d, view_stream_t *s, unsigned target)
{
    if (d->index)
    {
        mpeg_key_t key=d->index[key_number(d,target)];
        restart(d,key.frame,key.at);
        return true;
    }
    unsigned frame=0, pos=d->video_start;
    if (d->saved && d->saved<=target) { frame=d->saved; pos=d->saved_at; }
    unsigned lo=0, hi=d->keys;
    while (lo<hi)
    {
        uint8_t key[8];
        unsigned mid=lo+(hi-lo)/2;
        if (!view_read(s,d->table+8*mid,key,8)) return false;
        unsigned which=view_u32(key), at=view_u32(key+4);
        if (which>target) { hi=mid; continue; }
        lo=mid+1;
        if (which<=frame || at>=d->video_end-d->video_start) continue;
        uint8_t code[4];
        if (view_read(s,d->video_start+at,code,4) && !memcmp(code,"\0\0\1",3) &&
            (code[3]==0 || code[3]==0xb3 || code[3]==0xb8))
        { frame=which; pos=d->video_start+at; }
    }
    restart(d,frame,pos);
    for (unsigned i=frame;i<=target;i++)
    {
        const uint8_t *p;
        unsigned n;
        if (!packet(d,s,&p,&n)) return false;
        if (((p[1]>>3)&7)==1) { frame=i; pos=d->origin+(unsigned)(p-d->data)-4; }
    }
    restart(d,frame,pos);
    return true;
}

bool dpg_picture(dpg_t *d, view_stream_t *s, unsigned target, bool reset, uint16_t *dst)
{
    if (target>=d->frames) return false;
    if (reset && (target || d->next) && !jump(d,s,target)) return false;
    // Two references are buffered. B pictures display immediately and
    // I/P pictures release the preceding reference. Flush the last one.
    while (d->next<d->frames && d->next<=target+1)
    {
        const uint8_t *p;
        unsigned n;
        if (!packet(d,s,&p,&n) || !mpeg1_decode(d->decoder,p,n,reset)) return false;
        if (((p[1]>>3)&7)==1)
        {
            d->saved=d->next;
            d->saved_at=d->origin+(unsigned)(p-d->data)-4;
        }
        ++d->next;
        reset=false;
    }
    const uint8_t *planes[3];
    mpeg1_planes(d->decoder,planes,target+1==d->frames);
    movie_yuv(dst,planes,d->w,d->h,(d->w+15)&~15u);
    return true;
}
