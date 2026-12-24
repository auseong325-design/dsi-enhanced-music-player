// client.c with the song of the PC: the handler of LINK_SONG and the song of
// the player as they are, frames by the clock of this computer. The test asks
// for what is known and presses keys with files in the working directory:
//   look    answered with "seen" (texts), "cover" (pixels) and "words"
//   say     "KIND VALUE" as in song.h
//   crowded malloc has no 256 KiB in one piece. taken: a cable has the song
#include "link.h"
static int with_song(link_client *c, uint32_t a, uint32_t b);
#define link_session with_song
#include "client.c"
#undef link_session
#include <nds.h>
#include "config.h"
#include "pico.h"
#include "player.h"
#include "song.h"
#include "song_link.h"

uint32_t test_timing;
static unsigned turns, most, requests, asked, notes, color;
static size_t largest;
static char note[900];

const char *config_root(void) { return "card/"; }
bool pico_usb_reserved(void) { return access("taken",F_OK)==0; }
// The sound of this console is full in every third frame.
bool player_background_ready(void) { return ++asked%3==0; }
void *__real_malloc(size_t n);
void *__wrap_malloc(size_t n) { return n>=(256u<<10) && access("crowded",F_OK)==0 ? NULL : __real_malloc(n); }

static void frame(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    test_timing=(uint32_t)((t.tv_sec*1000ull+t.tv_nsec/1000000)*(BUS_CLOCK/1000));
    song_link_tick();
    const char *n=pc_song_note(&color);
    if (n) { snprintf(note,sizeof(note),"%s",n); notes++; pc_note_done(PC_NOTE_SAVED); }
}

static void look(void)
{
    FILE *f;
    unsigned kind, value;
    if ((f=fopen("say","r")))
    {
        if (fscanf(f,"%u %u",&kind,&value)==2) pc_song_say(kind,value);
        fclose(f);
        remove("say");
    }
    if (access("look",F_OK)) return;
    const pc_song_t *s=pc_song();
    assert((f=fopen("seen","wb")));
    if (!s) fprintf(f,"none\n");
    else fprintf(f,"%u %u %d %d %u %u %u %s\n%s\n%s\n%s\n%s\n",s->status,s->can,s->known,s->timed,s->lines,s->position,s->length,s->name,
                 s->title,s->artist,s->album,s->player);
    fprintf(f,"%u %u %s\n",notes,color,note);
    fclose(f);
    assert((f=fopen("cover","wb")));
    if (s && s->cover) fwrite(s->cover,2,PC_COVER_SIZE*PC_COVER_SIZE,f);
    fclose(f);
    assert((f=fopen("words","wb")));
    lyrics_t l={0};
    if (s && pc_song_lyrics(&l))
    {
        for (int i=0;i<l.count;i++) fprintf(f,"%u %s\n",(unsigned)l.lines[i].ms,l.lines[i].text);
        free(l.lines);
        free(l.buf);
    }
    fclose(f);
    remove("look");
}

static enum link_result song(link_client *c, size_t n, size_t *out)
{
    enum link_result r;
    unsigned now=0;
    requests++;
    if (n>largest) largest=n;
    look();
    do frame(), now++, turns++; while ((r=song_link_turn(c,n,out))==LINK_AGAIN);
    if (now>most) most=now;
    return r;
}

static int with_song(link_client *c, uint32_t a, uint32_t b)
{
    c->song=song;
    const int rc=link_session(c,a,b);
    fprintf(stderr,"song: %u requests, %zu bytes at most, %u frames, %u for one, %s\n",requests,largest,turns,most,
            song_link_on()?pc_song()?pc_song()->cover?"whole":"without a cover":"no song":"not open");
    song_link_close();
    return rc;
}
