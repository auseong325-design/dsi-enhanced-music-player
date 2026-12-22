// File-backed synthesis for the 4 MiB NTR build. All work buffers belong
// to the decoder, including the frame descriptor (too large for ARM9 stack).
#include "decoder.h"
#include "../vendor/xmp/xmp.h"
#include "../vendor/gme/gme.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    Music_Emu *chip;
    xmp_context tracker;
    struct xmp_frame_info tick;
    uint32_t at,end,rate,used;
} synth_t;

static uint32_t get32(const uint8_t *p)
{
    return p[0]|p[1]<<8|p[2]<<16|(uint32_t)p[3]<<24;
}

static bool synth_open(decoder_t *d,track_info_t *info)
{
    if (d->file_size<64 || d->file_size>512*1024) return false;
    synth_t *s=d->priv=calloc(1,sizeof(*s));
    if (!s) return false;
    uint8_t *src=malloc(d->file_size);
    if (!src) return false;
    bool ok=false;
    if (dio_read(d,src,d->file_size)!=(size_t)d->file_size) goto done;
    bool nsf=!memcmp(src,"NESM\x1a",5), gbs=!memcmp(src,"GBS",3), vgm=!memcmp(src,"Vgm ",4);
    s->rate=22050;
    if (nsf || gbs || vgm)
    {
        if ((nsf && (d->file_size<=128 || src[123])) || (gbs && d->file_size<=112)) goto done;
        if (gme_open_data(src,d->file_size,&s->chip,s->rate)) goto done;
        gme_ignore_silence(s->chip,1);
        int index=nsf ? src[7]-1 : gbs ? src[5]-1 : 0;
        if (index<0 || index>=gme_track_count(s->chip)) index=0;
        if (gme_start_track(s->chip,index)) goto done;
        s->end=vgm ? get32(src+24)/2 : 0;
        if (!s->end) s->end=180*s->rate;
        strcpy(info->codec,nsf ? "NSF" : gbs ? "GBS" : "VGM");
    }
    else
    {
        s->tracker=xmp_create_context();
        if (!s->tracker || xmp_load_module_from_memory(s->tracker,src,d->file_size)) goto done;
        struct xmp_module_info mod;
        xmp_get_module_info(s->tracker,&mod);
        if (!mod.mod || mod.mod->chn>16 || xmp_start_player(s->tracker,s->rate,0)) goto done;
        xmp_set_player(s->tracker,XMP_PLAYER_INTERP,XMP_INTERP_LINEAR);
        xmp_get_frame_info(s->tracker,&s->tick);
        if (s->tick.total_time<=0 || s->tick.total_time>3600000) goto done;
        s->end=(uint64_t)s->tick.total_time*s->rate/1000;
        s->tick.buffer_size=0;
        strcpy(info->codec,!memcmp(src,"Extended Module: ",17) ? "XM" :
               !memcmp(src+44,"SCRM",4) ? "S3M" : "MOD");
    }
    info->rate=s->rate;
    info->bits=16;
    info->channels=2;
    info->total_frames=s->end;
    ok=true;
done:
    free(src);
    return ok;
}

static int synth_pcm(decoder_t *d,int16_t *out,int frames)
{
    synth_t *s=d->priv;
    if (frames<=0 || s->at>=s->end) return 0;
    if (frames>512) frames=512;
    if (frames>s->end-s->at) frames=s->end-s->at;
    if (s->chip)
    {
        if (gme_track_ended(s->chip)) return 0;
        if (gme_play(s->chip,frames*2,out)) return -1;
    }
    else
    {
        if (s->used*4>=s->tick.buffer_size)
        {
            if (xmp_play_frame(s->tracker)) return 0;
            xmp_get_frame_info(s->tracker,&s->tick);
            if (s->tick.loop_count || s->tick.buffer_size<4) return 0;
            s->used=0;
        }
        int left=s->tick.buffer_size/4-s->used;
        if (frames>left) frames=left;
        memcpy(out,(uint8_t *)s->tick.buffer+4*s->used,frames*4);
        s->used+=frames;
    }
    s->at+=frames;
    return frames;
}

int ntr_expand(decoder_t *d,int32_t *out,int frames)
{
    int got=d->ops->read16(d,(int16_t *)out,frames);
    for (int i=2*got-1;i>=0;i--) out[i]=(int32_t)((int16_t *)out)[i]*65536;
    return got;
}

static uint64_t synth_seek(decoder_t *d,uint64_t frame)
{
    synth_t *s=d->priv;
    if (frame>s->end) frame=s->end;
    int ms=frame*1000/s->rate;
    if (s->chip)
    {
        if (gme_seek(s->chip,ms)) return s->at;
        ms=gme_tell(s->chip);
    }
    else
    {
        if (xmp_seek_time_frame(s->tracker,ms)<0) return s->at;
        xmp_get_frame_info(s->tracker,&s->tick);
        ms=s->tick.time;
        s->used=s->tick.buffer_size=0;
    }
    return s->at=(uint64_t)ms*s->rate/1000;
}

static void synth_close(decoder_t *d)
{
    synth_t *s=d->priv;
    if (!s) return;
    if (s->chip) gme_delete(s->chip);
    if (s->tracker) xmp_free_context(s->tracker);
    free(s);
}
const decoder_ops_t retro_ops={synth_open,ntr_expand,synth_seek,synth_close,synth_pcm};
