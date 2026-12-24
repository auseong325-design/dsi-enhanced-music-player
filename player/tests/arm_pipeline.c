// Run the ARM9 objects that went into the ROM as one user-mode program.
// Only the read-only filesystem, clock and output device are substituted.
// The model consumes actual FIFO data, so seeks also drop unplayed PCM here.
#include "player.h"
#include "audio_out.h"
#include "art.h"
#include "eq.h"
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "arm_harness.h"

#if defined(__arm__)
// The PC's sound is off here.
bool pico_usb_speaker(void) { return false; }
bool pico_usb_relaxed(void) { return false; }
time_t time(time_t *dest) { if (dest) *dest=1234; return 1234; }
int open(const char *path, int flags, ...)
{
    if (flags != O_RDONLY || strncmp(path,"build/",6)) _exit(221);
    int fd=os(5,(long)path,0,0);
    return fd<0 ? -1:fd;
}
int close(int fd) { return os(6,fd,0,0); }
off_t lseek(int fd,off_t n,int dir) { return os(19,fd,(long)n,dir); }
int fstat(int fd,struct stat *st)
{
    off_t pos=lseek(fd,0,SEEK_CUR);
    off_t end=lseek(fd,0,SEEK_END);
    memset(st,0,sizeof(*st));
    st->st_mode=S_IFREG|0444;
    st->st_size=end;
    return (pos>=0 && end>=0 && lseek(fd,pos,SEEK_SET)==pos)?0:-1;
}
ssize_t read(int fd,void *buf,size_t n)
{
    if (((uintptr_t)buf&31) || (n&511) || (lseek(fd,0,SEEK_CUR)&511)) _exit(222);
    return os(3,fd,(long)buf,n);
}
int fatInitLookupCache(int fd,uint32_t cap) { (void)fd; (void)cap; return -1; }
uint32_t cpuGetTiming(void) { static uint32_t tick; return ++tick; }
uint32_t presses_now(void) { return 0; }
#endif

static uint64_t written, played, emitted;
static int16_t fifo[PCM_FIFO_FRAMES*2];
static bool enabled, eos;
uint64_t audio_frames_written(void) { return written; }
uint64_t audio_frames_played(void) { return played; }
uint32_t audio_fifo_level(void) { return written-played; }
uint32_t audio_fifo_space(void) { return PCM_FIFO_FRAMES-4097-audio_fifo_level(); }
void audio_reset_min(void) {}
void audio_play(void) { enabled=true; }
void audio_pause(void) { enabled=false; }
bool audio_flush(void) { enabled=false; written=played; return true; }
void audio_set_eos(bool on) { eos=on; }
void audio_fifo_write(const int16_t *pcm, uint32_t n)
{
    if (!pcm || n>audio_fifo_space()) _exit(226);
    while (n)
    {
        uint32_t pos=written&(PCM_FIFO_FRAMES-1);
        uint32_t step=n>PCM_FIFO_FRAMES-pos ? PCM_FIFO_FRAMES-pos : n;
        memcpy(fifo+pos*2,pcm,step*4);
        written+=step;
        n-=step;
        pcm+=step*2;
    }
}
static int play(uint32_t n)
{
    while (n)
    {
        for (unsigned count=0;player_pump();count++) REQUIRE(count<1024);
        uint32_t pos=played&(PCM_FIFO_FRAMES-1);
        uint32_t step=n>2048 ? 2048:n;
        if (step>PCM_FIFO_FRAMES-pos) step=PCM_FIFO_FRAMES-pos;
        REQUIRE(enabled && audio_fifo_level()>=step);
        emit(1,fifo+pos*2,step*4);
        played+=step;
        emitted+=step;
        n-=step;
        player_tick();
    }
    return 0;
}

static const char *const cases[]={
    "mp3", "flac16", "flac24", "mixed", "cue", "eq", "art", "switches"
};
static entry_t items[]={
    {"rg-m128_44k.mp3",false},{"f16_44k.flac",false},{"f24_96k.flac",false},
    {"m192_48k.mp3",false},{"f16_44k_mono.flac",false},{"m64_22k_mono.mp3",false},
    {"m320_44k.mp3",false},{"mv2_44k.mp3",false}
};
static browser_t folder={.cwd="build/media/",.entries=items,.count=sizeof(items)/sizeof(items[0])};
static now_playing_t np;
static unsigned art_pumps;
static bool art_pump(void)
{
    ++art_pumps;
    if (audio_fifo_level()<48000) player_pump();
    return false;
}

int __attribute__((noinline,used)) exercise(unsigned which)
{
    if (which<3)
    {
        REQUIRE(player_open_folder(&folder,which,123,true));
        player_now(&np);
        REQUIRE(np.valid && np.pos_ms==123 && !enabled);
        player_toggle_pause();
        REQUIRE(!play(100000));
        player_seek_relative(1);
        REQUIRE(!play(76000));
        player_set_replaygain(RG_TRACK);
        player_seek_ms(413);
        player_now(&np);
        REQUIRE(np.pos_ms==413 && np.index==(int)which);
        REQUIRE(!play(16384));
        if (which==0)
        {
            // An audible sub-millisecond source offset survives closing
            // the decoder. Compare the newly primed output on both CPUs.
            REQUIRE(!play(71234));
            player_now(&np);
            mp3_point_t point;
            player_capture(&np,&point);
            REQUIRE(point.sample && point.sample==np.source_frame);
            REQUIRE(player_resume_folder(&folder,0,np.pos_ms,&point));
            player_now(&np);
            REQUIRE(np.source_frame==point.sample && !enabled);
            player_toggle_pause();
            REQUIRE(!play(8080));
            REQUIRE(player_index_begin());
            for (int i=0;i<24 && player_index_status()!=SEEK_SCAN_DONE;i++)
                REQUIRE(player_index_step()>=0);
            REQUIRE(player_index_status()==SEEK_SCAN_DONE);
        }
    }
    else if (which==3)
    {
        REQUIRE(player_open_folder(&folder,3,0,false));
        for (int i=3;i<7;i++)
        {
            player_now(&np);
            REQUIRE(np.valid && np.index==i);
            REQUIRE(!play(24576));
            player_next();
        }
        REQUIRE(!play(45678));
        player_now(&np);
        REQUIRE(np.index==7);
        REQUIRE(!player_open_folder(&folder,99,0,true));
        REQUIRE(!play(1024));
    }
    else if (which==4)
    {
        static const char cue[]="FILE \"m320_44k.mp3\" MP3\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n"
            "  TRACK 02 AUDIO\n  TITLE \"둘\"\n    INDEX 01 00:01:02\n"
            "  TRACK 03 AUDIO\n    INDEX 01 00:02:74\n";
        music_queue_t q={0};
        REQUIRE(playlist_parse("build/media/",cue,sizeof(cue)-1,2,&q) && q.count==3);
        REQUIRE(player_open_queue(&q,0,0,false,true) && !q.slots);
        REQUIRE(!play(66000));
        player_now(&np);
        REQUIRE(np.index==1 && np.first_cd==77 && !strcmp(np.info.tags.title,"둘"));
        REQUIRE(player_mark_loop()==1);
        player_seek_ms(1234);
        REQUIRE(player_mark_loop()==2);
        REQUIRE(!play(127456));
        player_clear_loop();
        song_t add={.path="build/media/f24_48k.flac",.title="추가"};
        REQUIRE(player_add_song(&add,true) && player_queue_len()==4 && player_queue_pos()==1);
        player_next();
        REQUIRE(!play(13200));
        player_now(&np);
        REQUIRE(np.valid && !strcmp(np.info.tags.title,"추가") && np.info.bits==24);
    }
    else if (which==5)
    {
        static const int8_t boosts[10]={12,10,0,-4,-5,1,2,4,8,12};
        player_set_low_latency(true);
        player_set_eq(boosts,true);
        REQUIRE(player_open_folder(&folder,6,0,false));
        REQUIRE(!play(80000));
        player_set_eq(eq_presets[2].gain,true);
        REQUIRE(!play(60000));
        player_set_eq(boosts,false);
        player_set_low_latency(false);
        REQUIRE(!play(31000));
    }
    else if (which==6)
    {
        static uint16_t pixels[96*96] __attribute__((aligned(32)));
        static art_src_t art;
        art_yield=art_pump;
        for (int i=0;i<2;i++)
        {
            REQUIRE(player_open_folder(&folder,i?1:6,0,false));
            strcpy(art.path,i?"build/art/edges-61.png":"build/media/cover.jpg");
            REQUIRE(art_decode(&art,pixels,96,0x8010));
            emit(1,pixels,sizeof(pixels));
            REQUIRE(!play(28000));
        }
        REQUIRE(art_pumps);
        art_yield=NULL;
    }
    else
    {
#if defined(__arm__)
        size_t steady=0;
#endif
        for (int i=0;i<144;i++)
        {
            REQUIRE(player_open_folder(&folder,i%8,345,false));
            REQUIRE(!play(1024));
#if defined(__arm__)
            // Each block visits the same eight formats in the same order.
            if (i==47) steady=high;
            if (i>=48) REQUIRE(high==steady);
#endif
        }
    }
    return 0;
}

int main(void)
{
    player_init();
    for (unsigned i=0; i<sizeof(cases)/sizeof(*cases); i++)
    {
        uint64_t before=emitted;
#if defined(__arm__)
        memset(measurement_stack,0xA5,sizeof(measurement_stack));
#endif
        int error=run_case(i);
        unsigned stack=0, heap=0;
#if defined(__arm__)
        unsigned j=0;
        while (j<sizeof(measurement_stack) && measurement_stack[j]==0xA5) ++j;
        stack=sizeof(measurement_stack)-j;
        heap=high;
#endif
        char line[140];
        int len=snprintf(line,sizeof(line),"%s frames=%lu stack=%u arena_peak=%u error_line=%d\n",
                         cases[i],(unsigned long)(emitted-before),stack,heap,error);
        emit(2,line,len);
        if (error || heap>1024*1024 || stack>6400) return 1;
    }
    return 0;
}
