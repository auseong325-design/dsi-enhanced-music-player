// Link the ARM9 no_std archive into a freestanding executable, separate
// from the decoder reference tests. All persistent layouts cross the C ABI.
#include "music_queue.h"
#include "config.h"
#include "catalog.h"
#include "decoder.h"
#include "lyrics.h"
#include "analyzer.h"
#include <string.h>

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
typedef struct { char text[512]; uint32_t a, b; } parsed_line_t;
extern int music_playlist_line(parsed_line_t *, const void *, size_t, const char *, int, int,
                               const uint16_t *, char *);
extern int music_settings(config_t *, size_t, const char *, size_t, int);
extern int music_sort_entries(entry_t *, size_t, void (*)(void));
extern int music_snapshot_valid(const void *, size_t, int);
extern int music_lrc_decode(const void *, size_t, void *, size_t, const uint16_t *);
extern size_t music_lrc_parse(char *, size_t, lyric_line_t *, size_t);
extern void music_read_tag(music_tags_t *, const char *, uint32_t, const uint8_t *, uint32_t,
                           const uint16_t *);

static const uint16_t cp[126 * 190];
static char scratch[4097];
static int16_t pcm[ANALYSIS_FRAMES*2];
static int pumped;
static void pump(void) { pumped++; }

// 257x45 RGB with a split IDAT, one wrap of the 32-KiB history.
extern bool music_png(void *,uint16_t,bool (*)(void *,uint8_t *,size_t),
                      void *(*)(void *,uint32_t,uint32_t,size_t),bool (*)(void *,const uint8_t *));
static const uint8_t png_data[] = {
    137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,1,1,
    0,0,0,45,8,2,0,0,0,33,151,73,83,0,0,0,4,73,68,65,
    84,120,218,237,211,48,188,209,93,0,0,0,112,73,68,65,84,1,9,0,
    0,8,4,177,239,106,35,139,90,193,28,226,96,9,14,46,213,3,159,69,
    2,60,160,2,30,0,15,128,7,192,3,224,1,240,0,120,0,60,0,30,
    0,15,128,7,192,3,224,1,240,0,120,0,60,0,30,0,15,128,7,192,
    3,224,1,240,0,120,0,60,0,30,0,15,128,7,192,3,224,1,240,0,
    120,0,60,0,30,0,15,128,7,192,3,224,1,240,0,120,0,60,0,30,
    0,15,192,25,11,45,25,110,16,157,116,254,125,0,0,0,0,73,69,78,
    68,174,66,96,130,
};
static size_t png_pos;
static int png_rows;
static bool png_read(void *ctx, uint8_t *p, size_t n)
{
    if (n > sizeof(png_data)-png_pos) return false;
    memcpy(p,png_data+png_pos,n);
    png_pos += n;
    return true;
}
static void *png_setup(void *ctx, uint32_t w, uint32_t h, size_t size)
{
    static uint64_t arena[8192];
    if (w!=257 || h!=45 || size>sizeof(arena)) return NULL;
    return memset(arena,0,sizeof(arena));
}
static bool png_emit(void *ctx, const uint8_t *rgb)
{
    for (int x=0;x<257;x++,rgb+=3)
        if (rgb[0]!=99 || rgb[1]!=146 || rgb[2]!=239) return false;
    png_rows++;
    return true;
}

int test_components(void)
{
    CHECK(music_png(NULL,0x8000,png_read,png_setup,png_emit));
    CHECK(png_rows==45 && png_pos==sizeof(png_data));
    entry_t files[]={{"10.mp3",false},{"나",true},{"2.mp3",false},{"가",true}};
    CHECK(music_sort_entries(files,4,pump) && pumped && !strcmp(files[0].name,"가"));
    CHECK(!strcmp(files[2].name,"2.mp3"));
    CHECK(music_list_format("가.M3u8")==1 && music_list_format("mix.CuE")==2);

    music_slot_t s[]={{1,0,0},{9,1,1},{22,2,2}};
    CHECK(music_move(s,3,2,0) && s[0].order==2 && s[2].pos==0);
    CHECK(music_next(s,3,2,0,1)==0 && music_next(s,3,1,2,1)==1);
    uint64_t a=0,n=0;
    CHECK(music_elapsed(95,95,88,0)==88 && music_elapsed(0,60,121,120)==2);
    CHECK(music_elapsed(4400000000ull,95,88,67)==(4400000000ull*88+67)/95);
    CHECK(music_seek_frame(123,44100)==5425 && music_seek_frame(3600123,44100)==158765425);
    CHECK(music_bounds(1,76,44100,90000,&a,&n) && a==588 && n==44100);
    music_loop_t loop={0};
    CHECK(music_mark(&loop,3,1000,44100,44100)==1);
    CHECK(music_mark(&loop,3,18000,44100,44100)==2);
    CHECK(music_limit(&loop,3,17200,44100,4096)==800);

    config_t cfg={0};
    const char cfg_text[]="volume=-9\nidle=3\nblock=2\nqueue_crc=3456789123\npath=sd:/음악.mp3\n"
                          "english=1\neffects=3\nstill=1\nsaver=2\nlid_lock=1\nbuttons=AAOAAAAAAAAQ\ntop_cycle=9\nusb=3\nusb_sound=37\nstart_sound=1\n";
    CHECK(!music_settings(&cfg,sizeof(cfg)-1,cfg_text,sizeof(cfg_text)-1,12));
    CHECK(music_settings(&cfg,sizeof(cfg),cfg_text,sizeof(cfg_text)-1,12));
    CHECK(cfg.vol_db==-9 && cfg.idle==3 && cfg.block==2 && cfg.queue_crc==3456789123u);
    CHECK(!strcmp(cfg.path,"sd:/음악.mp3"));
    CHECK(cfg.prefs.english && cfg.prefs.lid_lock && cfg.prefs.effects==FX_NORMAL);
    CHECK(cfg.prefs.saver==SAVER_TRACK && cfg.prefs.still && cfg.prefs.start_sound==1);
    CHECK(cfg.prefs.usb==(USB_PREF_SPEAKER|USB_PREF_PLAIN));
    CHECK(USB_EQ(cfg.prefs.usb_sound)==5 && USB_TONE(cfg.prefs.usb_sound)==2);
    CHECK(cfg.prefs.top_cycle==9 && next_top_view(&cfg.prefs,0)==3 && next_top_view(&cfg.prefs,3)==0);
    CHECK(binding_action(&cfg.prefs,BIND_X)==FN_SHUFFLE && binding_action(&cfg.prefs,BIND_HOLD_R)==FN_OFF);
    CHECK(binding_action(&cfg.prefs,BIND_L)==FN_PREV && binding_action(&cfg.prefs,-1)==FN_OFF);

    music_tags_t tags={0};
    const uint8_t title[]={1,0xff,0xfe,0x00,0xac};
    music_read_tag(&tags,"TIT2",4,title,sizeof(title),cp);
    CHECK(!strcmp(tags.title,"가"));
    const uint8_t rg[]="REPLAYGAIN_TRACK_GAIN=-5.75 dB";
    music_read_tag(&tags,"",0,rg,sizeof(rg)-1,cp);
    CHECK(tags.rg.flags==RG_TRACK && tags.rg.track_db100==-575);

    const uint8_t wide[]={0xff,0xfe,'[',0,'0',0,':',0,'1',0,']',0,0,0xac};
    int copied=music_lrc_decode(wide,sizeof wide,scratch,sizeof scratch,cp);
    lyric_line_t line;
    CHECK(copied==8 && music_lrc_parse(scratch,copied,&line,1)==1);
    CHECK(line.ms==1000 && !strcmp(line.text,"가"));

    parsed_line_t row;
    const char m3u[]="../앨범/01.mp3";
    CHECK(music_playlist_line(&row,m3u,sizeof(m3u)-1,"fat:/목록/",0,0,cp,scratch)==1);
    CHECK(!strcmp(row.text,"fat:/앨범/01.mp3"));
    const char cue[]="INDEX 01 05:10:06";
    CHECK(music_playlist_line(&row,cue,sizeof(cue)-1,"sd:/",2,0,cp,scratch)==6 && row.a==23256);

    music_query_t q;
    CHECK(music_query(&q,"ㅈㅁ") && music_match(&q,"파일 제목") && !music_match(&q,"가수"));
    const uint8_t empty[17]={'M','U','S','1',0,0,0,0,1};
    CHECK(music_index_valid(empty,sizeof empty) && !music_index_valid(empty,sizeof(empty)-1));
    uint8_t snapshot[]={'D','S','Q','2',1,0,0,0,19,0,0,0,0,0,0,0,
                        1,0,0,0,0,0,0,0,0,'s','d',':','/','1','.','m','p','3',0};
    CHECK(music_snapshot_valid(snapshot,sizeof snapshot,0));
    snapshot[20]=1;
    CHECK(!music_snapshot_valid(snapshot,sizeof snapshot,0));

    for (unsigned i=0;i<ANALYSIS_FRAMES;i++)
    {
        int v=i%4==1?24000:i%4==3?-24000:0;
        pcm[2*i]=v;
        pcm[2*i+1]=-v;
    }
    spectrum_t spectrum;
    analyze_pcm(&spectrum,pcm);
    CHECK(spectrum.strongest_bin==256 && spectrum.peak[0]==spectrum.peak[1] && spectrum.peak[0]>55);
    return 0;
}
