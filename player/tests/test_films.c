// Play whole films through movie.c with a simulated sound clock and write down
// what the screen and the loudspeaker got. test_films.py compares that with
// ffmpeg. The time a decoded picture takes can be set to see late films.
//   test_films [-cost ms] [-jumps n] [-pcm file] [-same] film pictures
#include "movie.h"
#include "movie_m4v.h"
#include "audio_out.h"
#include "resampler.h"
#include "player.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t written, played, spent; // spent: decoding, in samples
static bool running, eos;
static unsigned cost;
static FILE *pcm;

uint32_t audio_fifo_level(void) { return written-played; }
uint32_t audio_fifo_space(void) { return PCM_FIFO_FRAMES-audio_fifo_level(); }
uint64_t audio_frames_written(void) { return written; }
uint64_t audio_frames_played(void) { return played; }
void audio_set_eos(bool on) { eos=on; }
void audio_play(void) { running=true; }
void audio_pause(void) { running=false; }
bool audio_flush(void) { written=played; return true; }
bool player_borrow_output(void) { return true; }
void player_return_output(void) {}
void fault_say(const char *s) { fprintf(stderr,"%s\n",s); abort(); }
void audio_fifo_write(const int16_t *p, uint32_t count)
{
    assert(count<=audio_fifo_space());
    if (pcm) fwrite(p,4,count,pcm);
    written+=count;
}

static void pass(unsigned samples)
{
    if (!running) return;
    uint64_t left=written-played;
    played+=samples<left ? samples : left;
}

m4v_step_t __real_movie_m4v_step(m4v_t *v, bool pass_b, m4v_image_t *out);
m4v_step_t __wrap_movie_m4v_step(m4v_t *v, bool pass_b, m4v_image_t *out)
{
    m4v_step_t r=__real_movie_m4v_step(v,pass_b,out);
    if (r==M4V_PICTURE && out->planes[0]) { pass(cost*OUT_RATE_NUM/OUT_RATE_DEN/1000); spent++; }
    return r;
}

static FILE *out;
static uint32_t last=UINT32_MAX;

static void shot(const movie_t *v)
{
    if (v->shown-1==last) return;
    last=v->shown-1;
    fwrite(&last,4,1,out);
    fwrite(v->image.px,2,v->image.w*v->image.h,out);
}

static void pump(void) {}

int main(int n, char **a)
{
    unsigned jumps=0;
    bool same=false;
    int i=1;
    for (;i<n && a[i][0]=='-';i++)
    {
        if (!strcmp(a[i],"-cost")) cost=atoi(a[++i]);
        else if (!strcmp(a[i],"-jumps")) jumps=atoi(a[++i]);
        else if (!strcmp(a[i],"-pcm")) pcm=fopen(a[++i],"wb");
        else if (!strcmp(a[i],"-same")) same=true; // normal playback only
    }
    assert(i+2==n);
    out=fopen(a[i+1],"wb");
    const char *error=movie_open(a[i],pump);
    if (error && !same) error=movie_force(a[i],pump,false);
    const movie_t *v=movie_state();
    if (error) { printf("refused\n"); movie_close(); return 1; }
    uint32_t head[]={v->image.w,v->image.h,v->rate,v->scale,v->duration};
    fwrite(head,4,5,out);
    shot(v);
    unsigned moves=0, most=0;
    srand(1);
    for (unsigned tick=0; !v->ended && tick<60*60*30; tick++)
    {
        if (v->error) { printf("error at %u ms\n",v->ms); movie_close(); return 1; }
        pass(OUT_RATE_NUM/(60*OUT_RATE_DEN));
        uint64_t before=spent;
        movie_tick();
        shot(v);
        movie_prepare();
        if (spent-before>most) most=spent-before;
        if (jumps && tick%25==24)
        {
            // Every way to jump, also while paused and at both ends
            unsigned r=rand();
            int action=r%4==0 ? MOV_BACK : r%4==1 ? MOV_FORWARD : MOV_SEEK+r/4%1001;
            if (moves==jumps-1) action=MOV_RESTART;
            uint32_t from=v->ms;
            if (r%7==0) movie_pause();
            movie_move(action);
            if (v->error) { printf("error after a jump\n"); movie_close(); return 1; }
            if (action==MOV_FORWARD && v->ms<from && v->ms+1000<v->duration)
            { printf("forward went back: %u to %u\n",from,v->ms); return 1; }
            if (action==MOV_BACK) assert(v->ms<=from);
            last=UINT32_MAX;
            shot(v);
            if (v->paused) movie_move(MOV_TOGGLE);
            if (++moves==jumps) jumps=0;
        }
    }
    printf("%u Hz, %ux%u%s%s%s shown %u skipped %u decoded %llu most %u moves %u%s\n",SYNTH_RATE,v->image.w,v->image.h,
           v->div3 ? " div3" : v->h263 ? " h263" : v->m4v ? " m4v" : "",v->forced ? " forced" : "",
           v->sound ? v->mp3 ? " mp3" : " sound" : v->silent_fallback ? " silent" : "",
           v->shown,v->skipped,(unsigned long long)spent,most,moves,v->ended ? "" : " NOT ENDED");
    bool ended=v->ended;
    movie_close();
    if (pcm) fclose(pcm);
    fclose(out);
    return !ended;
}
