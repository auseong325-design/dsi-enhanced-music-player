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
static int outgoing(void *ctx, const unsigned char *p, size_t n)
{
    (void)ctx;
    // Force partial writes even when the OS has enough pipe capacity.
    return (int)write(STDOUT_FILENO,p,n>577 ? 577 : n);
}

static int incoming(void *ctx, unsigned char *p, size_t n)
{
    (void)ctx;
    return (int)read(STDIN_FILENO,p,n>691 ? 691 : n);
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
    c->data[0]=controls?2:1;
    c->data[1]=0;
    c->data[2]=1;
    c->data[3]=(uint8_t)-3;
    link_put32(c->data+4,controls*1000);
    link_put32(c->data+8,123456);
    const char text[]="바다의 노래\0DSi 테스트";
    memcpy(c->data+12,text,sizeof(text)-1);
    return sizeof(text)-1+12;
}

static bool control(link_client *c, unsigned command)
{
    (void)c;
    controls=command;
    return true;
}

static void transfer(link_client *c, bool start, enum link_result reason)
{
    (void)c; (void)start; (void)reason;
}

int main(int argc,char **argv)
{
    assert(argc==2);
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
