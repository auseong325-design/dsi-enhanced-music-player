// Use the regular audio ring as the master clock. Video has its own FAT
// window so that fetching the next picture never evicts an MP2 packet.
#include "codecs.h"
#include "pages.h"
#include "../../arm9/source/movie_dpg.h"
#include "../../codecs/kjmp2/mp2.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t first,end,hz,frames,pos;
    mp2_state_t *mp2;
    int16_t pcm[1152*2];
    unsigned used;
    uint8_t packet[2048];
} sound_t;

static bool open_sound(decoder_t *d,track_info_t *info)
{
    uint8_t h[48];
    if (dio_read(d,h,sizeof(h))!=sizeof(h) || memcmp(h,"DPG",3) || h[3]<'0' || h[3]>'4') return false;
    uint32_t frames=view_u32(h+4), rate=view_u32(h+8);
    if (rate<=60) rate*=256;
    if (!frames || frames>1000000 || rate<256 || rate>60*256) return false;
    uint32_t at=view_u32(h+20), size=view_u32(h+24), video=view_u32(h+28), bytes=view_u32(h+32);
    if (video<36 || video>d->file_size || bytes<12 || bytes>d->file_size-video ||
        dio_seek(d,video,SEEK_SET) || dio_read(d,h+36,8)!=8 || memcmp(h+36,"\0\0\1\xb3",4)) return false;
    unsigned w=h[40]*16+(h[41]>>4), height=(h[41]&15)*256+h[42];
    if (!w || !height || (w|height)&1 || w>256 || height>192) return false;
    sound_t *s=d->priv=calloc(1,sizeof(*s));
    if (!s) return false;
    s->hz=32000;
    if (size)
    {
        if (at<36 || at>d->file_size || size<4 || size>d->file_size-at ||
            (at<video+bytes && video<at+size) || dio_seek(d,at,SEEK_SET)) return false;
        s->first=at; s->end=at+size;
        s->hz=view_u32(h+12);
        if (s->hz<16000 || s->hz>48000 || !(s->mp2=mp2_open())) return false;
    }
    uint64_t total=(uint64_t)frames*s->hz*256/rate;
    if (total>UINT32_MAX || !total) return false;
    s->used=1152;
    info->total_frames=s->frames=total;
    info->channels=2; info->rate=s->hz; info->bits=16;
    strcpy(info->codec,"DPG");
    return true;
}

static unsigned packet(sound_t *s,decoder_t *d)
{
    unsigned hz, pos=dio_tell(d);
    if (pos>s->end-4 || dio_read(d,s->packet,4)!=4) return 0;
    unsigned n=mp2_packet(s->packet,&hz);
    return n>=4 && hz==s->hz && n<=sizeof(s->packet) && n<=s->end-pos ? n : 0;
}

static int film_read(decoder_t *d,int16_t *out,int frames)
{
    sound_t *s=d->priv;
    if (frames<=0 || s->pos>=s->frames) return 0;
    if (frames>s->frames-s->pos) frames=s->frames-s->pos;
    if (s->mp2 && s->used==1152 && dio_tell(d)<s->end)
    {
        unsigned n=packet(s,d);
        if (!n || dio_read(d,s->packet+4,n-4)!=n-4 ||
            !mp2_decode(s->mp2,s->packet,n,s->pcm)) return -1;
        s->used=0;
    }
    if (s->used==1152) memset(out,0,frames*4);
    else
    {
        if (frames>1152-s->used) frames=1152-s->used;
        memcpy(out,s->pcm+s->used*2,frames*4);
        s->used+=frames;
    }
    s->pos+=frames;
    return frames;
}

static uint64_t film_seek(decoder_t *d,uint64_t frame)
{
    sound_t *s=d->priv;
    if (frame>s->frames) frame=s->frames;
    if (!s->mp2) return s->pos=frame;
    if (frame<s->pos || s->used!=1152)
    {
        dio_seek(d,s->first,SEEK_SET);
        s->pos=0;
    }
    mp2_reset(s->mp2);
    s->used=1152;
    while ((uint64_t)s->pos+1152<=frame)
    {
        unsigned n=packet(s,d);
        if (!n || dio_seek(d,n-4,SEEK_CUR)) break;
        s->pos+=1152;
    }
    return s->pos;
}

static void film_close(decoder_t *d)
{
    sound_t *s=d->priv;
    if (s) free(s->mp2);
    free(s);
}
const decoder_ops_t film_ops={.open = open_sound, .seek = film_seek, .close = film_close, .read16 = film_read};

static dpg_t movie;
static view_stream_t input={.fd=-1};
static uint32_t serial;
static int shown;
static uint16_t *pixels;

void film_stop(void)
{
    if (page.mode==VIEW_FILM) page=(ui_page_t){0};
    dpg_close(&movie);
    view_close(&input);
    free(pixels);
    pixels=NULL;
}

bool film_frame(const pl_now_t *now,void (*pump)(void))
{
    if (serial!=now->serial)
    {
        film_stop();
        serial=now->serial;
        shown=-1;
        if (!now->info || strcmp(now->info->codec,"DPG")) return false;
        codecs_trim();
        if (!view_open(&input,now->path,pump) || !dpg_open(&movie,&input) ||
            movie.w>256 || movie.h>192 || (movie.w|movie.h)&1 ||
            !(pixels=malloc(movie.w*movie.h*2))) film_stop();
    }
    if (!pixels) return false;
    int target=(uint64_t)now->elapsed_ms*movie.rate/256000;
    if (target>=movie.frames) target=movie.frames-1;
    if (target==shown) return false;
    if (!dpg_picture(&movie,&input,target,shown<0 || target<shown || target>shown+4,pixels))
    {
        film_stop();
        return false;
    }
    page.mode=VIEW_FILM;
    page.picture=pixels;
    page.pages=movie.w;
    page.page=movie.h;
    shown=target;
    return true;
}
