// Local video playback. The audible sample sets the presentation clock.
// MJPEG/RGB pictures can be skipped. AVC and MPEG-4 I/P frames need intervening
// references, but only the visible frame needs a colour conversion.
#include "movie.h"
#include "movie_iso.h"
#include "movie_vp8.h"
#include "movie_dpg.h"
#include "../../codecs/opus/movie_opus.h"
#include "../../codecs/tremor/movie_vorbis.h"
#include "../../codecs/kjmp2/mp2.h"
#include "movie_avc.h"
#include "../../codecs/helix_aac/aacdec.h"
#include "../../codecs/xvid/m4v.h"
#include "audio_out.h"
#include "player.h"
#include "player_buffers.h"
#include "preferences.h"
#include "resampler.h"
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t offset, sample, frame; } checkpoint_t;
enum { STEP = 32, PCM_CHUNK = 1024, LOOKAHEAD = 24000, MAX_PACKET = 128*1024,
       SCAN_TIME = OUT_RATE_NUM/(60*OUT_RATE_DEN) };

static struct {
    movie_t ui;
    void (*wait)(void);
    view_stream_t video, audio;
    unsigned w, h, depth, shift, video_id, audio_id, channels, frequency;
    uint32_t frames, start, end, idx, entries, video_at, audio_at;
    uint32_t next_frame, audio_left, audio_pos, pcm_at, valid, cursor, decode_time;
    uint64_t clock, total, produced, base, step;
    uint32_t fraction;
    checkpoint_t *points;
    uint8_t *line, *packet_buf, *vop;
    void *m4v, *vp8;
    avc_reader_t *avc;
    uint32_t extra, extra_bytes;
    bool reset;
    dpg_t dpg;
    mp2_state_t *mp2;
    HMP3Decoder mp3;
    HAACDecoder aac;
    iso_movie_t iso;
    unsigned spf, silent_lead;
    int16_t *out, *source;
    int16_t previous[2], next[2];
    uint16_t *next_pixels;
    bool owns, top_down, audio_done, pending, warmup;
} film = {.video.fd = -1, .audio.fd = -1};

const movie_t *movie_state(void) { return &film.ui; }

static bool id(const uint8_t *p, const char *s) { return !memcmp(p,s,4); }

static bool packet(const uint8_t *p, unsigned stream, bool video)
{
    if (p[0] != '0' + stream/10 || p[1] != '0' + stream%10) return false;
    return video ? p[2]=='d' && (p[3]=='b' || p[3]=='c') : p[2]=='w' && p[3]=='b';
}

static bool chunk(view_stream_t *s, uint32_t *pos, uint32_t end, uint8_t h[8],
                  uint32_t *data, uint32_t *size)
{
    if (*pos > end || end - *pos < 8 || !view_read(s,*pos,h,8)) return false;
    *data = *pos + 8;
    *size = view_u32(h+4);
    if (*size > end - *data) return false;
    *pos = *data + *size + (*size & 1);
    return true;
}

static bool read_stream(unsigned index, uint32_t pos, uint32_t end)
{
    uint8_t h[8], info[48], fmt[40];
    uint32_t data, n;
    bool header = false;
    while (pos < end)
    {
        if (!chunk(&film.video,&pos,end,h,&data,&n)) return false;
        if (id(h,"strh"))
        {
            if (n < sizeof(info) || !view_read(&film.video,data,info,sizeof(info))) return false;
            header = true;
        }
        else if (header && id(h,"strf"))
        {
            if (n < 16 || !view_read(&film.video,data,fmt,n < 40 ? n : 40)) return false;
            if (id(info,"vids"))
            {
                if (film.frames || n < 40 || view_u16(fmt+12) != 1) return false;
                film.w = view_u32(fmt+4);
                uint32_t h_raw = view_u32(fmt+8);
                film.top_down = h_raw > INT32_MAX;
                film.h = film.top_down ? 0u - h_raw : h_raw;
                if (!film.w || !film.h || film.w > 1024 || film.h > 768) return false;
                while (film.w >> film.shift > 256 || film.h >> film.shift > 192) film.shift++;
                if (!(film.w >> film.shift) || !(film.h >> film.shift)) return false;
                film.depth = view_u16(fmt+14);
                if (view_u32(fmt+16)==0 && (film.depth==16 || film.depth==24 || film.depth==32))
                    film.ui.raw = true;
                else if (id(fmt+16,"XVID") || id(fmt+16,"xvid") || id(fmt+16,"DIVX") ||
                         id(fmt+16,"DX50") || id(fmt+16,"FMP4") || id(fmt+16,"MP4V") ||
                         id(fmt+16,"mp4v"))
                {
                    if ((film.w|film.h)&1) return false;
                    film.ui.m4v=true;
                    // AVI segment muxers can store the video object layer in
                    // BITMAPINFOHEADER trailing data instead of packet zero.
                    if (n>40 && n<=40+4096)
                    {
                        film.extra=data+40;
                        film.extra_bytes=n-40;
                    }
                }
                else if (!id(fmt+16,"MJPG") && !id(fmt+16,"jpeg") && !id(fmt+16,"mjpg")) return false;
                film.ui.scale = view_u32(info+20);
                film.ui.rate = view_u32(info+24);
                film.frames = view_u32(info+32);
                film.video_id = index;
                if (!film.frames || film.frames > 1000000 || !film.ui.scale || film.ui.scale > 100000 ||
                    film.ui.rate < film.ui.scale || film.ui.rate > 1000000 || film.ui.rate > 60 * film.ui.scale) return false;
                film.ui.duration = (uint64_t)film.frames * film.ui.scale * 1000 / film.ui.rate;
                // A single legacy OpenDML segment. The PC tool splits longer movies.
                return film.ui.duration > 0 && film.ui.duration <= 12*3600000;
            }
            if (id(info,"auds") && !film.ui.sound && !film.ui.silent_fallback)
            {
                film.channels = view_u16(fmt+2);
                film.frequency = view_u32(fmt+4);
                film.audio_id = index;
                if (film.channels < 1 || film.channels > 2 ||
                    film.frequency < 8000 || film.frequency > 48000) return false;
                if (view_u16(fmt)==0x50 && n>=20 && view_u16(fmt+16)>=2 && view_u16(fmt+18)==2)
                {
                    film.ui.mp2=true;
                    film.spf=1152;
                    film.channels=2; // mono MP2 synthesis duplicates the first channel
                }
                else if (view_u16(fmt)==0x55)
                {
                    film.ui.mp3=true;
                    film.spf=film.frequency>=32000 ? 1152 : 576;
                }
                else if (view_u16(fmt)!=1 || view_u16(fmt+14)!=16 ||
                         view_u16(fmt+12)!=2*film.channels) return false;
                film.ui.sound = true;
            }
            return true;
        }
    }
    return false;
}

static bool avi_headers(void)
{
    uint8_t riff[12], h[8], tag[4];
    view_stream_t *s = &film.video;
    if (!view_read(s,0,riff,12) || !id(riff,"RIFF") || !id(riff+8,"AVI ") ||
        view_u32(riff+4) != s->size-8) return false;
    uint32_t pos=12, data, n, streams=0;
    while (pos < s->size)
    {
        if (!chunk(s,&pos,s->size,h,&data,&n)) return false;
        if (id(h,"idx1") && n && n%16==0)
        {
            film.idx = data;
            film.entries = n/16;
        }
        if (!id(h,"LIST") || n<4 || !view_read(s,data,tag,4)) continue;
        if (id(tag,"movi")) { film.start = data+4; film.end = data+n; }
        if (!id(tag,"hdrl")) continue;
        uint32_t at=data+4, end=data+n;
        while (at < end)
        {
            if (!chunk(s,&at,end,h,&data,&n)) return false;
            if (id(h,"LIST") && n>=4 && view_read(s,data,tag,4) && id(tag,"strl") &&
                (streams>=100 || !read_stream(streams++,data+4,data+n))) return false;
        }
    }
    return film.frames && film.start && film.end > film.start;
}

static void packet_sound(const iso_info_t *i)
{
    film.ui.sound=i->audio!=0;
    film.ui.mp3=i->audio==ISO_MP3;
    film.ui.mp2=i->audio==ISO_MP2;
    film.ui.opus=i->audio==ISO_OPUS;
    film.ui.vorbis=i->audio==ISO_VORBIS;
    if (film.ui.vorbis) film.spf=1; // variable overlap length from each packet
    if (film.ui.opus) film.spf=i->packet_samples;
    if (film.ui.mp2) film.spf=1152;
    film.ui.aac=i->audio==ISO_AAC;
    film.channels=i->channels;
    film.frequency=i->frequency;
    if (film.ui.mp3) film.spf=film.frequency>=32000 ? 1152 : 576;
    if (film.ui.aac) film.spf=1024;
}

static bool packet_clock(void);
static bool mpeg_headers(const uint8_t tag[4])
{
    dpg_t *d=&film.dpg;
    d->silent=film.ui.silent_fallback;
    if (!memcmp(tag,"DPG",3)) { if (!dpg_open(d,&film.video)) return false; }
    else if (!mpeg_open(d,&film.video,tag[3]==0xba,&film.iso)) return false;
    if (film.iso.video) return packet_clock();
    if (film.iso.audio) packet_sound(&film.iso.info);
    film.ui.mpeg1=true;
    film.ui.mpeg2=mpeg1_is_mpeg2(d->decoder);
    film.w=d->w;
    film.h=d->h;
    film.frames=d->frames;
    film.ui.scale=d->scale;
    film.ui.rate=d->rate;
    film.ui.duration=(uint64_t)d->frames*d->scale*1000/d->rate;
    if (d->frequency)
    {
        film.ui.mp2=film.ui.sound=true;
        film.frequency=d->frequency;
        film.channels=2;
        film.spf=1152;
    }
    return film.ui.duration && film.ui.duration<=12*3600000;
}

static bool packet_headers(const uint8_t tag[4])
{
    bool stream=id(tag,"\x1a\x45\xdf\xa3") || !memcmp(tag,"FLV",3);
    bool silent=film.ui.silent_fallback;
    bool ok=id(tag,"DKIF") ? ivf_read(&film.video,&film.iso) :
            id(tag,"YUV4") ? y4m_read(&film.video,&film.iso) :
            stream ? stream_movie_read(&film.video,&film.iso,silent) :
                     iso_movie_read(&film.video,&film.iso,silent);
    return ok && packet_clock();
}

static bool packet_clock(void)
{
    const iso_info_t *i=&film.iso.info;
    film.ui.m4v=i->video==ISO_M4V;
    film.ui.avc=i->video==ISO_AVC;
    film.ui.vp8=i->video==ISO_VP8;
    film.ui.y4m=i->video==ISO_Y4M;
    film.extra=i->header;
    film.extra_bytes=i->bytes;
    film.w=i->width;
    film.h=i->height;
    if (!film.w || !film.h || film.w>1024 || film.h>768) return false;
    while (film.w>>film.shift > 256 || film.h>>film.shift > 192) film.shift++;
    if (!(film.w>>film.shift) || !(film.h>>film.shift)) return false;
    film.ui.rate=i->rate;
    film.ui.scale=i->scale;
    film.frames=i->frames;
    film.ui.duration=i->duration_ms ? i->duration_ms : (uint64_t)i->frames*i->scale*1000/i->rate;
    packet_sound(i);
    return film.ui.duration>0 && film.ui.duration<=12*3600000;
}

// Optional sparse seek table, twelve bytes per 32 video packets. Never use
// an index entry as the length of a read. Recheck actual chunk boundaries.
static void index_movie(void)
{
    if (!film.entries || film.entries > 3000000) return;
    checkpoint_t *points = calloc((film.frames+STEP-1)/STEP,sizeof(*points));
    if (!points) return;
    unsigned frame=0, samples=0;
    checkpoint_t key={film.start,0,0};
    uint32_t last=0, origin=film.start-4;
    for (uint32_t i=0; i<film.entries; i++)
    {
        uint8_t e[16];
        if (!view_read(&film.video,film.idx+i*16,e,16)) goto bad;
        uint32_t off = view_u32(e+8), size = view_u32(e+12);
        if (i==0 && off==film.start) origin=0;
        if (off > film.end-origin || off+origin < film.start ||
            off+origin < last || film.end-(off+origin)<8 || size>film.end-(off+origin)-8) goto bad;
        last=off+origin+8+size;
        if (packet(e,film.video_id,true))
        {
            if (frame>=film.frames) goto bad;
            if (size && (!film.ui.m4v || (view_u32(e+4)&0x10)))
                key=(checkpoint_t){off+origin,samples,frame};
            if (!(frame%STEP)) points[frame/STEP]=key;
            frame++;
        }
        if (film.ui.sound && packet(e,film.audio_id,false))
            samples += film.spf ? (size ? film.spf : 0) : size/(2*film.channels);
    }
    if (frame != film.frames) goto bad;
    film.points = points;
    return;
bad:
    free(points);
}

static void restart_cursor(bool video, unsigned frame, uint32_t sample)
{
    if (film.ui.mpeg1 && (video || !film.iso.audio))
    {
        if (video) { film.next_frame=frame; film.reset=true; }
        else
        {
            film.audio_at=film.dpg.audio_start;
            film.pcm_at=0;
        }
        return;
    }
    if (film.iso.video || film.iso.audio)
    {
        if (video)
        {
            while (frame && (film.m4v || film.avc || film.vp8) && !(film.iso.video[frame].size & 0x80000000)) --frame;
            film.video_at=film.next_frame=frame;
            film.reset=true;
        }
        else
        {
            if (film.ui.vorbis)
            {
                // Prime the decoder with the one preceding window. No packet
                // reads are needed to locate a variable-size Vorbis block.
                unsigned k=1;
                film.pcm_at=film.audio_left=0;
                while (k<film.iso.info.packets)
                {
                    unsigned frames=film.iso.audio[k].size>>16;
                    if (sample<film.pcm_at+frames) break;
                    film.pcm_at+=frames;
                    k++;
                }
                film.audio_at=k-1;
                film.warmup=true;
                return;
            }
            // A short overlap covers AAC's transform and MP3's bit reservoir.
            unsigned lead=film.aac ? 2 : 24;
            unsigned k=film.spf ? sample/film.spf : 0;
            film.audio_at=k>lead ? k-lead : 0;
            film.pcm_at=film.audio_at*film.spf;
            film.audio_left=0;
            if (!film.spf && film.channels)
                while (film.audio_at<film.iso.info.packets)
                {
                    unsigned n=film.iso.audio[film.audio_at].size/(film.channels*2);
                    if (film.pcm_at+n>sample) break;
                    film.pcm_at+=n;
                    ++film.audio_at;
                }
        }
        return;
    }
    unsigned k = film.points ? frame / STEP : 0;
    if (!video)
    {
        // MP3 seeks need a bit reservoir and synthesis history. Decode a
        // short pre-roll and discard it before writing the first sample.
        unsigned lead = 24*film.spf;
        unsigned earliest = sample > lead ? sample-lead : 0;
        while (k && film.points[k].sample > earliest) --k;
    }
    checkpoint_t p = k ? film.points[k] : (checkpoint_t){film.start,0,0};
    if (video) { film.video_at=p.offset; film.next_frame=p.frame; film.reset=true; }
    else { film.audio_at=p.offset; film.pcm_at=p.sample; film.audio_left=0; }
}

static bool rgb_frame(uint32_t pos, uint32_t size)
{
    unsigned bytes=film.depth/8, stride=(film.w*bytes+3)&~3u;
    if (stride*film.h > size) return false;
    view_image_t *im = &film.ui.image;
    unsigned jump=1u<<film.shift;
    for (unsigned y=0; y<im->h; ++y)
    {
        unsigned row=film.top_down ? y*jump : film.h-1-y*jump;
        if (!view_read(&film.video,pos+row*stride,film.line,stride)) return false;
        const uint8_t *p=film.line;
        uint16_t *out=im->px+y*im->w;
        for (unsigned x=0; x<im->w; ++x, p+=bytes*jump)
        {
            if (bytes==2)
            {
                uint16_t c=view_u16(p);
                out[x]=0x8000 | ((c&31)<<10) | (c&992) | ((c>>10)&31);
            }
            else out[x]=0x8000 | (p[2]>>3) | ((p[1]>>3)<<5) | ((p[0]>>3)<<10);
        }
    }
    return true;
}

static bool picture(uint32_t frame)
{
    if (film.ui.mpeg1)
    {
        if (!dpg_picture(&film.dpg,&film.video,frame,film.reset,film.ui.image.px)) return false;
        film.next_frame=frame+1;
        film.reset=false;
        return true;
    }
    uint8_t h[8];
    uint32_t pos,n,prior=0,prior_size=0;
    while (film.video_at < (film.iso.video ? film.frames : film.end))
    {
        if (film.iso.video)
        {
            const iso_packet_t *p=&film.iso.video[film.video_at++];
            pos=p->offset;
            n=p->size & 0x7fffffff;
        }
        else
        {
            if (!chunk(&film.video,&film.video_at,film.end,h,&pos,&n)) return false;
            if (id(h,"LIST") && n>=4) { film.video_at=pos+4; continue; }
            if (!packet(h,film.video_id,true)) continue;
        }
        bool show=film.next_frame++ >= frame;
        if (film.ui.y4m)
        {
            if (!show) continue;
            unsigned area=film.w*film.h;
            if (n!=area+area/2 || !view_read(&film.video,pos,film.vop,n)) return false;
            const uint8_t *planes[]={film.vop,film.vop+area,film.vop+area+area/4};
            movie_yuv(film.ui.image.px,planes,film.w,film.h,film.w);
            return true;
        }
        if (film.vp8)
        {
            if (!n || n>MAX_PACKET || !view_read(&film.video,pos,film.vop,n)) return false;
            memset(film.vop+n,0,16);
            if (!movie_vp8_decode(film.vp8,film.vop,n,film.reset,show ? film.ui.image.px : NULL)) return false;
            film.reset=false;
            if (show) return true;
            continue;
        }
        if (film.avc)
        {
            if (!n || n>MAX_PACKET || !dpg_read_video(&film.dpg,&film.video,pos,film.vop,n)) return false;
            memset(film.vop+n,0,16);
            if (!avc_picture(film.avc,film.vop,n,film.reset,film.iso.config!=NULL,show ? film.ui.image.px : NULL)) return false;
            film.reset=false;
            if (show) return true;
            continue;
        }
        if (film.m4v)
        {
            if (n)
            {
                uint32_t prefix=film.next_frame==1 ? film.extra_bytes : 0;
                if (n>MAX_PACKET-prefix ||
                    (prefix && !view_read(&film.video,film.extra,film.vop,prefix)) ||
                    !view_read(&film.video,pos,film.vop+prefix,n)) return false;
                memset(film.vop+n+prefix,0,16);
                if (!m4v_decode(film.m4v,film.vop,n+prefix,film.reset)) return false;
                film.reset=false;
            }
            if (!show) continue;
            if (film.reset) return false;
            const uint8_t *planes[3];
            unsigned stride;
            m4v_planes(film.m4v,planes,&stride);
            movie_yuv(film.ui.image.px,planes,film.w,film.h,stride);
            return true;
        }
        // An empty AVI packet repeats the preceding picture, including
        // one passed over while catching up or seeking from a checkpoint.
        if (!show)
        {
            if (n) { prior=pos; prior_size=n; }
            continue;
        }
        if (!n && prior_size) { pos=prior; n=prior_size; }
        if (!n)
        {
            if (film.pending && film.ui.shown)
                memcpy(film.ui.image.px,film.next_pixels,film.ui.image.capacity*2);
            return film.ui.shown != 0;
        }
        if (film.ui.raw) return rgb_frame(pos,n);
        if (n>4*1024*1024 || !view_jpeg(&film.ui.image,&film.video,pos,n,film.w,film.h,film.shift))
            return false;
        return film.ui.image.w == (film.w>>film.shift) && film.ui.image.h == (film.h>>film.shift);
    }
    return false;
}

// An independent cursor follows only audio packets. Frame counts are per
// channel, including for mono. Silent video uses the same SPU timebase.
static bool samples(uint32_t skip)
{
    uint8_t h[8];
    unsigned width=film.channels*2;
    while (film.ui.sound && !film.audio_done)
    {
        if (film.audio_left)
        {
            uint32_t count=film.audio_left/width;
            if (skip > film.pcm_at)
            {
                uint32_t delta=skip-film.pcm_at;
                if (delta>count) delta=count;
                film.pcm_at+=delta;
                film.audio_pos+=delta*width;
                film.audio_left-=delta*width;
                continue;
            }
            if (count>PCM_CHUNK) count=PCM_CHUNK;
            if (!view_read(&film.audio,film.audio_pos,film.source,count*width)) return false;
            if (film.iso.info.audio==ISO_BE)
                for (unsigned j=0; j<count*film.channels; ++j)
                    film.source[j]=(int16_t)__builtin_bswap16((uint16_t)film.source[j]);
            film.pcm_at+=count;
            film.audio_pos+=count*width;
            film.audio_left-=count*width;
            film.valid=count;
            film.cursor=0;
            return true;
        }
        uint32_t pos,n;
        if (film.ui.mpeg1 && !film.iso.audio)
        {
            pos=film.audio_at;
            if (pos==film.dpg.audio_end) break;
            if (!dpg_audio(&film.dpg,&film.audio,&pos,&n)) return false;
            film.audio_at+=n;
            if (film.pcm_at+2*film.spf<=skip) { film.pcm_at+=film.spf; continue; }
        }
        else if (film.iso.audio)
        {
            if (film.audio_at>=film.iso.info.packets) break;
            const iso_packet_t *p=&film.iso.audio[film.audio_at++];
            pos=p->offset;
            n=p->size;
        }
        else
        {
            if (film.audio_at>=film.end) break;
            if (!chunk(&film.audio,&film.audio_at,film.end,h,&pos,&n)) return false;
            if (id(h,"LIST") && n>=4) { film.audio_at=pos+4; continue; }
            if (!packet(h,film.audio_id,false)) continue;
        }
        if (film.ui.vorbis)
        {
            unsigned frames=film.warmup ? 0 : n>>16;
            n&=65535;
            if (!n || n>VORBIS_PACKET || !view_read(&film.audio,pos,film.packet_buf,n) ||
                !movie_vorbis_frame(film.packet_buf,n,film.source,frames)) return false;
            film.warmup=false;
            film.valid=frames;
            film.cursor=skip>film.pcm_at ? skip-film.pcm_at : 0;
            film.pcm_at+=frames;
            if (film.cursor<film.valid) return true;
            film.valid=film.cursor=0;
            continue;
        }
        if (film.spf)
        {
            if (!n) continue;
            if (n>2048) return false;
            if (film.ui.mpeg1 || film.dpg.stride)
            {
                if (!dpg_read_audio(&film.dpg,&film.audio,pos,film.packet_buf,n)) return false;
            }
            else if (!view_read(&film.audio,pos,film.packet_buf,n)) return false;
            memset(film.packet_buf+n,0,16);
            uint8_t *p=film.packet_buf;
            int left=n;
            if (film.ui.opus)
            {
                if (!movie_opus_frame(p,n,film.source,film.spf)) return false;
            }
            else if (film.mp2)
            {
                unsigned hz;
                if (n<4 || mp2_packet(p,&hz)!=n || hz!=film.frequency ||
                    !mp2_decode(film.mp2,p,n,film.source)) return false;
            }
            else if (film.aac)
            {
                AACFrameInfo info;
                if (n>AAC_MAINBUF_SIZE || AACDecode(film.aac,&p,&left,film.source)!=ERR_AAC_NONE)
                    return false;
                AACGetLastFrameInfo(film.aac,&info);
                if (info.nChans!=film.channels || info.sampRateOut!=film.frequency ||
                    info.outputSamps!=film.spf*film.channels) return false;
            }
            else
            {
                if (n<4 || mp3_packet_size(p,film.frequency,film.channels)!=(int)n) return false;
                if (film.pcm_at+25*film.spf<=skip) { film.pcm_at+=film.spf; continue; }
                int result=MP3Decode(film.mp3,&p,&left,film.source,0);
                if (result!=ERR_MP3_NONE && result!=ERR_MP3_MAINDATA_UNDERFLOW) return false;
                if (result==ERR_MP3_MAINDATA_UNDERFLOW) memset(film.source,0,film.spf*film.channels*2);
            }
            film.valid=film.spf;
            film.cursor=skip>film.pcm_at ? skip-film.pcm_at : 0;
            film.pcm_at+=film.spf;
            if (film.cursor<film.valid) return true;
            film.valid=film.cursor=0;
            continue;
        }
        if (n % width) return false;
        film.audio_pos=pos;
        film.audio_left=n;
    }
    film.audio_done=true;
    return true;
}

static bool next_sample(int16_t dst[2])
{
    if (film.silent_lead)
    {
        --film.silent_lead;
        dst[0]=dst[1]=0;
        return true;
    }
    if (film.cursor==film.valid && !film.audio_done && !samples(0)) return false;
    if (film.audio_done) dst[0]=dst[1]=0;
    else
    {
        const int16_t *p=film.source+film.cursor++*film.channels;
        dst[0]=p[0];
        dst[1]=p[film.channels-1];
    }
    return true;
}

// At most one input frame is consumed per output frame below the SPU
// rate. Keep a stereo run in registers until either buffer ends. The
// 32-bit carry is exactly the integer part of the old Q32 phase sum.
static void stereo_run(int16_t *restrict out, unsigned count)
{
    uint32_t phase=film.fraction, step=(uint32_t)film.step;
    int a=film.previous[0], b=film.previous[1], c=film.next[0], d=film.next[1];
    const int16_t *p=film.source+film.cursor*2;
    do
    {
        int frac=phase>>17;
        *out++=a+(((c-a)*frac)>>15);
        *out++=b+(((d-b)*frac)>>15);
        phase+=step;
        if (phase<step)
        {
            a=c; b=d;
            c=*p++; d=*p++;
        }
    } while (--count);
    film.previous[0]=a; film.previous[1]=b;
    film.next[0]=c; film.next[1]=d;
    film.fraction=phase;
    film.cursor=(unsigned)(p-film.source)/2;
}

// 48 kHz stereo (including Opus) runs a little faster than the SPU.
// Advance one frame plus the carry on each step. Leave the last input
// frame to the general path so a second advance can cross a packet safely.
static unsigned stereo_down(int16_t *restrict out, unsigned count)
{
    uint32_t phase=film.fraction, step=(uint32_t)film.step;
    int a=film.previous[0], b=film.previous[1], c=film.next[0], d=film.next[1];
    const int16_t *p=film.source+film.cursor*2, *end=film.source+(film.valid-1)*2;
    int16_t *start=out;
    do
    {
        int frac=phase>>17;
        *out++=a+(((c-a)*frac)>>15);
        *out++=b+(((d-b)*frac)>>15);
        phase+=step;
        if (phase<step) { c=*p++; d=*p++; }
        a=c; b=d;
        c=*p++; d=*p++;
    } while (--count && p<end);
    film.previous[0]=a; film.previous[1]=b;
    film.next[0]=c; film.next[1]=d;
    film.fraction=phase;
    film.cursor=(unsigned)(p-film.source)/2;
    return (unsigned)(out-start)/2;
}

// Priming runs with the SPU paused. During playback cap each decode
// burst, otherwise a busy stereo decoder can chase a moving FIFO target
// for long enough to miss an entire button press. Allow two refreshes
// between checks of the picture queue. A single refresh starves AAC on
// 320x240 material and moves the picture past its presentation time.
static bool refill(bool priming)
{
    uint64_t started=audio_frames_played();
    unsigned chunks=(LOOKAHEAD+PCM_CHUNK-1)/PCM_CHUNK;
    while (chunks-- && film.produced<film.total && audio_fifo_level()<LOOKAHEAD && audio_fifo_space()>=PCM_CHUNK)
    {
        uint64_t left=film.total-film.produced;
        unsigned count=left>PCM_CHUNK ? PCM_CHUNK : (unsigned)left;
        if (!film.ui.sound) memset(film.out,0,count*4);
        else for (unsigned i=0; i<count; )
        {
            if (film.channels==2 && !film.silent_lead && (film.step>>32)==1 && film.cursor+1<film.valid)
            {
                i+=stereo_down(film.out+2*i,count-i);
                continue;
            }
            if (film.channels==2 && !film.silent_lead && film.step<=UINT32_MAX && film.cursor<film.valid)
            {
                unsigned n=film.valid-film.cursor;
                if (n>count-i) n=count-i;
                stereo_run(film.out+2*i,n);
                i+=n;
                continue;
            }
            int frac=film.fraction>>17;
            for (unsigned c=0; c<2; ++c)
                film.out[i*2+c]=film.previous[c]+(((film.next[c]-film.previous[c])*frac)>>15);
            ++i;
            uint64_t phase=film.fraction+film.step;
            film.fraction=(uint32_t)phase;
            for (unsigned j=phase>>32; j; --j)
            {
                film.previous[0]=film.next[0];
                film.previous[1]=film.next[1];
                if (!next_sample(film.next)) return false;
            }
        }
        audio_fifo_write(film.out,count);
        film.produced+=count;
        if (film.produced==film.total) audio_set_eos(true);
        if (!priming && audio_frames_played()-started>=2*SCAN_TIME) break;
    }
    return true;
}

static bool begin_avc(void)
{
    // Two unrelated IDRs may have the same frame_num and idr_pic_id. A
    // random jump must not reuse the previous picture's slice state.
    avc_close(film.avc);
    film.avc=NULL;
    if (film.extra_bytes>4096) return false;
    if (film.iso.config) memcpy(film.vop,film.iso.config,film.extra_bytes);
    else if (!view_read(&film.video,film.extra,film.vop,film.extra_bytes)) return false;
    memset(film.vop+film.extra_bytes,0,16);
    film.avc=avc_open(film.vop,film.extra_bytes,film.w,film.h);
    return film.avc!=NULL;
}

// Upper bound on presentation times. An omitted camera frame holds the
// previous picture while the SPU continues at exactly its normal rate.
static uint32_t timed_frame(uint32_t ms)
{
    uint32_t lo=0, hi=film.frames;
    while (hi-lo>1)
    {
        uint32_t mid=lo+(hi-lo)/2;
        if (film.iso.times[mid]<=ms) lo=mid;
        else hi=mid;
    }
    return lo;
}

static uint32_t at_clock(uint64_t samples)
{
    if (film.iso.times) return timed_frame(samples*OUT_RATE_DEN*1000/OUT_RATE_NUM);
    return samples*OUT_RATE_DEN*film.ui.rate/((uint64_t)OUT_RATE_NUM*film.ui.scale);
}

static bool start(uint32_t frame, bool paused, bool ready)
{
    movie_t *v=&film.ui;
    film.pending=false;
    if (!audio_flush()) return false;
    audio_set_eos(false);
    if (frame>=film.frames) frame=film.frames-1;
    uint64_t ticks=film.iso.times ? film.iso.times[frame] : (uint64_t)frame*v->scale;
    uint64_t end_ticks=film.iso.times ? v->duration : (uint64_t)film.frames*v->scale;
    uint32_t rate=film.iso.times ? 1000 : v->rate;
    v->ms=ticks*1000/rate;
    uint32_t sample=ticks*film.frequency/rate;
    int64_t at=(int64_t)sample+(v->mpeg1 ? film.dpg.delay : film.iso.info.delay);
    film.silent_lead=at<0 ? (unsigned)-at : 0;
    sample=at<0 ? 0 : (uint32_t)at;
    if (!ready && v->avc && !begin_avc()) return false;
    if (!ready) restart_cursor(true,frame,sample);
    restart_cursor(false,frame,sample);
    if (film.ui.vorbis && !movie_vorbis_reset()) return false;
    if (film.ui.opus && !movie_opus_reset()) return false;
    if (film.mp2) mp2_reset(film.mp2);
    if (film.mp3) MP3ResetDecoder(film.mp3);
    if (film.aac)
    {
        AACFrameInfo info={.sampRateCore=film.frequency,.nChans=film.channels,.profile=AAC_PROFILE_LC};
        if (AACFlushCodec(film.aac)!=ERR_AAC_NONE || AACSetRawBlockParams(film.aac,0,&info)!=ERR_AAC_NONE) return false;
    }
    film.audio_done=false;
    film.fraction=film.valid=film.cursor=0;
    film.base=ticks*OUT_RATE_NUM/((uint64_t)rate*OUT_RATE_DEN);
    film.total=end_ticks*OUT_RATE_NUM/((uint64_t)rate*OUT_RATE_DEN)-film.base;
    film.clock=audio_frames_written();
    film.produced=0;
    if (!ready && !picture(frame)) return false;
    v->shown=frame+1;
    if (v->sound && (!samples(sample) || !next_sample(film.previous) || !next_sample(film.next)))
        return false;
    if (!refill(true)) return false;
    v->ended=v->error=false;
    v->paused=paused;
    if (!paused) audio_play();
    return true;
}

void movie_close(void)
{
    bool restore=film.owns;
    if (restore) audio_pause();
    view_close(&film.video);
    view_close(&film.audio);
    view_dispose(&film.ui.image);
    free(film.next_pixels);
    free(film.points);
    free(film.line);
    free(film.out);
    free(film.source);
    free(film.packet_buf);
    free(film.vop);
    m4v_close(film.m4v);
    movie_vp8_close(film.vp8);
    avc_close(film.avc);
    iso_movie_free(&film.iso);
    dpg_close(&film.dpg);
    free(film.mp2);
    if (film.ui.opus) movie_opus_close();
    if (film.ui.vorbis) movie_vorbis_close();
    if (film.aac) AACFreeDecoder(film.aac);
    if (film.mp3) MP3FreeDecoder(film.mp3);
    memset(&film,0,sizeof(film));
    film.video.fd=film.audio.fd=-1;
    if (restore) player_return_output();
}

static unsigned transport_stride(view_stream_t *s)
{
    uint8_t b;
    for (unsigned n=188; n<=192; n+=4)
    {
        if (s->size%n || s->size<3*n) continue;
        unsigned i=0;
        for (;i<3;i++)
            if (!view_read(s,n-188+i*n,&b,1) || b!=0x47) break;
        if (i==3) return n;
    }
    return 0;
}

static const char *try_movie(const char *path, void (*pump)(void), bool force, bool silent)
{
    movie_close();
    film.ui.forced=force;
    film.ui.silent_fallback=silent;
    if (!view_open(&film.video,path,pump)) return TX("동영상을 열 수 없어요","Cannot open video.");
    uint8_t tag[4];
    if (!view_read(&film.video,0,tag,sizeof(tag))) goto fail;
    if (id(tag,"RIFF"))
    {
        if (!avi_headers()) goto fail;
        index_movie();
    }
    else if ((film.dpg.stride=transport_stride(&film.video)) || !memcmp(tag,"DPG",3) ||
             !memcmp(tag,"\0\0\1",3) || id(tag,"\0\0\0\1"))
    {
        if (!mpeg_headers(tag)) goto fail;
    }
    else if (!packet_headers(tag)) goto fail;
    if (film.ui.sound && !view_open(&film.audio,path,NULL)) goto fail;
    view_image_t *im=&film.ui.image;
    im->w=film.w>>film.shift;
    im->h=film.h>>film.shift;
    if (film.ui.mpeg1 || film.ui.m4v || film.ui.avc || film.ui.vp8 || film.ui.y4m)
    {
        if (!force && (film.w>352 || film.h>352 || (film.w>288 && film.h>288))) goto fail;
        if (!movie_fit(film.w,film.h,&im->w,&im->h)) goto fail;
    }
    im->capacity=im->w*im->h;
    im->px=malloc(im->capacity*2);
    if (film.ui.raw) film.line=malloc(4096);
    if (film.ui.m4v || film.ui.avc || film.ui.vp8 || film.ui.y4m)
    {
        film.vop=malloc((film.ui.y4m ? film.w*film.h*3/2 : MAX_PACKET)+16);
        if (!film.vop) goto fail;
        if (film.ui.avc) { if (!begin_avc()) goto fail; }
        else if (film.ui.vp8) { if (!(film.vp8=movie_vp8_open(film.w,film.h))) goto fail; }
        else if (film.ui.m4v && !(film.m4v=m4v_open(film.w,film.h))) goto fail;
    }
    film.out=malloc(PCM_CHUNK*4);
    film.source=malloc(1152*4);
    if (film.spf)
    {
        film.packet_buf=calloc(1,(film.ui.vorbis ? VORBIS_PACKET : 2048)+16);
        if (!film.packet_buf) goto fail;
        if (film.ui.vorbis) { if (!movie_vorbis_open(&film.video,&film.iso)) goto fail; }
        else if (film.ui.opus) { if (!movie_opus_open(film.channels)) goto fail; }
        else if (film.ui.mp2) { if (!(film.mp2=mp2_open())) goto fail; }
        else if (film.ui.aac) { if (!(film.aac=AACInitDecoder())) goto fail; }
        else if (!(film.mp3=MP3InitDecoder())) goto fail;
    }
    if (!im->px || !film.out || !film.source || (film.ui.raw && !film.line)) goto fail;
    film.step=((uint64_t)film.frequency*OUT_RATE_DEN<<32)/OUT_RATE_NUM;
    // Check the first picture while the previous song is still playing.
    restart_cursor(true,0,0);
    if (!picture(0) || view_cancelled()) goto fail;
    film.wait=pump;
    film.video.pump=NULL;
    if (!(film.owns=player_borrow_output()) || !start(0,false,true)) goto fail;
    // Optional, one frame at most. A full music library can leave too
    // little memory for it. Keep on-demand presentation in that case.
    film.next_pixels=malloc(im->capacity*2);
    return NULL;
fail:
    movie_close();
    return TX("PC에서 영상 변환 필요","Convert video on PC.");
}

const char *movie_open(const char *path, void (*pump)(void))
{
    return try_movie(path,pump,false,false);
}

const char *movie_force(const char *path, void (*pump)(void), bool video_only)
{
    if (video_only) return try_movie(path,pump,true,true);
    const char *err=try_movie(path,pump,true,false);
    if (!err || view_cancelled()) return err;
    // Retry without ever passing unsupported audio to a decoder.
    return try_movie(path,pump,true,true);
}

void movie_pause(void)
{
    if (film.owns && !film.ui.paused)
    {
        audio_pause();
        film.ui.paused=true;
    }
}

static void failed(void)
{
    movie_pause();
    film.ui.error=true;
}

void movie_move(int action)
{
    movie_t *v=&film.ui;
    if (!film.owns) return;
    if (action==MOV_TOGGLE && !v->ended && !v->error)
    {
        if (!v->paused) movie_pause();
        else { v->paused=false; audio_play(); }
        return;
    }
    int ms=0;
    if (action==MOV_BACK) ms=(int)v->ms-10000;
    if (action==MOV_FORWARD) ms=v->ms+10000;
    if (action>=MOV_SEEK && action<=MOV_SEEK+1000)
        ms=(uint64_t)v->duration*(action-MOV_SEEK)/1000;
    uint32_t target=ms<=0 ? 0 : film.iso.times ? timed_frame(ms) : (uint64_t)ms*v->rate/(1000u*v->scale);
    film.video.pump=film.audio.pump=film.wait;
    if (!start(target,v->paused && !v->ended && !v->error && action!=MOV_RESTART,false)) failed();
    film.video.pump=film.audio.pump=NULL;
}

static void swap_pixels(void)
{
    uint16_t *previous=film.ui.image.px;
    film.ui.image.px=film.next_pixels;
    film.next_pixels=previous;
}

// A long run of dependent P pictures must not monopolize input or drain
// the sound buffer. Recover at an indexed sync sample when it is due.
// Otherwise decode at most two consecutive pictures before servicing
// sound again. Explicit, paused seeks use picture() with no such limit.
static bool live_picture(uint32_t frame)
{
    if ((film.ui.avc || film.ui.m4v || film.ui.vp8 || film.ui.mpeg1) && frame>film.next_frame)
    {
        if (film.iso.video)
        {
            uint32_t key=frame;
            while (key>film.next_frame && !(film.iso.video[key].size&0x80000000)) --key;
            if (key>film.next_frame)
            {
                if (film.avc && !begin_avc()) return false;
                film.video_at=film.next_frame=key;
                film.reset=true;
            }
        }
        else if (film.ui.mpeg1)
        {
            unsigned key=mpeg_key(&film.dpg,frame);
            if (key>film.next_frame) restart_cursor(true,key,0);
        }
        else if (film.points && film.points[frame/STEP].frame>film.next_frame)
            restart_cursor(true,frame,0);
        if (frame>film.next_frame+1) frame=film.next_frame+1;
    }
    return picture(frame);
}

// While the current frame is on screen, use the time until its successor
// is due to decode ahead. Keep the displayed pixels intact for a pause,
// wakeup or redraw. The SPU sample count remains the presentation clock.
void movie_prepare(void)
{
    movie_t *v=&film.ui;
    if (!film.owns || v->paused || !film.next_pixels || film.pending ||
        film.next_frame>=film.frames) return;
    if (!refill(false)) { failed(); return; }
    if (film.produced<film.total && audio_fifo_level()<LOOKAHEAD/2) return;
    uint64_t clock=audio_frames_played();
    uint64_t elapsed=clock>film.clock ? clock-film.clock : 0;
    if (elapsed>=film.total) return;
    // For independent pictures select the sample that will be current
    // after decoding and waiting for scanout, not the one already on
    // screen. Never skip decoding a required reference picture.
    bool independent=!(v->avc || v->m4v || v->vp8 || v->mpeg1);
    if (!independent) elapsed+=SCAN_TIME;
    else if (film.decode_time)
    {
        // Allow one refresh to reach VBlank and one for the LCD scan.
        elapsed+=film.decode_time+2*SCAN_TIME;
    }
    if (elapsed>=film.total) elapsed=film.total-1;
    uint32_t frame=at_clock(film.base+elapsed);
    if (frame<film.next_frame) frame=film.next_frame;
    if (frame>=film.frames) return;
    film.pending=true;
    swap_pixels();
    bool ok=live_picture(frame);
    swap_pixels();
    if (!ok) { film.pending=false; failed(); return; }
    if (independent)
    {
        // Smooth individual card stalls. The clock and estimate are in
        // stereo output frames. This estimate does not change the SPU clock.
        uint64_t end=audio_frames_played();
        uint64_t spent=end>clock ? end-clock : 0;
        if (spent>OUT_RATE_NUM/(8*OUT_RATE_DEN)) spent=OUT_RATE_NUM/(8*OUT_RATE_DEN);
        film.decode_time=film.decode_time ? (3*film.decode_time+(uint32_t)spent+2)/4 : (uint32_t)spent;
    }
}

void movie_tick(void)
{
    movie_t *v=&film.ui;
    if (!film.owns || v->paused) return;
    uint64_t clock=audio_frames_played();
    uint64_t elapsed=clock>film.clock ? clock-film.clock : 0;
    if (elapsed>=film.total)
    {
        movie_pause();
        v->ended=true;
        v->ms=v->duration;
        return;
    }
    // With half a second of audio in hand, present a ready picture
    // before another decode burst. Refill just after drawing instead.
    if ((!film.pending || audio_fifo_level()<LOOKAHEAD/2) && !refill(false)) { failed(); return; }
    uint64_t now=film.base+elapsed;
    v->ms=now*1000*OUT_RATE_DEN/OUT_RATE_NUM;
    // A ready frame is copied in blanking and scanned during the
    // following refresh. Match its timestamp to that scan.
    if (film.pending) now+=SCAN_TIME;
    uint32_t frame=at_clock(now);
    if (film.pending)
    {
        if (frame+1>=film.next_frame)
        {
            swap_pixels();
            v->skipped+=film.next_frame-v->shown-1;
            v->shown=film.next_frame;
            film.pending=false;
        }
        return;
    }
    if (frame>=film.frames || frame<film.next_frame) return;
    if (film.produced<film.total && audio_fifo_level()<LOOKAHEAD/2) return;
    if (!live_picture(frame)) { failed(); return; }
    v->skipped+=film.next_frame-v->shown-1;
    v->shown=film.next_frame;
}
