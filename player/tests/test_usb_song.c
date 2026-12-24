// song.twl.c: pieces in order, with gaps, twice, mixed and made of noise.
#include <stdio.h>
#include <stdlib.h>
#include "song.h"
#include "usb/pc_app.h"

static app_t app;
static uint32_t rng=20261223;
static uint32_t rnd(uint32_t n) { rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return n?rng%n:0; }

// One report of the PC, 4 ms, and the answers. lose: of 256.
static unsigned lost;
static bool turn(unsigned lose)
{
    uint8_t r[64],l[MAIL_OUT];
    bool any=app_piece(&app,r);
    if (any)
    {
        if (rnd(256)<lose) lost++;
        else { pc_song_take(r+1); if (rnd(256)<lose) pc_song_take(r+1); }
    }
    pc_song_tick(4);
    while (pc_song_letter(l)) app_told(&app,l);
    return any;
}
static void turns(unsigned n,unsigned lose) { while (n--) turn(lose); }
static void quiet(unsigned lose) { unsigned idle=0; for (unsigned i=0;i<60000 && idle<2300;i++) idle=turn(lose)?0:idle+1; assert(idle>=2300 || lose); }

static unsigned words(uint8_t *p,unsigned lines)
{
    unsigned n=0;
    char text[64];
    for (unsigned i=0;i<lines;i++) { snprintf(text,sizeof(text),"줄 %u / line %u",i,i); n+=app_line(p+n,1000+i*2500,text); }
    return n;
}
static void lyrics(unsigned lines)
{
    static uint8_t b[24000];
    app_put(&app,APP_LYRICS,b,words(b,lines));
}
static void check_lyrics(unsigned lines)
{
    lyrics_t l;
    assert(pc_song()->lines==lines && pc_song()->timed && pc_song_lyrics(&l) && l.count==(int)lines);
    for (unsigned i=0;i<lines;i++)
    {
        char text[64];
        snprintf(text,sizeof(text),"줄 %u / line %u",i,i);
        assert(l.lines[i].ms==1000+i*2500 && !strcmp(l.lines[i].text,text));
    }
    free(l.lines); free(l.buf);
}
static void check_cover(void)
{
    const pc_song_t *s=pc_song();
    assert(s->cover);
    for (unsigned i=0;i<96*96;i++)
        assert(s->cover[i]==(app.object[APP_COVER].data[4+i*2]|app.object[APP_COVER].data[5+i*2]<<8));
}

static void whole(void)
{
    assert(!pc_song() && !pc_song_say(SAY_NEXT,0));
    pc_song_tick(100);
    assert(pc_song_open(true) && !pc_song());
    app_hello(&app);
    turns(2,0);
    assert(pc_song() && app.hellos==1 && app.flags==1 && !strcmp(pc_song()->name,"Test") && !pc_song()->known);
    app_song(&app,"첫 노래","A band","The album","Player");
    app_state(&app,PC_PLAYING,15,5000,200000);
    uint32_t revision=pc_song()->revision;
    turns(6,0);
    const pc_song_t *s=pc_song();
    assert(s->known && s->revision!=revision && !strcmp(s->title,"첫 노래") && !strcmp(s->artist,"A band") &&
           !strcmp(s->album,"The album") && !strcmp(s->player,"Player") && s->can==15 && s->length==200000);
    assert(s->position>=5000 && s->position<=5040);
    lyrics(80);
    app_cover(&app,3);
    quiet(0);
    check_lyrics(80);
    check_cover();
    assert(!app.retries && !app.wants);
    // Nothing for 12 seconds: gone. (quiet() took 9.2 of them.)
    app_state(&app,PC_PLAYING,15,60000,200000);
    turns(1,0);
    uint32_t at=s->position;
    assert(at>=60000 && at<=60004);
    for (int i=0;i<1000;i++) pc_song_tick(10);
    assert(pc_song() && s->position==at+10000);
    // Paused, it stands still. A little drift does not make it jump.
    app_state(&app,PC_PAUSED,15,71000,200000);
    turns(1,0);
    pc_song_tick(500);
    assert(s->position==71000 && s->status==PC_PAUSED);
    app_state(&app,PC_PLAYING,15,71000,200000);
    turns(1,0);
    pc_song_tick(1000);
    app_state(&app,PC_PLAYING,15,71904,200000);
    turns(1,0);
    assert(s->position>71904 && s->position<72010);
    // A position the user chose is not taken back by what was on its way.
    assert(pc_song_say(SAY_SEEK,150000));
    app_state(&app,PC_PLAYING,15,72000,200000);
    turns(3,0);
    assert(s->position>=150000 && app.seeks==1 && app.seek==150000);
    pc_song_tick(1000);
    app_state(&app,PC_PLAYING,15,151000,200000);
    turns(1,0);
    assert(s->position>150900 && s->position<151200);
    pc_song_say(SAY_SEEK,900000);
    turns(1,0);
    assert(app.seek==200000 && s->position==200000);
    assert(pc_song_say(SAY_PAUSE,0) && pc_song_say(SAY_PLAY,0) && pc_song_say(SAY_NEXT,0) && pc_song_say(SAY_PREVIOUS,0));
    turns(1,0);
    assert(app.pauses==1 && app.plays==1 && app.nexts==1 && app.previous==1);
    // Eight wait, the ninth is refused.
    for (int i=0;i<8;i++) assert(pc_song_say(SAY_NEXT,0));
    assert(!pc_song_say(SAY_NEXT,0));
    turns(1,0);
    assert(app.nexts==9);
    // The next song: the old cover and the old words are gone at once.
    app_song(&app,"Second","","","");
    app_state(&app,PC_PLAYING,3,0,0);
    turns(1,0);
    assert(!s->known && !s->cover && !s->lines);
    turns(1,0);
    assert(s->known && !strcmp(s->title,"Second") && !*s->artist && !s->length);
    // No cover, and words without times.
    app_put(&app,APP_COVER,NULL,0);
    uint8_t b[200]; unsigned n=app_line(b,0xffffffffu,"one"); n+=app_line(b+n,0xffffffffu,""); n+=app_line(b+n,0xffffffffu,"three\tx");
    app_put(&app,APP_LYRICS,b,n);
    turns(4,0);
    lyrics_t l;
    assert(!s->cover && s->lines==3 && !s->timed && pc_song_lyrics(&l) && !strcmp(l.lines[2].text,"three x"));
    free(l.lines); free(l.buf);
    // A name that never comes is asked for.
    app.object[APP_SONG].serial=200;
    app_state(&app,PC_PLAYING,15,0,1000);
    turns(500,0);
    assert(app.wants>=1 && s->known);
    app_put(&app,APP_BYE,NULL,0);
    turns(1,0);
    assert(!pc_song());
    pc_song_close();
    assert(!pc_song());
}

static void notes(void)
{
    unsigned color=9;
    assert(pc_song_open(false));
    app_hello(&app);
    turns(1,0);
    assert(!app.flags && !pc_song_note(&color));
    app_put(&app,APP_NOTE,"\3\0우유 사기\n두 줄\1",24);
    turns(1,0);
    const char *t=pc_song_note(&color);
    assert(t && color==3 && !strcmp(t,"우유 사기\n두 줄 ") && !pc_song_note(&color));
    pc_note_done(PC_NOTE_SHOWN);
    turns(1,0);
    assert(app.notes[PC_NOTE_SHOWN]==1);
    // The answer was lost: the same note again is only answered again.
    app.object[APP_NOTE].at=0; app.object[APP_NOTE].there=true;
    turns(1,0);
    assert(app.notes[PC_NOTE_SHOWN]==2 && !pc_song_note(&color));
    app_put(&app,APP_NOTE,"\3\0",2);
    turns(1,0);
    assert(app.notes[PC_NOTE_REFUSED]==1 && !pc_song_note(&color));
    pc_song_close();
}

// Words in one piece and a cover, both lost to the last piece: nothing tells
// that they exist, so they are asked for once more. "None" is an answer.
static void late(void)
{
    assert(pc_song_open(true));
    app_hello(&app);
    app_song(&app,"Lost","X","Y","Z");
    app_state(&app,PC_PLAYING,15,0,200000);
    turns(3,0);
    lyrics(1);
    app_cover(&app,7);
    turns(400,256);
    assert(pc_song()->known && !pc_song()->lines && !pc_song()->cover);
    const unsigned before=app.wants;
    for (int i=0;i<4;i++) { turns(900,0); app_state(&app,PC_PLAYING,15,0,200000); }
    assert(app.wants==before+2);
    check_lyrics(1);
    check_cover();
    for (int i=0;i<30;i++) { turns(900,0); app_state(&app,PC_PLAYING,15,0,200000); }
    assert(app.wants==before+2);
    app_song(&app,"Without","X","Y","Z");
    app_state(&app,PC_PLAYING,15,0,200000);
    app_put(&app,APP_LYRICS,NULL,0);
    app_put(&app,APP_COVER,NULL,0);
    for (int i=0;i<30;i++) { turns(900,0); app_state(&app,PC_PLAYING,15,0,200000); }
    assert(app.wants==before+2 && pc_song()->known && !pc_song()->lines && !pc_song()->cover);
    // An application that never answers is asked twice and then left alone.
    app_song(&app,"Silent","X","Y","Z");
    app_state(&app,PC_PLAYING,15,0,200000);
    app.object[APP_LYRICS].serial=app.object[APP_COVER].serial=0;
    for (int i=0;i<60;i++) { turns(900,0); app_state(&app,PC_PLAYING,15,0,200000); }
    assert(app.wants==before+6);
    pc_song_close();
}

// A PC that loses reports, sends some twice and changes its mind.
static void losses(void)
{
    assert(pc_song_open(true));
    app_hello(&app);
    turns(3,0);
    unsigned before=app.retries,full=0;
    lost=0;
    for (unsigned song=0;song<120;song++)
    {
        char title[32]; snprintf(title,sizeof(title),"Song %u",song);
        unsigned lines=1+rnd(300),lose=rnd(3)?rnd(60):0;
        app_song(&app,title,"X","Y","Z");
        app_state(&app,PC_PLAYING,15,rnd(100000),200000);
        lyrics(lines);
        app_cover(&app,song);
        if (rnd(4)==0) { turns(rnd(400),lose); continue; }      // skipped
        for (unsigned i=0;i<30;i++) { turns(250,lose); app_state(&app,PC_PLAYING,15,1000,200000); }
        turns(1000,0);
        app_hello(&app);
        turns(1,0);
        const pc_song_t *s=pc_song();
        assert(s && s->known && !strcmp(s->title,title));
        check_lyrics(lines);
        check_cover();
        full++;
    }
    assert(full>60 && lost>1000 && app.retries>before && !app.strange);
    printf("pieces: %u sent, %u lost, %u questions, %u of 120 songs whole, the others skipped\n",app.sent,lost,app.retries-before,full);
    pc_song_close();
}

// One piece, and what of it has arrived: a question names the place.
static void piece(unsigned kind,unsigned serial,unsigned whole,unsigned at,unsigned n)
{
    static uint8_t r[MAIL_IN];
    memset(r,'a',sizeof(r));
    r[0]=(uint8_t)kind; r[1]=(uint8_t)serial; r[2]=(uint8_t)whole; r[3]=(uint8_t)(whole>>8);
    r[4]=(uint8_t)at; r[5]=(uint8_t)(at>>8); r[6]=(uint8_t)n;
    pc_song_take(r);
}
static bool asked(void)
{
    uint8_t l[MAIL_OUT];
    bool any=false;
    for (int i=0;i<8;i++) { pc_song_tick(1000); while (pc_song_letter(l)) any|=l[0]==SAY_RETRY; }
    return any;
}

// The largest of every kind is waited for, one byte more is not even begun.
static void limits(void)
{
    static const uint16_t most[]={0,34,16,480,4+96*96*2,24000,402};
    for (unsigned kind=PC_HELLO;kind<PC_BYE;kind++)
    {
        assert(pc_song_open(true));
        for (unsigned whole=most[kind]+1u;whole<65536;whole=whole*2+1)
            for (unsigned at=0,n;at<whole;at+=n) piece(kind,5,whole,at,n=whole-at<56?whole-at:56);
        assert(!pc_song() && !asked());
        for (unsigned n=57;n<256;n++) piece(kind,6,most[kind],0,n);
        assert(!pc_song() && !asked());
        piece(kind,7,most[kind],0,1);
        assert(pc_song() && asked());
        pc_song_close();
    }
}

// Twelve seconds of nothing, and the application is taken for gone.
static void silence(void)
{
    assert(pc_song_open(true));
    app_hello(&app);
    app_song(&app,"Here","X","Y","Z");
    app_state(&app,PC_PLAYING,15,0,200000);
    turns(4,0);
    assert(pc_song()->known);
    for (int i=0;i<1199;i++) pc_song_tick(10);
    assert(pc_song());
    for (int i=0;i<3;i++) pc_song_tick(10);
    assert(!pc_song() && !pc_song_say(SAY_NEXT,0));
    app_hello(&app);
    app_state(&app,PC_PLAYING,15,0,200000);
    turns(3,0);
    assert(pc_song() && !pc_song()->known);
    pc_song_close();
}

// Steps of the volume are one letter until it leaves, and never more than 50.
static void volume(void)
{
    uint8_t l[MAIL_OUT];
    assert(pc_song_open(false) && !pc_song_say(SAY_VOLUME,1));
    app_hello(&app);
    turns(2,0);
    while (pc_song_letter(l)) {}
    assert(pc_song() && !pc_song()->counted);
    static const int turned[]={1,-2,60,-3};
    for (int i=0;i<4;i++) assert(pc_song_say(SAY_VOLUME,(uint32_t)turned[i]));
    assert(pc_song_letter(l) && l[0]==SAY_VOLUME && l[1] && (int8_t)l[2]==47);
    assert(pc_song_say(SAY_VOLUME,(uint32_t)-90) && pc_song_letter(l) && (int8_t)l[2]==-50);
    const uint8_t serial=l[1];
    assert(!pc_song_letter(l));
    assert(pc_song_say(SAY_VOLUME,2) && pc_song_say(SAY_MUTE,0) && pc_song_say(SAY_VOLUME,(uint32_t)-1) && pc_song_say(SAY_VOLUME,(uint32_t)-1));
    assert(pc_song_letter(l) && l[0]==SAY_VOLUME && l[2]==2 && l[1]!=serial);
    assert(pc_song_letter(l) && l[0]==SAY_MUTE);
    assert(pc_song_letter(l) && l[0]==SAY_VOLUME && (int8_t)l[2]==-2 && !pc_song_letter(l));
    // The PC writes down itself what was heard, as long as it says so.
    uint8_t hello[MAIL_IN]={PC_HELLO,9,4,0,0,0,4,1,7,'P','C'};
    pc_song_take(hello);
    assert(pc_song()->counted && !strcmp(pc_song()->name,"PC"));
    hello[8]=3;
    pc_song_take(hello);
    assert(!pc_song()->counted);
    pc_song_close();
}

// Noise, half of it nearly right. The sanitizers watch the memory.
static void noise(void)
{
    assert(pc_song_open(true));
    static uint8_t r[MAIL_IN]; uint8_t l[MAIL_OUT]; unsigned color,accepted=0,letters=0;
    for (unsigned i=0;i<4000000;i++)
    {
        for (int k=0;k<MAIL_IN;k++) r[k]=(uint8_t)rnd(256);
        if (rnd(8)) r[0]=(uint8_t)(1+rnd(7));
        if (r[0]==7 && rnd(200)) r[0]=5;
        if (rnd(4)) { r[1]=(uint8_t)(1+rnd(2)); r[3]=(uint8_t)(rnd(3)?0:rnd(100)); r[4]=0; r[5]=0; r[6]=(uint8_t)rnd(60); if (rnd(2)) { r[2]=r[6]; r[3]=0; } }
        pc_song_take(r);
        pc_song_tick(rnd(20));
        if (!rnd(3)) while (pc_song_letter(l)) letters++;
        const pc_song_t *s=pc_song();
        if (!s) continue;
        accepted++;
        assert(s->status<4 && s->can<16 && strlen(s->title)<sizeof(s->title) && strlen(s->player)<sizeof(s->player));
        assert(!s->length || s->position<=s->length+0u || s->status!=PC_PLAYING);
        lyrics_t y;
        if (!rnd(50) && pc_song_lyrics(&y))
        {
            size_t n=0;
            for (int k=0;k<y.count;k++) { n+=strlen(y.lines[k].text); assert(!k || y.lines[k].ms>=y.lines[k-1].ms); }
            assert(n<=24000); free(y.lines); free(y.buf);
        }
        const char *t=pc_song_note(&color);
        if (t) { assert(color<5 && *t); pc_note_done(rnd(3)); }
    }
    assert(accepted>100000 && letters>1000);
    pc_song_close();
}

int main(void)
{
    whole();
    memset(&app,0,sizeof(app));
    notes();
    memset(&app,0,sizeof(app));
    late();
    losses();
    limits();
    silence();
    volume();
    noise();
    puts("USB song PASS: whole and torn objects, own clock, seek, next song, notes, limits, silence, volume, 4000000 reports of noise");
    return 0;
}
