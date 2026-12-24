// One-second sampling on the main thread. Store only numeric readings and
// enumerations. Never retain file names, tags, card identifiers or wall time.
#include "diagnostics.h"
#include "app.h"
#include "config.h"
#include "storage.h"
#include <nds.h>
#include <stdio.h>
#include <string.h>

#if defined(MUSIC_WIFI) && defined(MUSIC_USB)
#define BUILD_ID "unified"
#elif defined(MUSIC_WIFI)
#define BUILD_ID "wifi"
#elif defined(MUSIC_USB)
#define BUILD_ID "usb"
#elif defined(MUSIC_TEAK)
#define BUILD_ID "teak"
#else
#define BUILD_ID "spu"
#endif

typedef struct {
    uint32_t clock_ms, span_ms, interval, rate, io_us, decode_us, ui_us;
    uint32_t queue, bad, errors, clips, fifo_min, window_min, window_ui;
    uint16_t fifo, ahead, dry, late, stack;
    uint16_t decode, resample, irq, draw;
    uint8_t source, codec, bits, channels, view, state, block, replaygain;
    uint8_t adaptive:1, eq:1, economy:1, visible:1;
    int8_t volume;
} sample_t;
static sample_t samples[LOG_WINDOWS];
static unsigned next, count;
static uint32_t elapsed_ms;
static bool was_playing;
_Static_assert(sizeof(samples) <= 15 * 1024, "Fixed diagnostic RAM budget");
_Static_assert(PCM_FIFO_FRAMES <= 65536, "FIFO level fits in 16 bits");

static unsigned source_id(const char *path)
{
    if (!path) return 0;
    if (!strncmp(path, "sd:/", 4)) return 1;
    if (!strncmp(path, "fat:/", 5)) return 2;
    return 0;
}
static const char *const sources[] = {"none", "sd", "fat"};
// Names in the order of their first use. The last entry takes the rest.
static char codecs[24][8] = {"none"};

static unsigned codec_id(const char *name)
{
    char text[8] = "other";
    for (unsigned i = 0; name[0] && i < sizeof(text); i++) text[i] = name[i] >= 'A' && name[i] <= 'Z' ? name[i] + 32 : name[i];
    text[sizeof(text) - 1] = 0;
    unsigned i = 1;
    while (i < 23 && codecs[i][0] && strcmp(codecs[i], text)) i++;
    if (!codecs[i][0]) strcpy(codecs[i], i < 23 ? text : "other");
    return i;
}

static uint32_t us(uint32_t ticks)
{
    return ((uint64_t)ticks * 1000000 + BUS_CLOCK/2) / BUS_CLOCK;
}

void diagnostics_sample(const now_playing_t *np, const diagnostic_window_t *w)
{
    uint32_t ms = ((uint64_t)w->span * 1000 + BUS_CLOCK/2) / BUS_CLOCK;
    elapsed_ms += ms;
    // Even a skipped idle window ends here. Keep the older, independent
    // playback-interval extrema for capture across a seek or long track.
    uint32_t low = audio_take_window_min();
    uint32_t window_ui = prof_window_ui;
    prof_window_ui = 0;
    bool playing = np->valid && np->state == PS_PLAYING;
    // Include the trailing window. Idle time must not erase the evidence.
    if (!playing && !was_playing) return;
    was_playing = playing;
    audio_status_t audio;
    audio_inspect(&audio);
    sample_t *s = samples + next;
    *s = (sample_t) {
        .clock_ms=elapsed_ms, .span_ms=ms, .interval=player_interval(),
        .source=source_id(np->path), .codec=!np->valid ? 0 : codec_id(np->info.codec),
        .rate=np->info.rate, .bits=np->info.bits, .channels=np->info.channels,
        .state=np->state, .view=w->view, .visible=w->visible, .economy=w->economy,
        .block=decoder_block_kib(), .adaptive=!decoder_get_block(),
        .volume=w->volume, .eq=player_eq_running(), .replaygain=player_get_replaygain(),
        .fifo=audio.fifo_level, .fifo_min=audio.fifo_min, .ahead=audio.out_level,
        .dry=audio.underruns, .late=audio.late, .queue=player_queue_bytes(),
        .bad=decoder_bad_frames, .errors=decoder_io_errors, .clips=player_clip_count(),
        .window_min=low, .window_ui=us(window_ui),
        .io_us=us(prof_max_io), .decode_us=us(prof_max_decode), .ui_us=us(prof_max_ui),
        .stack=w->stack, .decode=w->decode, .resample=w->resample, .irq=w->irq, .draw=w->draw
    };
    if (++next == LOG_WINDOWS) next = 0;
    if (count < LOG_WINDOWS) count++;
}

unsigned diagnostics_count(void) { return count; }

static bool write_log(store_stream_t *stream, const void *context)
{
    static const char header[] =
        "version,build,source,codec,elapsed_ms,window_ms,interval,rate_hz,bits,channels,state,"
        "top_view,visible,economy,requested_kib,auto,attenuation_db,eq,replaygain,"
        "fifo_frames,interval_min_frames,out_frames,underruns,late,queue_bytes,bad_frames,"
        "io_errors,clipped,interval_io_us,interval_decode_us,interval_ui_us,stack_free_bytes,"
        "decode_permille,resample_permille,irq_permille,draw_permille,window_min_frames,window_ui_us\r\n";
    (void)context;
    if (!store_append(stream, header, sizeof(header)-1)) return false;
    unsigned i = count == LOG_WINDOWS ? next : 0;
    for (unsigned row = 0; row < count; row++)
    {
        const sample_t *s = &samples[i];
        // All text comes from constants. Only use unsigned decimal fields.
        const uint32_t numbers[] = {
            s->clock_ms,s->span_ms,s->interval,s->rate,s->bits,s->channels,s->state,
            s->view,s->visible,s->economy,s->block,s->adaptive,-s->volume,s->eq,s->replaygain,
            s->fifo,s->fifo_min,s->ahead,s->dry,s->late,s->queue,s->bad,
            s->errors,s->clips,s->io_us,s->decode_us,s->ui_us,s->stack,
            s->decode,s->resample,s->irq,s->draw,s->window_min,s->window_ui
        };
        static char line[448];
        int n = snprintf(line,sizeof(line),APP_VERSION "," BUILD_ID ",%s,%s",
                         sources[s->source],codecs[s->codec]);
        if (n <= 0 || (size_t)n + 11 * (sizeof(numbers) / sizeof(*numbers)) + 2 > sizeof(line))
            return false;
        for (unsigned j = 0; j < sizeof(numbers) / sizeof(*numbers); j++)
        {
            line[n++]=',';
            // Both post-refill minima use the empty field for an unobserved window.
            if ((j == 16 || j == 32) && numbers[j] == UINT32_MAX) continue;
            uint32_t value=numbers[j];
            unsigned start=n;
            do { line[n++]='0'+value%10; value/=10; } while (value);
            for (unsigned end=n-1; start<end; start++,end--)
            {
                char c=line[start]; line[start]=line[end]; line[end]=c;
            }
        }
        line[n++]='\r';
        line[n++]='\n';
        if (!store_append(stream,line,n)) return false;
        if (++i == LOG_WINDOWS) i = 0;
    }
    return true;
}

static bool new_report(const char *prefix, const char *suffix, char *name, size_t cap,
                       store_generate_t generate, const void *context)
{
    if (!name || !cap) return false;
    char dir[48], path[96];
    snprintf(dir,sizeof(dir),"%s_dsimusic",config_root());
    int index = store_first_number(dir,prefix,suffix);
    if (!index) return false;
    int n = snprintf(name,cap,"%s%04d%s",prefix,index,suffix);
    if (n < 1 || (size_t)n >= cap) return false;
    n = snprintf(path,sizeof(path),"%s/%s",dir,name);
    return n > 0 && (size_t)n < sizeof(path) && store_create_generated(path,generate,context);
}

bool diagnostics_save(char *name, size_t cap)
{
    return count && new_report("Play-",".csv",name,cap,write_log,NULL);
}

typedef struct { unsigned source; const char *report; } read_t;
static bool write_read(store_stream_t *stream, const void *context)
{
    const read_t *info=context;
    const char *source=sources[info->source];
    static const char title[]="DSi Music " APP_VERSION " " BUILD_ID " ";
    return store_append(stream,title,sizeof(title)-1) &&
           store_append(stream,source,strlen(source)) && store_append(stream,"\n",1) &&
           store_append(stream,info->report,strlen(info->report)) && store_append(stream,"\n",1);
}
bool diagnostics_save_read(const char *source, const char *report, char *name, size_t cap)
{
    read_t info={source_id(source),report};
    return report && *report && new_report("Read-",".txt",name,cap,write_read,&info);
}
