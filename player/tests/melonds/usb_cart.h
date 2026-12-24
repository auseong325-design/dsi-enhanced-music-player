// A synthetic Slot-1 peripheral for the homebrew test only. The core and
// the .nds on disk stay unchanged. This models the E8..EB interface with the
// limits of the published DSpico firmware, not the physical RP2040, Windows
// drivers or a measured DS bus timing budget.
//
// The firmware runs a command inside the interrupt that received it and can
// hold one more. Later ones are lost, and a read it is too late for returns
// the floating bus. Some commands stop it for good, and from then on reads
// of the SD card "succeed" with all ones as well (see kill()).
//
// USB is started and ended from the running player. The card serves files
// before and after a session and fails the run on any storage command
// between the first USB command and the end of the session, which is the
// moment the controller interrupt goes off.
#pragma once
#include "NDSCart/CartHomebrew.h"
#include "NDSCart/melonDLDI.h"
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <fstream>
#include <stdexcept>
#include <vector>

// This class is the plain pair of devices: the PC takes the music, or plays
// through the console. The linked speaker has its own host, usb_link_cart.h.
class TestUsbCart : public melonDS::NDSCart::CartHomebrew
{
protected:
    using Base=melonDS::NDSCart::CartHomebrew;
    using Word=melonDS::u32;
    using Byte=melonDS::u8;
    // The non-HLE SPU test does not instantiate an AAC DSP. Assert that
    // its event slot is unoccupied before scheduling the 1 ms USB host.
    static constexpr auto Timer=melonDS::Event_DSi_DSPHLE;
    melonDS::NDS *system=nullptr;
    std::array<Word,128> data[2]{},ctrl{},notes[2]{};
    std::deque<Word> events;
    int command=0,sub=0,ep=0,bank=0,len=0,pos=0,queue=-1,profile=0;
    uint64_t reference=0;
    uint64_t worst=0;
    unsigned age=0,transfers=0,total=0,misses=0,reads=0,open=0,stage=0;
    unsigned sessions=0,attaches=0,commands=0,sectors=0,after=0,writes=0;
    bool enabled=false,irq=false,card=false,active=false,flaky=false;
    // Firmware state. Times are ARM7 cycles.
    uint64_t busy=0;
    unsigned inits=0,late=0,breakAt=0,garbage=0;
    std::vector<Byte> reply;
    bool queued=false,ready=false,stale=false,dead=false;
    std::ofstream out{"usb.s16",std::ios::binary},log{"usb-host.txt"};

    // Conditions that end in panic(), a failed hard_assert or a fault on the
    // RP2040. Nothing answers afterwards, the SD card included.
    void kill(const char *why)
    {
        if (!dead) log<<"cartridge stopped: "<<why<<" (command "<<commands<<")"<<std::endl;
        dead=true;
        enabled=irq=active=false;
        events.clear();
    }
    // Whether the firmware gets to see this command in time.
    bool receive(bool answers)
    {
        uint64_t now=system->ARM7Timestamp;
        if (now>=busy) { queued=false; return true; }
        if (!queued && !answers) { queued=true; return true; }
        if (late++<8) log<<"command "<<std::hex<<command<<" "<<sub<<std::dec<<" came "
                         <<(busy-now)/33.514<<" us too early"<<std::endl;
        return false;
    }
    void spend(double us)
    {
        uint64_t now=system->ARM7Timestamp;
        busy=(now>busy?now:busy)+uint64_t(us*33.514);
    }
    void event(Word v)
    {
        events.push_back(v);
        if (irq) system->SetIRQ(1,melonDS::IRQ_CartIREQMC);
    }
    void request(unsigned type,unsigned code,unsigned value,unsigned index,unsigned size)
    {
        reply.clear();
        event(0x40000000u|((type&128u)<<22)|(size<<16)|index);
        event(((type&127u)<<24)|(code<<16)|value);
    }
    void complete(unsigned endpoint,unsigned n)
    {
        event(0x30000000u|(n<<8)|endpoint);
    }
    virtual void tick()
    {
        system->ScheduleEvent(Timer,true,33514,0,0);
        if (!enabled || !irq) return;
        age++;
        if (breakAt && age==breakAt) { kill("test case"); return; }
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
    virtual void control()
    {
        spend(sub==1?1000:sub==8?8:sub==16 && ep&128?5+len*0.05:4);
        if (!ready && sub!=1 && sub!=14) { kill("USB register without a clock"); return; }
        switch (sub)
        {
            case 1:
                // Four handler slots, one of them taken by the reset line.
                if (++inits>3) { kill("no interrupt handler slot left"); return; }
                enabled=irq=stale=false;
                ready=true;
                events.clear();
                attach();
                break;
            case 2: complete(128,0); break;
            case 4: attach(); break;
            case 5: enabled=false; event(3); break;
            case 15: kill("interrupt handler removed inside an interrupt"); return;
            case 8: open=0; queue=-1; break;
            case 9: throw std::runtime_error("unexpected STALL");
            case 12: if (ep!=12) throw std::runtime_error("address"); break;
            case 13:
                if (ep!=profile || len!=192 || bank!=1) throw std::runtime_error("endpoint");
                open=1; break;
            case 14: events.clear(); break;
            case 16:
                if (bank>1) throw std::runtime_error("no such bank");
                if (ep==0 && len==0) complete(0,0);
                else if (ep && (!open || queue>=0))
                {
                    kill(open?"endpoint armed twice":"transfer on a closed endpoint");
                    return;
                }
                else if (ep==profile && len==192)
                {
                    queue=bank;
                    uint64_t delta=system->ARM7Timestamp-reference;
                    if (delta>worst) worst=delta;
                }
                else throw std::runtime_error("unexpected transfer");
                break;
            case 17:
                if (stale) { kill("completion for a closed endpoint"); return; }
                irq=true;
                sessions++;
                transfers=0;
                break;
            case 18:
                // A packet still under way finishes unnoticed.
                stale=enabled && open && queue>=0;
                irq=active=false;
                return;
            default: throw std::runtime_error("unknown E8 operation");
        }
        if (sub!=14) active=true;
    }
public:
    explicit TestUsbCart(const melonDS::NDSCart::CartCommon& rom,bool sink,bool flakyHost)
        : Base(rom.GetROM(),rom.GetROMLength(),rom.ID(),rom.GetROMParams(),nullptr),profile(sink?1:129),
          flaky(flakyHost) {}

    // Three earlier starts since the cartridge got power: one more stops it.
    void spent()
    {
        inits=3;
        notes[1][0]=0x4e55504d;
        notes[1][1]=~3u;
        notes[1][2]=3;
    }
    void breakAfter(unsigned ms) { breakAt=ms; }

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
    virtual void finish()
    {
        system->CancelEvent(Timer);
        system->UnregisterEventFuncs(Timer);
        log<<"ep="<<profile<<" age="<<age<<" transfers="<<transfers<<" total="<<total<<" misses="<<misses
           <<" max="<<worst<<" reads="<<reads<<" sectors="<<sectors<<" after="<<after<<" writes="<<writes
           <<" descriptors="<<stage<<" sessions="<<sessions<<" attaches="<<attaches
           <<" commands="<<commands<<" active="<<active<<" inits="<<inits<<" late="<<late
           <<" dead="<<dead<<" garbage="<<garbage<<std::endl;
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
        command=0;
        if (dead && (c[0]==0xb8 || c[0]>=0xc0))
        {
            // DLDI takes the floating bus for sector data.
            if (c[0]==0xc0 || c[0]==0xc1) garbage++;
            else commands++;
            command=0xff;
            return;
        }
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
        if (c[0]!=0xb8 && (c[0]<0xe8 || c[0]>0xeb)) return Base::ROMCommandStart(slot,c);
        commands++;
        command=c[0]; sub=c[1]; ep=c[2]; bank=c[3]; pos=0;
        if (!receive(command!=0xe8)) { command=0xff; return; }
        if (command==0xb8)
        {
            spend(3);
            command=0;
            return Base::ROMCommandStart(slot,c);
        }
        len=(c[4]<<24)|(c[5]<<16)|(c[6]<<8)|c[7];
        // The low byte of an OPEN is the transfer type, elsewhere a bank.
        if ((bank>1 && !(command==0xe8 && sub==13)) || (command==0xe9 && sub>1) || len<0 || len>512)
            throw std::runtime_error("invalid cartridge command");
        if (command==0xe8) control();
        else spend(command==0xe9 && !len?5:3);
    }
    Word ROMCommandReceive() override
    {
        if (command==0xff) return 0xffffffffu;
        if (command==0xeb)
        {
            if (events.empty()) return 0x80000000u;
            Word v=events.front();
            events.pop_front();
            return events.empty()?v|0x80000000u:v;
        }
        if (command==0xea)
        {
            if ((ep!=1 && ep!=15) || pos>=128) throw std::runtime_error("read outside USB block");
            if (ep==15) return notes[bank][pos++];
            if (pos==0) reads++;
            return data[bank][pos++];
        }
        return Base::ROMCommandReceive();
    }
    void ROMCommandTransmit(Word value) override
    {
        if (command==0xff) return;
        if (command!=0xe9) return Base::ROMCommandTransmit(value);
        if (pos>=128) throw std::runtime_error("write outside USB block");
        (ep==128?ctrl:ep==15?notes[sub]:data[sub])[pos++]=value;
    }
    void ROMCommandFinish() override
    {
        if (command==0xff) return;
        if (!command) return Base::ROMCommandFinish();
        if (command==0xe9)
        {
            if (len && pos!=128) throw std::runtime_error("incomplete block");
            if (len) spend(bank?5+len*0.05:2);
            if (bank && !ready) { kill("transfer without a clock"); return; }
            if (ep==128)
            {
                // Endpoint 0 has no control register: the second half of a
                // longer transfer lands in a buffer the controller ignores,
                // and the completion speaks of the first packet only.
                int n=len<64?len:64;
                if (len>64) log<<"endpoint 0 transfer of "<<len<<" bytes cut to 64"<<std::endl;
                auto first=(const Byte*)ctrl.data();
                reply.insert(reply.end(),first,first+n);
                auto &p=reply;
                if (p.size()==18 && p[0]==18 && p[1]==1) stage++;
                if (p.size()==100 && p[0]==9 && p[1]==2 && p[86]==profile) stage++;
                complete(128,n);
            }
            else if (ep==129 && len==192 && bank)
            {
                if (!open || queue>=0) kill(open?"endpoint armed twice":"transfer on a closed endpoint");
                else queue=sub;
            }
        }
    }
};
