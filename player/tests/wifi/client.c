// A process boundary is the only adapter between Windows and WSL. The TLS
// handshake, data streaming and all SD-side I/O use the production client.
#include "link.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <assert.h>
#include <time.h>
#include <mbedtls/ssl.h>

static link_client link_test;
static bool connected;
static unsigned controls;
#ifdef LEGACY_PLAYER
// Built against the link sources of 0.53.0-dev.2, which know controls 1..10
// only. This models that player's transport, so the PC has to reach a slider
// value with the relative commands: 10 s seeks that stop at the last frame
// (the song then ends), 1 dB steps and a mute that remembers the level.
enum { TRACK_MS=123456 };
static uint32_t position_ms=7000;
static int volume_db=-3, unmuted_db=-3;
static unsigned ended;
#else
static uint32_t seek_ms;
static int8_t volume_db=-3;
#endif
static int outgoing(void *ctx, const unsigned char *p, size_t n)
{
    (void)ctx;
    // Force partial writes even when the OS has enough pipe capacity.
    return (int)write(STDOUT_FILENO,p,n>577 ? 577 : n);
}

// client CARD [BYTES]: the console is switched off after so many bytes.
static long left=-1;
static int incoming(void *ctx, unsigned char *p, size_t n)
{
    (void)ctx;
    int got=(int)read(STDIN_FILENO,p,n>691 ? 691 : n);
    if (left>=0 && got>0 && (left-=got)<0) _exit(9);
    return got;
}

static bool wait_io(link_client *c, bool sending)
{
    (void)c; (void)sending;
    return true;
}

static void event(link_client *c, enum link_phase phase)
{
    (void)c;
    connected=(phase==LINK_CONNECTED);
}

static void tick(link_client *c) { (void)c; }
static size_t info(link_client *c)
{
#ifdef LEGACY_PLAYER
    c->data[0]=ended?0:1; // stopped once a seek ran into the end of the song
    c->data[1]=0;
    c->data[2]=1;
    c->data[3]=(uint8_t)volume_db;
    link_put32(c->data+4,position_ms);
#else
    c->data[0]=controls?2:1;
    c->data[1]=0;
    c->data[2]=1;
    c->data[3]=(uint8_t)volume_db;
    // Position echoes the last control so the PC test can see what arrived.
    link_put32(c->data+4,controls==LINK_SEEK_TO?seek_ms:
               controls==LINK_VOLUME_TO?12000u+(uint32_t)-volume_db:controls*1000);
#endif
    link_put32(c->data+8,123456);
    // "Next" starts another song, until any other control.
    const char first[]="바다의 노래\0DSi 테스트", second[]="다음 노래\0DSi 테스트";
    bool next=controls==3;
    size_t size=(next?sizeof(second):sizeof(first))-1;
    memcpy(c->data+12,next?second:first,size);
    return size+12;
}

static bool control(link_client *c, unsigned command)
{
    controls=command;
#ifdef LEGACY_PLAYER
    (void)c;
    switch (command)
    {
        case 4: position_ms=position_ms>10000?position_ms-10000:0; break;
        case 5:
            position_ms+=10000;
            if (position_ms>=TRACK_MS) { position_ms=TRACK_MS-1; ended++; }
            break;
        case 6: if (volume_db>-41) volume_db--; break;
        case 7: if (volume_db<0) volume_db++; break;
        case 8:
            if (volume_db>-41) { unmuted_db=volume_db; volume_db=-41; }
            else volume_db=unmuted_db;
            break;
        default: break;
    }
#else
    // files.twl.c validated the payload of both absolute commands.
    if (command==LINK_SEEK_TO) seek_ms=link_u32(c->data+1);
    if (command==LINK_VOLUME_TO) volume_db=(int8_t)(int32_t)link_u32(c->data+1);
#endif
    return true;
}

static void transfer(link_client *c, bool start, enum link_result reason)
{
    (void)c; (void)start; (void)reason;
}

#ifdef MATCH_CARD
// The requests of match_card.twl.c, with match_player.c as the player.
#include "match_card.h"
static bool plays(link_client *c) { return match_playing(c); }
#endif

int main(int argc,char **argv)
{
    assert(argc==2 || argc==3);
    if (argc==3) left=atol(argv[2]);
    signal(SIGPIPE,SIG_IGN);
    link_client *c=&link_test;
    assert(link_pair(c,argv[1]));
    c->send=outgoing;
    c->recv=incoming;
    c->wait=wait_io;
    c->phase=event;
    c->activity=tick;
    c->info=info;
    c->control=control;
    c->transfer=transfer;
#ifdef MATCH_CARD
    c->record=match_card;
    c->playing=plays;
#endif
    uint8_t beacon[40], ip[]={192,168,137,1};
    FILE *f=fopen("beacon.bin","rb");
    assert(f && fread(beacon,1,sizeof(beacon),f)==sizeof(beacon));
    fclose(f);
    assert(link_beacon(c,beacon,sizeof(beacon),ip));
    for (int i=0;i<40;i++)
    {
        beacon[i]^=1;
        assert(!link_beacon(c,beacon,sizeof(beacon),ip));
        beacon[i]^=1;
    }
    int rc=link_session(c,(uint32_t)clock(),(uint32_t)time(NULL));
    fprintf(stderr,"end=%d connected=%d controls=%u\n",rc,connected,controls);
    return rc;
}
