// A synthetic Slot-1 peripheral for the homebrew test only. The core and
// the .nds on disk stay unchanged. This models the E8..EB interface, not
// the physical RP2040, Windows drivers or a measured DS bus timing budget.
//
// USB is started and ended from the running player. The card serves files
// before and after a session and fails the run on any storage command
// between the first USB command and the DEINIT that ends the session.
#pragma once
#include "NDSCart/CartHomebrew.h"
#include "NDSCart/melonDLDI.h"
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <fstream>
#include <stdexcept>

class TestUsbCart final : public melonDS::NDSCart::CartHomebrew
{
    using Base=melonDS::NDSCart::CartHomebrew;
    using Word=melonDS::u32;
    using Byte=melonDS::u8;
    // The non-HLE SPU test does not instantiate an AAC DSP. Assert that
    // its event slot is unoccupied before scheduling the 1 ms USB host.
    static constexpr auto Timer=melonDS::Event_DSi_DSPHLE;
    melonDS::NDS *system=nullptr;
    std::array<Word,128> data[2]{},ctrl{};
    std::deque<Word> events;
    int command=0,sub=0,ep=0,bank=0,len=0,pos=0,queue=-1,profile=0;
    uint64_t reference=0;
    uint64_t worst=0;
    unsigned age=0,transfers=0,total=0,misses=0,reads=0,open=0,stage=0;
    unsigned sessions=0,attaches=0,commands=0,sectors=0,after=0,writes=0;
    bool enabled=false,irq=false,card=false,active=false,flaky=false;
    std::ofstream out{"usb.s16",std::ios::binary},log{"usb-host.txt"};

    void event(Word v)
    {
        events.push_back(v);
        if (irq) system->SetIRQ(1,melonDS::IRQ_CartIREQMC);
    }
    void request(unsigned type,unsigned code,unsigned value,unsigned index,unsigned size)
    {
        event(0x40000000u|((type&128u)<<22)|(size<<16)|index);
        event(((type&127u)<<24)|(code<<16)|value);
    }
    void complete(unsigned endpoint,unsigned n)
    {
        event(0x30000000u|(n<<8)|endpoint);
    }
    void tick()
    {
        system->ScheduleEvent(Timer,true,33514,0,0);
        if (!enabled || !irq) return;
        age++;
        reference=system->SchedList[Timer].Timestamp-33514;
        if (age==2) event(1);
        if (age==8) request(128,6,256,0,18);
        // A host that gave up after the first descriptor stays silent until
        // the device leaves the bus and comes back.
        if (flaky && attaches==1) return;
        if (age==16) request(0,5,12,0,0);
        if (age==24) request(128,6,512,0,255);
        if (age==32) request(0,9,1,0,0);
        if (age==40) request(1,11,1,1,0);
        if (age==3550) request(1,11,0,1,0);
        if (age==4300) request(1,11,1,1,0);
        if (!open) return;
        if (queue<0)
        {
            if (misses<8) log<<"late at "<<age<<" ms\n";
            misses++;
            return;
        }
        if (profile==1)
        {
            for (unsigned i=0;i<48;i++)
            {
                double t=6.283185307179586*(transfers*48+i)/48000.0;
                auto l=(uint16_t)(int16_t)std::lround(19000*std::sin(997*t));
                auto r=(uint16_t)(int16_t)std::lround(12500*std::sin(1499*t));
                data[queue][i]=l|(Word(r)<<16);
            }
        }
        out.write((const char*)data[queue].data(),192);
        complete(profile,192);
        queue=-1;
        transfers++;
        total++;
    }
    void attach()
    {
        if (enabled) throw std::runtime_error("attached twice");
        enabled=true;
        attaches++;
        age=0;
        open=0;
        queue=-1;
    }
    void control()
    {
        switch (sub)
        {
            case 1: sessions++; transfers=0; attach(); break;
            case 2: complete(128,0); break;
            case 4: attach(); break;
            case 5: enabled=false; break;
            case 15: enabled=irq=active=false; break;
            case 8: open=0; queue=-1; break;
            case 9: throw std::runtime_error("unexpected STALL");
            case 12: if (ep!=12) throw std::runtime_error("address"); break;
            case 13:
                if (ep!=profile || len!=192 || bank!=1) throw std::runtime_error("endpoint");
                open=1; break;
            case 14: events.clear(); break;
            case 16:
                if (ep==0 && len==0) complete(0,0);
                else if (ep==profile && len==192 && queue<0)
                {
                    queue=bank;
                    uint64_t delta=system->ARM7Timestamp-reference;
                    if (delta>worst) worst=delta;
                }
                else throw std::runtime_error("unexpected transfer");
                break;
            case 17: irq=true; break;
            case 18: irq=false; break;
            default: throw std::runtime_error("unknown E8 operation");
        }
    }
public:
    explicit TestUsbCart(const melonDS::NDSCart::CartCommon& rom,bool sink,bool flakyHost)
        : Base(rom.GetROM(),rom.GetROMLength(),rom.ID(),rom.GetROMParams(),nullptr),profile(sink?1:129),
          flaky(flakyHost) {}

    void attachSongCard()
    {
        card=true;
        SetSDCard(melonDS::FATStorage("slot.img",256u<<20,false,"sd"));
    }
    void host(melonDS::NDS& nds)
    {
        if (nds.SchedList[Timer].That) throw std::runtime_error("scheduler conflict");
        system=&nds;
        nds.RegisterEventFuncs(Timer,this,{[](void *p,Word){static_cast<TestUsbCart*>(p)->tick();}});
        nds.ScheduleEvent(Timer,false,33514,0,0);
    }
    void finish()
    {
        system->CancelEvent(Timer);
        system->UnregisterEventFuncs(Timer);
        log<<"ep="<<profile<<" age="<<age<<" transfers="<<transfers<<" total="<<total<<" misses="<<misses
           <<" max="<<worst<<" reads="<<reads<<" sectors="<<sectors<<" after="<<after<<" writes="<<writes
           <<" descriptors="<<stage<<" sessions="<<sessions<<" attaches="<<attaches
           <<" commands="<<commands<<" active="<<active<<std::endl;
        out.close();
    }
    void Reset() override
    {
        CartSD::Reset();
        // Synthetic DLDI identity. Any attempt to use its storage entry
        // points while a USB session is active is a test failure.
        Byte patch[sizeof(melonDS::melonDLDI)];
        std::memcpy(patch,melonDS::melonDLDI,sizeof(patch));
        std::memset(patch+16,0,48);
        std::memcpy(patch+16,"DSpico DLDI",11);
        std::memcpy(patch+96,"PICO",4);
        ApplyDLDIPatch(patch,sizeof(patch),false);
    }
    void ROMCommandStart(melonDS::NDSCart::NDSCartSlot& slot,const Byte* c) override
    {
        if (c[0]==0xc0 || c[0]==0xc1)
        {
            if (active) throw std::runtime_error("DLDI during USB");
            // Without media the SDK's mount attempt reads nothing and fails.
            if (card)
            {
                if (c[0]==0xc1) writes++;
                else { sectors++; if (sessions) after++; }
            }
        }
        command=0;
        if (c[0]<0xe8 || c[0]>0xeb) return Base::ROMCommandStart(slot,c);
        active=true;
        commands++;
        command=c[0]; sub=c[1]; ep=c[2]; bank=c[3]; pos=0;
        len=(c[4]<<24)|(c[5]<<16)|(c[6]<<8)|c[7];
        if (bank>1 || (command==0xe9 && sub>1) || len<0 || len>512)
            throw std::runtime_error("invalid cartridge command");
        if (command==0xe8) control();
    }
    Word ROMCommandReceive() override
    {
        if (command==0xeb)
        {
            if (events.empty()) return 0x80000000u;
            Word v=events.front();
            events.pop_front();
            return events.empty()?v|0x80000000u:v;
        }
        if (command==0xea)
        {
            if (ep!=1 || pos>=128) throw std::runtime_error("read outside USB block");
            if (pos==0) reads++;
            return data[bank][pos++];
        }
        return Base::ROMCommandReceive();
    }
    void ROMCommandTransmit(Word value) override
    {
        if (command!=0xe9) return Base::ROMCommandTransmit(value);
        if (pos>=128) throw std::runtime_error("write outside USB block");
        (ep==128?ctrl:data[sub])[pos++]=value;
    }
    void ROMCommandFinish() override
    {
        if (!command) return Base::ROMCommandFinish();
        if (command==0xe9)
        {
            if (len && pos!=128) throw std::runtime_error("incomplete block");
            if (ep==128)
            {
                auto p=(const Byte*)ctrl.data();
                if (len==18 && p[0]==18 && p[1]==1) stage++;
                if (len==100 && p[0]==9 && p[1]==2 && p[86]==profile) stage++;
                complete(128,len);
            }
            else if (ep==129 && len==192 && bank) queue=sub;
        }
    }
};
