// The application on the PC of usb_link_cart.h: the song it says is playing,
// with a cover and words, notes, and what the DSi asks for. The messages are
// those of tests/usb/pc_app.h, with a clock and mistakes around them.
#pragma once
#include "../usb/pc_app.h"
#include <cstdio>
#include <random>
#include <string>

class TestPcApp
{
    app_t app{};
    unsigned hello=0,state=0,change=0,since=0,repeat=0,repeats=0,answers=0;
    uint32_t base=0;
    bool answered=false,running=false;

    void status(unsigned now)
    {
        app_state(&app,running?1:2,15,position(now),Length);
        state=now+5000;
    }
    void words()
    {
        static uint8_t text[8000];
        unsigned n=0;
        char line[100];
        for (unsigned at=0;at<Length;at+=2000)
        {
            std::snprintf(line,sizeof(line),at%4000?"파도 소리가 %u번 들려요":"Lights along the harbour, %u of them",at/2000+songs);
            n+=app_line(text+n,at,line);
        }
        app_put(&app,APP_LYRICS,text,n);
    }
public:
    enum : unsigned { Length=240000 };
    bool living=false;
    unsigned songs=0,lose=0,lose_notes=0,lost=0,every=0;
    std::minstd_rand random;

    const app_t &heard() const { return app; }
    uint32_t position(unsigned now) const { return (base+(running?now-since:0))%Length; }
    void open(unsigned now,bool sound)
    {
        living=true;
        answered=false;
        app.last=0;                     // the DSi counts from the start as well
        for (auto &o:app.object) o.there=false;
        hello=now;
        running=sound;
        since=now;
    }
    void sound(bool on,unsigned now)
    {
        if (on==running) return;
        base=position(now);
        since=now;
        running=on;
        if (living && answered) status(now);
    }
    void song(unsigned now)
    {
        songs++;
        base=0;
        since=now;
        if (!living || !answered) return;
        char title[64];
        std::snprintf(title,sizeof(title),songs&1?"Harbour lights %u":"항구의 불빛 %u",songs);
        app_song(&app,title,songs%3?"Paper Boats":"종이배","Night ferry","Test player");
        status(now);
        // Not every song has them.
        if (songs%4==3) app_put(&app,APP_LYRICS,nullptr,0); else words();
        if (songs%5==4) app_put(&app,APP_COVER,nullptr,0); else app_cover(&app,songs*7);
        if (every) change=now+every;
    }
    void note(int color)
    {
        uint8_t text[64]={uint8_t(color),0};
        int n=std::snprintf((char*)text+2,sizeof(text)-2,"우유와 건전지 %u",app.object[APP_NOTE].serial+1u);
        app_put(&app,APP_NOTE,text,unsigned(n)+2);
        repeats=3;
        repeat=0;
        answers=answered_notes();
    }
    unsigned answered_notes() const { return app.notes[0]+app.notes[1]+app.notes[2]; }
    void changes(unsigned ms,unsigned now) { every=ms; change=now+ms; }
    void bye() { app_put(&app,APP_BYE,nullptr,0); }
    bool piece(uint8_t report[64],unsigned now)
    {
        if (!living) return false;
        if (now>=hello) { app_hello(&app); hello=now+(answered?5000:1000); }
        if (answered && now>=state) status(now);
        if (change && now>=change) { change=0; song(now); }
        // A note without an answer is sent twice more, with the same number.
        if (repeats && answered_notes()!=answers) repeats=0;
        if (repeats && repeat && now>=repeat) { app.object[APP_NOTE].at=0; app.object[APP_NOTE].there=true; repeat=0; }
        while (app_piece(&app,report))
        {
            if (report[1]==APP_BYE) living=false;
            if (report[1]==APP_NOTE && !app.object[APP_NOTE].there) repeat=--repeats?now+2000:0;
            unsigned &fate=report[1]==APP_NOTE?lose_notes:lose;
            if (!fate || report[1]==APP_HELLO || report[1]==APP_BYE) return true;
            fate--;                     // sent, as far as the application knows
            lost++;
        }
        return false;
    }
    // The form is right and what it says is not.
    void junk(uint8_t report[64])
    {
        for (int i=0;i<64;i++) report[i]=uint8_t(random()>>7);
        report[0]=2;
        switch (random()%4)
        {
            case 0: report[1]=uint8_t(8+random()%248); break;           // no such kind
            case 1: report[1]=uint8_t(1+random()%7); report[7]=uint8_t(57+random()%199); break;
            case 2: report[1]=uint8_t(1+random()%6); report[4]=report[6]=255; break;    // far too large, and beyond
            default: report[1]=0; break;
        }
    }
    // 1: play, -1: pause, 0: nothing the sound has to do with.
    int told(const uint8_t *letter,unsigned now)
    {
        app_told(&app,letter);
        if (letter[0]==1 && !answered)
        {
            answered=true;
            if (songs) songs--;
            uint32_t was=base;
            song(now);
            base=was;
            status(now);
        }
        if (letter[0]==3) { base=app.seek%Length; since=now; status(now); }
        return letter[0]==4?-1:letter[0]==5;
    }
};
