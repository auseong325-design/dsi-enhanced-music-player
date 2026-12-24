// The other end of song.twl.c for the tests: an application that sends its
// objects in pieces, goes on from where the DSi asks, and keeps what it was
// told. No product and no real song.
#ifndef TEST_PC_APP_H
#define TEST_PC_APP_H
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { APP_HELLO=1, APP_STATE, APP_SONG, APP_COVER, APP_LYRICS, APP_NOTE, APP_BYE, APP_KINDS };
typedef struct {
    struct { uint8_t serial; bool there; uint16_t size, at; uint8_t data[24000]; } object[APP_KINDS];
    unsigned retries, wants, pauses, plays, seeks, nexts, previous, notes[3], hellos, strange, sent;
    uint32_t seek;
    int steps;                  // of the volume
    unsigned mutes;
    uint8_t flags, last;
} app_t;

static inline void app_put(app_t *a,unsigned kind,const void *data,unsigned size)
{
    assert(size<=sizeof(a->object[0].data));
    if (!++a->object[kind].serial) a->object[kind].serial=1;
    a->object[kind].there=true;
    a->object[kind].size=(uint16_t)size;
    a->object[kind].at=0;
    if (size) memcpy(a->object[kind].data,data,size);
}
static inline void app_word(uint8_t *p,uint32_t v) { for (int i=0;i<4;i++) p[i]=(uint8_t)(v>>i*8); }
static inline void app_state(app_t *a,unsigned status,unsigned can,uint32_t position,uint32_t length)
{
    uint8_t s[16]={(uint8_t)status,(uint8_t)can,a->object[APP_SONG].serial,0};
    app_word(s+4,position); app_word(s+8,length); app_word(s+12,820000000u);
    app_put(a,APP_STATE,s,16);
}
static inline void app_song(app_t *a,const char *title,const char *artist,const char *album,const char *player)
{
    uint8_t s[480]; unsigned n=0;
    const char *f[4]={title,artist,album,player};
    for (int i=0;i<4;i++) { unsigned k=(unsigned)strlen(f[i])+1; assert(n+k<=sizeof(s)); memcpy(s+n,f[i],k); n+=k; }
    app_put(a,APP_SONG,s,n);
}
static inline void app_hello(app_t *a) { app_put(a,APP_HELLO,"\1\3Test",6); }
static inline unsigned app_line(uint8_t *p,uint32_t ms,const char *text)
{
    unsigned n=(unsigned)strlen(text);
    app_word(p,ms); p[4]=(uint8_t)n; memcpy(p+5,text,n);
    return 5+n;
}
static inline void app_cover(app_t *a,unsigned seed)
{
    static uint8_t c[4+96*96*2];
    c[0]=c[2]=96; c[1]=c[3]=0;
    for (unsigned i=0;i<96*96;i++)
    {
        unsigned x=i%96,y=i/96,v=0x8000|((x/4+seed)&31)|((y/4)&31)<<5|(((x+y)/8+seed)&31)<<10;
        c[4+i*2]=(uint8_t)v; c[5+i*2]=(uint8_t)(v>>8);
    }
    app_put(a,APP_COVER,c,sizeof(c));
}
// The next piece as a whole report with its number. False: nothing to say.
static inline bool app_piece(app_t *a,uint8_t report[64])
{
    static const uint8_t order[]={APP_HELLO,APP_BYE,APP_STATE,APP_SONG,APP_NOTE,APP_LYRICS,APP_COVER};
    for (unsigned i=0;i<sizeof(order);i++)
    {
        unsigned k=order[i];
        if (!a->object[k].there) continue;
        unsigned left=a->object[k].size-a->object[k].at,n=left<56?left:56,at=a->object[k].at;
        memset(report,0,64);
        report[0]=2; report[1]=(uint8_t)k; report[2]=a->object[k].serial;
        report[3]=(uint8_t)a->object[k].size; report[4]=(uint8_t)(a->object[k].size>>8);
        report[5]=(uint8_t)at; report[6]=(uint8_t)(at>>8); report[7]=(uint8_t)n;
        memcpy(report+8,a->object[k].data+at,n);
        a->object[k].at=(uint16_t)(at+n);
        if (a->object[k].at==a->object[k].size) a->object[k].there=false;
        a->sent++;
        return true;
    }
    return false;
}
// 15 bytes: a message of the DSi without the number of the report.
static inline void app_told(app_t *a,const uint8_t *p)
{
    switch (p[0])
    {
    case 1: a->hellos++; a->flags=p[3]; assert(p[2]==1); break;
    case 2:
    {
        unsigned k=p[2],at=p[4]|p[5]<<8;
        assert(k && k<APP_KINDS && !p[3]);
        a->retries++;
        if (p[1]!=a->object[k].serial) break;       // of an object that is history
        assert(at<=a->object[k].size);
        a->object[k].at=(uint16_t)at;
        a->object[k].there=at<a->object[k].size;
        break;
    }
    case 3: a->seeks++; a->seek=p[2]|p[3]<<8|p[4]<<16|(uint32_t)p[5]<<24; break;
    case 4: a->pauses++; break;
    case 5: a->plays++; break;
    case 6: assert(p[2]<3); if (p[1]==a->object[APP_NOTE].serial) a->notes[p[2]]++; break;
    case 7: a->wants++; assert(p[2]==APP_SONG || p[2]==APP_COVER || p[2]==APP_LYRICS);
            // The name comes back as it was, cover and words as something new.
            if (p[2]!=APP_SONG && a->object[p[2]].serial && !++a->object[p[2]].serial) a->object[p[2]].serial=1;
            a->object[p[2]].at=0; a->object[p[2]].there=a->object[p[2]].serial!=0; break;
    case 8: a->nexts++; break;
    case 9: a->previous++; break;
    case 10: a->steps+=(int8_t)p[2]; break;
    case 11: a->mutes++; break;
    default: a->strange++;
    }
    if (p[0]!=2 && p[0]!=6) { assert(p[1]!=a->last); a->last=p[1]; }
}
#endif
