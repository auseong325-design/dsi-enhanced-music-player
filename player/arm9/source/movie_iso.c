#include "movie_iso.h"
#include "movie_avc.h"
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(iso_info_t)==68 && sizeof(iso_packet_t)==8, "MP4 Rust layout");
extern bool music_mp4(const uint8_t *,size_t,uint32_t,uint32_t,iso_info_t *,iso_packet_t *,iso_packet_t *,uint32_t *,bool);

void iso_movie_free(iso_movie_t *mov)
{
    free(mov->times);
    free(mov->config);
    free(mov->video);
    if (!mov->combined) free(mov->audio);
    *mov=(iso_movie_t){0};
}

typedef bool (*packet_read_t)(void *, uint32_t, uint8_t *, size_t);
extern bool music_packets(void *,packet_read_t,uint32_t,iso_info_t *,iso_packet_t *,uint32_t *,size_t,bool);

static bool packet_read(void *ctx, uint32_t at, uint8_t *dest, size_t n)
{
    return view_read(ctx,at,dest,n);
}

// Matroska and FLV have no MP4-style global sample table. The packet
// index is built in one forward pass, then trimmed to the actual size.
bool stream_movie_read(view_stream_t *s, iso_movie_t *mov, bool silent)
{
    enum { MAX_PACKETS=200000 };
    // Even a minimal Matroska Block takes at least six bytes. Cap scratch
    // memory independently of file size, without rereading the card on VFR.
    unsigned cap=s->size/6;
    if (!cap) return false;
    if (cap>MAX_PACKETS) cap=MAX_PACKETS;
    mov->combined=true;
    mov->video=malloc(cap*sizeof(*mov->video));
    mov->times=malloc(cap*sizeof(*mov->times));
    iso_info_t *i=&mov->info;
    if (!mov->video || !mov->times ||
        !music_packets(s,packet_read,s->size,i,mov->video,mov->times,cap,silent)) return false;
    if (!i->duration_ms) { free(mov->times); mov->times=NULL; }
    else
    {
        uint32_t *shorter=realloc(mov->times,i->frames*sizeof(*shorter));
        if (shorter) mov->times=shorter;
    }
    iso_packet_t *small=realloc(mov->video,(i->frames+i->packets)*sizeof(*small));
    if (small) mov->video=small;
    if (i->packets) mov->audio=mov->video+i->frames;
    if (!i->width && i->video==ISO_AVC)
    {
        if (!i->bytes || i->bytes>4096) return false;
        uint8_t *header=calloc(1,i->bytes+16);
        bool ok=header && view_read(s,i->header,header,i->bytes) &&
                avc_dimensions(header,i->bytes,&i->width,&i->height);
        free(header);
        if (!ok) return false;
    }
    return true;
}

static uint32_t big(const uint8_t *b)
{
    return ((uint32_t)b[0]<<24) | ((unsigned)b[1]<<16) | (b[2]<<8) | b[3];
}

// Only metadata is loaded into RAM. The file's media data stays on the card.
// No fragment, network, multiple data regions or external media references.
bool iso_movie_read(view_stream_t *s, iso_movie_t *mov, bool silent)
{
    uint32_t at=0, header=0, len=0, lo=0, hi=0;
    for (unsigned i=0; at<s->size; ++i)
    {
        uint8_t b[16];
        if (i>=4096 || !view_read(s,at,b,8)) return false;
        uint32_t size=big(b), h=8;
        if (size==1)
        {
            if (!view_read(s,at+8,b+8,8) || big(b+8)!=0) return false;
            size=big(b+12);
            h=16;
        }
        else if (!size) size=s->size-at;
        if (size<h || size>s->size-at) return false;
        if (!memcmp(b+4,"moov",4))
        {
            if (header) return false;
            header=at+h;
            len=size-h;
        }
        else if (!memcmp(b+4,"mdat",4))
        {
            if (lo) return false;
            lo=at+h;
            hi=at+size;
        }
        else if (!memcmp(b+4,"moof",4)) return false;
        at+=size;
    }
    if (!len || len>2*1024*1024 || !lo || hi<=lo) return false;
    uint8_t *moov=malloc(len);
    if (!moov) return false;
    iso_info_t *info=&mov->info;
    bool ok=view_read(s,header,moov,len) && music_mp4(moov,len,lo,hi,info,NULL,NULL,NULL,silent);
    if (ok)
    {
        mov->video=calloc(info->frames,sizeof(*mov->video));
        if (info->packets) mov->audio=calloc(info->packets,sizeof(*mov->audio));
        if (info->duration_ms) mov->times=calloc(info->frames,sizeof(*mov->times));
        ok=mov->video && (!info->packets || mov->audio) && (!info->duration_ms || mov->times) &&
           music_mp4(moov,len,lo,hi,info,mov->video,mov->audio,mov->times,silent);
        if (ok && info->bytes) info->header+=header;
    }
    free(moov);
    if (!ok) iso_movie_free(mov);
    return ok;
}
