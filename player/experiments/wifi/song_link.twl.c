// LINK_SONG for the player: a few messages in each frame, what this console
// says in the answer, and the memory for a song only while the link is up.
#include "song_link.h"
#ifdef MUSIC_USB
#include <nds.h>
#include <stdlib.h>
#include "config.h"
#include "pico.h"
#include "player.h"
#include "song.h"

// Messages in one frame. SPARE: what has to be left beside the song, for the
// next file of the card. PATIENCE: frames that many messages wait for the
// sound of this console.
enum { A_TURN=32, SHORT=8, PATIENCE=30, SPARE=256*1024 };

static bool on, used;
static unsigned at, waited;
static uint32_t last, rest;

bool song_link_on(void) { return on; }

static bool begin(void)
{
    if (on) return true;
    // The speaker of a PC has its song from the cable.
    if (pico_usb_reserved() || !pc_song_open(*config_root()!=0)) return false;
    void *volatile spare=malloc(SPARE);
    if (!spare) { pc_song_close(); return false; }
    free(spare);
    last=cpuGetTiming();
    rest=0;
    return on=true;
}

enum link_result song_link_turn(link_client *c, size_t n, size_t *out)
{
    *out=0;
    if (n%MAIL_IN || n>LINK_CHUNK) return LINK_INVALID;
    if (!at && n>SHORT*MAIL_IN && waited<PATIENCE && !player_background_ready()) { waited++; return LINK_AGAIN; }
    if (!at && !begin()) return LINK_SPACE;
    for (unsigned i=0;i<A_TURN && at<n;i++,at+=MAIL_IN) pc_song_take(c->data+at);
    if (at<n) return LINK_AGAIN;
    at=waited=0;
    for (uint8_t *p=c->data;*out+MAIL_OUT<=LINK_CHUNK && pc_song_letter(p);p+=MAIL_OUT,*out+=MAIL_OUT)
        if (p[0]>SAY_RETRY && p[0]!=SAY_NOTE_DONE && p[0]!=SAY_WANT) used=true; // a key
    return LINK_OK;
}

void song_link_tick(void)
{
    if (!on) return;
    const uint32_t now=cpuGetTiming(), ms=BUS_CLOCK/1000;
    rest+=now-last;
    last=now;
    pc_song_tick(rest/ms);
    rest%=ms;
}

bool song_link_used(void)
{
    const pc_song_t *s=on?pc_song():NULL;
    const bool was=used || (s && s->status==PC_PLAYING);
    used=false;
    return was;
}

void song_link_close(void)
{
    if (on) pc_song_close();
    on=used=false;
    at=waited=0;
}
#else
// Without the pages of USB there is nothing that could show it.
enum link_result song_link_turn(link_client *c, size_t n, size_t *out) { (void)c; (void)n; *out=0; return LINK_INVALID; }
void song_link_tick(void) {}
void song_link_close(void) {}
bool song_link_used(void) { return false; }
bool song_link_on(void) { return false; }
#endif
