// A PC for the linked speaker: sound, remote control and volume. The firmware
// is tests/usb/dspico.h, the one of the protocol test. It stops for good on
// everything that stops the real one, and here with the real player, its
// timing and its storage around it.
//
// The PC enumerates the way Windows does, in eighths of a millisecond, and
// answers the keys: volume and mute with a request of its own, play and pause
// by selecting alt 1 and alt 0. usb-plan.txt adds what a user does at the PC,
// one "<ms since the last attach> <verb> [number]" per line. With "app" the
// PC has the application of usb_app.h as well.
#pragma once
#include "usb_cart.h"
#include "usb_app.h"
#include "../usb/dspico.h"
#include <functional>
#include <sstream>
#include <string>

class TestLinkCart final : public TestUsbCart
{
    enum { Plain, Mail, Wrong };        // whose request it is
    struct Request { unsigned type,code,value,index,length; std::vector<Byte> data; std::function<void()> then; int whose=Plain; };
    struct Plan { unsigned at; std::string verb; int number; };
    dsp_t fw{};
    dsh_t pc{};
    std::array<Word,128> block{};
    std::deque<Request> queue_;
    std::vector<Plan> plan;
    size_t planned=0;
    std::function<void()> then;
    std::ofstream keylog{"usb-keys.txt"};
    unsigned slot=0,ms=0,hush=0,calls=0,resets=0,refused=0,failed=0,product=0,played=0,least=~0u,wakes=0,heard=0;
    int slider=100,answer=2;            // the volume of the PC, and how fast it reacts
    unsigned react=0;
    std::deque<std::pair<unsigned,Byte>> reactions;
    TestPcApp app;
    unsigned told=0,ready=0,noise=0,pieces=0,junk=0,wrong=0,left=0;
    bool posting=false,leaves=false;
    int whose=Plain;
    bool taken=false,line=false,muted=false,running=false,attached=false,deaf=false,wanted=true;

    void check() { if (fw.dead && !dead) kill(fw.dead); }
    // The firmware raises its line with the first event and lowers it with
    // the last one that is read. Only the edge is an interrupt.
    void edge()
    {
        bool now=dsp_line(&fw);
        if (now && !line) system->SetIRQ(1,melonDS::IRQ_CartIREQMC);
        line=now;
    }
    void ask(unsigned type,unsigned code,unsigned value,unsigned index,unsigned length,
             std::vector<Byte> bytes={},std::function<void()> after={})
    {
        queue_.push_back({type,code,value,index,length,std::move(bytes),std::move(after)});
    }
    int decibel() const
    {
        if (slider<=0) return -32768;
        return int(std::lround(20*std::log10(slider/100.0)*16))*16;
    }
    void send_volume()
    {
        int v=decibel();
        ask(0x21,1,0x0200,0x0300,2,{Byte(v),Byte(v>>8)});
    }
    void send_mute() { ask(0x21,1,0x0100,0x0300,1,{Byte(muted)}); }
    void play(bool on)
    {
        running=on;
        ask(1,11,on,1,0,{},[this]{ hush=2; });
        app.sound(on,ms);
    }
    void bus_reset()
    {
        resets++;
        queue_.clear();
        then=nullptr;
        posting=leaves=false;
        dsh_reset(&pc);
        if (app.living) app.open(ms,running);
    }
    void enumerate()
    {
        ask(0x80,6,0x0100,0,64,{},[this]
        {
            stage++;
            product=pc.data[10]|pc.data[11]<<8;
            dsh_reset(&pc);
        });
        ask(0,5,12,0,0);
        ask(0x80,6,0x0100,0,18);
        ask(0x80,6,0x0200,0,255,{},[this]
        {
            unsigned total=pc.data[2]|pc.data[3]<<8;
            if (pc.done!=total) failed++;
            else stage++;
        });
        ask(0x80,6,0x0300,0,255);
        ask(0x80,6,0x0302,0x409,255);
        ask(0x80,6,0x0600,0,10);        // a full-speed device refuses this
        ask(0x80,0,0,0,2);
        ask(0,9,1,0,0);
        ask(0x21,10,0,2,0);
        ask(0x81,6,0x2200,2,255,{},[this]{ pc.polls=true; pc.numbered=product==0x5d1d; });
        ask(1,11,0,1,0);
        for (unsigned code:{0x81u,0x82u,0x83u,0x84u}) ask(0xa1,code,0x0200,0x0300,2);
        ask(0xa1,0x81,0x0100,0x0300,1);
        send_mute();
        send_volume();
        ask(0,3,1,0,0);
        if (wanted) play(true);
    }
    void act(const Plan &p)
    {
        if (p.verb=="slider") { slider=p.number; send_volume(); }
        else if (p.verb=="mute") { muted=p.number; send_mute(); }
        else if (p.verb=="play") play(p.number);
        else if (p.verb=="deaf") deaf=p.number;
        else if (p.verb=="answer") answer=p.number;
        else if (p.verb=="wakes") ask(0,p.number?3:1,1,0,0);
        else if (p.verb=="stall") { ask(2,3,0,0x82,0); ask(2,1,0,0x82,0); }
        else if (p.verb=="sleep") dsh_sleep(&pc);
        else if (p.verb=="wake") { if (pc.asleep) dsh_wake(&pc); }
        else if (p.verb=="reset") { bus_reset(); enumerate(); }
        else if (p.verb=="break") kill("test case");
        else if (p.verb=="app")
        {
            if (p.number==1) { if (!app.songs) app.songs=1; app.open(ms,running); }
            else if (p.number) app.living=false;        // gone without a word
            else app.bye();
        }
        else if (p.verb=="song") app.song(ms);
        else if (p.verb=="note") app.note(p.number);
        else if (p.verb=="lose") app.lose=unsigned(p.number);
        else if (p.verb=="unheard") app.lose_notes=unsigned(p.number);
        else if (p.verb=="noise") noise=unsigned(p.number);
        else if (p.verb=="changes") app.changes(unsigned(p.number),ms);
        else throw std::runtime_error("unknown plan: "+p.verb);
    }
    // One report of the application every 4 ms at most, and none while one
    // is under way. With noise some of them are not what they should be.
    void post()
    {
        if (!pc.numbered || !pc.polls || posting || ms<ready || !app.living) return;
        Byte report[64]{};
        Request q{0x21,9,0x0202,2,64,{},{},Mail};
        unsigned dice=noise && !(app.random()%noise)?1+app.random()%3:0;
        if (dice==1)
        {
            static const unsigned bad[][4]={{0x0202,2,63,2},{0x0202,2,65,2},{0x0202,2,0,2},{0x0202,2,512,2},{0x0202,1,64,2},
                                            {0x0203,2,64,2},{0x0302,2,64,2},{0x0201,2,64,2},{0x0202,2,64,1},{0x0202,2,64,0}};
            auto &b=bad[app.random()%(sizeof(bad)/sizeof(*bad))];
            q.value=b[0]; q.index=b[1]; q.length=b[2]; q.whose=Wrong;
            q.data.assign(std::max(b[2],64u),Byte(app.random()));
            q.data[0]=Byte(b[3]);
        }
        else
        {
            if (dice==2) { app.junk(report); junk++; }
            else if (!app.piece(report,ms)) return;
            else pieces++;
            q.data.assign(report,report+64);
            leaves=dice==3;             // and nobody waits for the answer
        }
        posting=true;
        ready=ms+4;
        queue_.push_back(std::move(q));
    }
    void letter(const Byte *p)
    {
        int sound=app.told(p+1,ms);
        if (sound>0 ? !running : sound && running) play(sound>0);
    }
    void react_to(Byte keys)
    {
        if (keys&3 && app.living) app.song(ms);
        if (keys&4) play(!running);
        if (deaf) return;
        if (keys&8 && slider<100) { slider+=2; send_volume(); }
        if (keys&16 && slider>0) { slider-=2; send_volume(); }
        if (keys&32) { muted=!muted; send_mute(); }
    }
    void millisecond()
    {
        ms++;
        age++;
        if (ms==2) { bus_reset(); enumerate(); }
        while (planned<plan.size() && plan[planned].at<=ms) act(plan[planned++]);
        while (!reactions.empty() && reactions.front().first<=ms)
        {
            react_to(reactions.front().second);
            reactions.pop_front();
        }
        if (fw.waking)
        {
            if (!pc.asleep && !wakes) failed++;
            if (pc.asleep && !pc.wakes) kill("woke a host that did not ask for it");
            if (++calls>20) { pc.asleep=false; fw.waking=false; calls=0; wakes++; }
        }
        if (pc.asleep) return;
        post();
        reference=system->SchedList[Timer].Timestamp-4189;
        if (hush) { hush--; dsp_bus_frame(&fw); return; }
        std::array<Word,48> sound;
        if (pc.alt) for (unsigned i=0;i<48;i++)
        {
            double t=6.283185307179586*(double(played)*48+i)/48000.0;
            auto l=uint16_t(int16_t(std::lround(19000*std::sin(997*t))));
            auto r=uint16_t(int16_t(std::lround(12500*std::sin(1499*t))));
            sound[i]=l|(Word(r)<<16);
        }
        unsigned missed=pc.missed,sent=pc.sent;
        dsh_frame(&pc,sound.data());
        if (pc.alt) { played++; total++; }
        // The time until the next packet may come runs from here.
        taken=pc.sent!=sent;
        if (pc.missed!=missed && missed<8) log<<"late at "<<ms<<" ms"<<std::endl;
    }
    void tick() override
    {
        system->ScheduleEvent(Timer,true,4189,0,0);
        if (dead || !attached || !fw.irq) return;
        if (!(slot++&7)) millisecond();
        if (!dead && !pc.asleep)
        {
            if ((slot&7)==5 && dsh_remote(&pc))
            {
                keylog<<ms<<" "<<unsigned(pc.keys)<<"\n";
                if (pc.keys) reactions.push_back({ms+unsigned(answer),pc.keys});
            }
            while (told!=pc.letters) letter(pc.letter[told++%64]);
            if (!pc.stage && !queue_.empty())
            {
                Request q=std::move(queue_.front());
                queue_.pop_front();
                then=std::move(q.then);
                whose=q.whose;
                dsh_ask(&pc,q.type,q.code,q.value,q.index,q.length,q.data.empty()?nullptr:q.data.data());
            }
            else if (pc.stage==DSH_OUT && whose==Mail && leaves)
            {
                // The next request begins in the place of the data.
                pc.stage=DSH_IDLE;
                posting=leaves=false;
                left++;
            }
            else if (pc.stage)
            {
                dsh_step(&pc);
                if (!pc.stage)
                {
                    if (whose!=Plain) posting=leaves=false;
                    if (whose==Wrong) ++(pc.result==DSH_REFUSED?wrong:failed);
                    else if (pc.result==DSH_REFUSED) refused++;
                    if (pc.result==DSH_LATE) { failed++; log<<"no answer at "<<ms<<" ms"<<std::endl; }
                    if (pc.result==DSH_OK && then) { auto f=std::move(then); then=nullptr; f(); }
                }
            }
        }
        check();
        edge();
    }
    void leave()
    {
        // Gone with a key down, as far as this PC can tell.
        if (pc.keys) { heard++; log<<"left with key "<<unsigned(pc.keys)<<" down"<<std::endl; }
        attached=false;
        queue_.clear();
        reactions.clear();
        then=nullptr;
        posting=leaves=false;
        dsh_forget(&pc);
    }
    void control() override
    {
        spend(sub==1?1000:sub==8?8:sub==16 && ep&128?5+len*0.05:4);
        if (sub==16 && ep==1 && taken)
        {
            uint64_t delta=system->ARM7Timestamp-reference;
            if (delta>worst) worst=delta;
            taken=false;
        }
        dsp_command(&fw,sub,ep,bank,Word(len));
        check();
        if (dead) return;
        switch (sub)
        {
            case 1: case 4:
                if (attached) throw std::runtime_error("attached twice");
                inits=fw.inits;
                attached=true;
                attaches++;
                ms=slot=ready=0;
                planned=0;
                hush=0;
                dsh_forget(&pc);
                break;
            case 5: if (attached) { leave(); dsp_bus_idle(&fw); } break;
            case 17: sessions++; break;
            case 18: active=false; edge(); return;
            default: break;
        }
        if (sub!=14) active=true;
        edge();
    }
public:
    explicit TestLinkCart(const melonDS::NDSCart::CartCommon& rom) : TestUsbCart(rom,true,false)
    {
        dsh_init(&pc,&fw);
        std::ifstream file("usb-plan.txt");
        std::string text;
        while (std::getline(file,text))
        {
            std::istringstream words(text);
            Plan p{0,"",0};
            words>>p.at>>p.verb>>p.number;
            if (p.verb.empty()) continue;
            // What the PC is like, before it meets the console.
            if (p.verb=="remembers") slider=p.number;
            else if (p.verb=="silent") wanted=false;
            else plan.push_back(p);
        }
    }
    void finish() override
    {
        system->CancelEvent(Timer);
        system->UnregisterEventFuncs(Timer);
        unsigned presses=0;
        for (unsigned n:pc.presses) presses+=n;
        const app_t &a=app.heard();
        log<<"app="<<app.living<<" songs="<<app.songs<<" pieces="<<pieces<<" lost_pieces="<<app.lost<<" left_pieces="<<left
           <<" junk="<<junk<<" wrong="<<wrong<<" letters="<<pc.letters<<" hellos="<<a.hellos<<" flags="<<unsigned(a.flags)
           <<" retries="<<a.retries<<" wants="<<a.wants<<" seeks="<<a.seeks<<" seek="<<a.seek<<" pauses="<<a.pauses<<" plays="<<a.plays
           <<" saved="<<a.notes[0]<<" shown="<<a.notes[1]<<" refused_notes="<<a.notes[2]<<" strange_letters="<<a.strange<<" ";
        log<<"product="<<product<<" age="<<age<<" total="<<total<<" sent="<<pc.sent<<" misses="<<pc.missed
           <<" reads="<<reads<<" max="<<worst<<" requests="<<pc.requests<<" refused="<<refused<<" failed="<<failed
           <<" reports="<<pc.reports<<" presses="<<presses<<" next="<<pc.presses[0]<<" prev="<<pc.presses[1]
           <<" play="<<pc.presses[2]<<" louder="<<pc.presses[3]<<" softer="<<pc.presses[4]<<" mutes="<<pc.presses[5]
           <<" releases="<<pc.releases<<" down="<<unsigned(pc.keys)<<" left="<<heard<<" hold="<<pc.longest_hold
           <<" dropped="<<pc.dropped<<" strange="<<pc.strange<<" toggles="<<fw.wrong_toggle<<" lost="<<fw.lost_events
           <<" frames="<<fw.frame_events<<" memory="<<fw.most_memory<<" closes="<<fw.closes<<" wakes="<<wakes
           <<" slider="<<slider<<" muted="<<muted<<" resets="<<resets<<" sectors="<<sectors<<" after="<<after
           <<" writes="<<writes<<" descriptors="<<stage<<" sessions="<<sessions<<" attaches="<<attaches
           <<" commands="<<commands<<" active="<<active<<" inits="<<inits<<" late="<<late<<" dead="<<dead
           <<" garbage="<<garbage<<std::endl;
        out.close();
    }
    void ROMCommandStart(melonDS::NDSCart::NDSCartSlot& cartslot,const Byte* c) override
    {
        TestUsbCart::ROMCommandStart(cartslot,c);
        if (command==0xe9) block.fill(0);
        if (command==0xea)
        {
            dsp_read(&fw,ep,bank,block.data());
            if (ep==1) reads++;
            else if (ep && ep!=15) throw std::runtime_error("read outside USB block");
        }
    }
    Word ROMCommandReceive() override
    {
        if (command==0xeb)
        {
            Word v=dsp_dequeue(&fw);
            line=dsp_line(&fw);
            return v;
        }
        if (command!=0xea) return TestUsbCart::ROMCommandReceive();
        if (pos>=128) throw std::runtime_error("read outside USB block");
        return block[pos++];
    }
    void ROMCommandTransmit(Word value) override
    {
        if (command!=0xe9) return TestUsbCart::ROMCommandTransmit(value);
        if (pos>=128) throw std::runtime_error("write outside USB block");
        block[pos++]=value;
    }
    void ROMCommandFinish() override
    {
        if (command!=0xe9) return TestUsbCart::ROMCommandFinish();
        if (len && pos!=128) throw std::runtime_error("incomplete block");
        spend(len?(bank?5+len*0.05:2):0);
        dsp_write(&fw,sub,ep,bank,Word(len),block.data());
        check();
        if (!dead) edge();
    }
};
