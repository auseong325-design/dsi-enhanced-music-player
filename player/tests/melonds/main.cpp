#include "Args.h"
#include "DSi.h"
#include "NDSCart.h"
#ifdef TEST_PICO
#include "usb_cart.h"
#include "usb_link_cart.h"
#endif
#include <cstdio>
#include <cstdlib>
#include <string>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

#ifdef TEST_WIFI_ADDRESS
#include "wifi_bridge.h"
#endif

using namespace melonDS;
namespace fs = std::filesystem;

static std::vector<u8> read(const fs::path& name)
{
    std::ifstream f(name,std::ios::binary);
    if (!f) throw std::runtime_error("missing input file");
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}

int main(int argc,char** argv)
{
#ifdef TEST_WIFI_ADDRESS
    WifiBridge bridge;
#endif
    if (argc!=2) return 2;
    std::string mode=argv[1];
    bool use_slot=mode=="slot";
#ifdef TEST_PICO
    // broken: the cartridge stops in the middle of a session.
    // spent: it was started three times since it got power.
    // link: a host for the linked speaker, with its remote and volume.
    // desk: the same for a player that started from the internal SD card.
    bool desk=mode=="desk",link=mode=="link" || desk;
    bool speaker=mode=="speaker" || mode=="broken" || mode=="spent" || link;
    bool cache=mode=="cache";
    bool usb=speaker || cache || mode=="monitor";
    if (!usb && !use_slot && mode!="sd") return 2;
#else
    constexpr bool speaker=false,cache=false,desk=false;
    bool bare=mode=="bare";     // no card at all
    if (!use_slot && !bare && mode!="sd") return 2;
#endif
    auto rom=read("dsi_music.nds");
    // Use the core's built-in NTR and TWL FreeBIOS and generated firmware.
    // No firmware files, NAND, CPU memory writes or ROM changes by the test.
    DSiArgs cfg;
    cfg.JIT=std::nullopt;
    *cfg.ARM7iBIOS=FreeBIOSGetTwlArm7();
    *cfg.ARM9iBIOS=FreeBIOSGetTwlArm9();
    cfg.Firmware=Firmware(1);
    NDSCart::NDSCartArgs args;
    if (use_slot) args.SDCard=FATStorageArgs{"slot.img",256u<<20,false,"sd"};
#ifndef TEST_PICO
    else if (bare) ;
#endif
    else if (desk || (!speaker && !cache)) cfg.DSiSDCard.emplace("card.img",256u<<20,false,"sd");
    auto cart=NDSCart::ParseROM(rom.data(),rom.size(),nullptr,std::move(args));
    if (!cart || !(cart->GetHeader().UnitCode&2) ||
        cart->Type()!=NDSCart::Homebrew) return 3;
    auto console=std::make_unique<DSi>(std::move(cfg),nullptr);
    console->Reset();
#ifdef TEST_PICO
    TestUsbCart *pico=nullptr;
    if (usb)
    {
        // The cartridge the player was started from serves files outside a
        // session. The monitor run plays from the internal SD instead, and
        // its USB host abandons the first enumeration.
        auto test=link?std::make_unique<TestLinkCart>(*cart):
                       std::make_unique<TestUsbCart>(*cart,speaker,mode=="monitor");
        if ((cache || speaker) && !desk) test->attachSongCard();
        if (mode=="spent") test->spent();
        if (mode=="broken") test->breakAfter(2000);
        pico=test.get();
        cart=std::move(test);
    }
#endif
    console->SetNDSCart(std::move(cart));
    console->NDS::SetupDirectBoot("dsi_music.nds");
    console->Start();
#ifdef TEST_PICO
    if (pico) pico->host(*console);
#endif
    // Without this file it is the first of January 2000, as with an empty battery.
    if (int y,m,d,h; std::ifstream("clock.txt")>>y>>m>>d>>h) console->RTC.SetDateTime(y,m,d,h,0,0);
    std::ofstream pcm("out.s16",std::ios::binary);
    std::ofstream timing("frames.txt");
    std::ifstream sequence("sequence.txt");
    // The volume buttons (bits 12 and 13 of the pad) belong to the power
    // chip, which moves the level of the amplifier by itself.
    auto power=console->I2C.GetBPTWL();
    if (int level; std::ifstream("amplifier.txt")>>level) power->SetVolumeLevel(level);
    std::ofstream amplifier("levels.txt");
    // Frames after which a test wants to look at the main memory.
    std::vector<int> dumps;
    for (std::ifstream list("memory.txt"); int(list.peek())!=EOF;)
    {
        int at;
        if (!(list>>at)) break;
        dumps.push_back(at);
    }
    // The picture at the start is the business of test_opening.py. For every
    // other test B ends it, and the frames count from where the player comes
    // up in as many of them as it did without a picture.
    const int lead=std::getenv("OPENING")?0:19;
    for (int i=0;i<lead;i++)
    {
        console->SetKeyMask(0xFFFu ^ (i>=12 && i<16 ? 2 : 0));
        console->RunFrame();
        s16 out[4096];
        console->SPU.ReadOutput(out,2048);
    }
    int pad, lid, x, y, capture, before=0;
    int frames=0, total=0;
    bool closed=false, touched=false;
    while (sequence >> pad >> lid >> x >> y >> capture)
    {
        if (!console->IsRunning() || frames>=72000 || (pad & ~0x3fff) || x>=256 || y>=192)
            return 4;
#ifdef TEST_WIFI_ADDRESS
        if (bridge.tick(*console,pad,frames,capture))
        {
            sequence.setstate(std::ios::eofbit);
            break;
        }
#endif
        console->SetKeyMask(0xFFFu ^ (pad&0xfff));
        for (int key=0;key<2;key++)
        {
            u32 button=key?DSi_BPTWL::volumeKey_Down:DSi_BPTWL::volumeKey_Up;
            bool held=pad>>(12+key)&1;
            if (held && !(before>>(12+key)&1)) power->SetVolumeSwitchHeld(button);
            if (!held && before>>(12+key)&1) power->SetVolumeSwitchReleased(button);
        }
        before=pad;
        power->ProcessVolumeSwitchInput((lead+frames)/59.8261);
        if (lid!=closed)
        {
            closed=lid!=0;
            console->SetLidClosed(closed);
        }
        if (x>=0) console->TouchScreen(x,y);
        else if (touched) console->ReleaseScreen();
        touched=x>=0;
        console->RunFrame();
        s16 out[4096];
        int n=console->SPU.ReadOutput(out,2048);
        if (n<=0 || n>2048) return 6;
        pcm.write((char*)out,4*n);
        total+=n;
        timing << total << "\n";
        amplifier << int(power->GetVolumeLevel()) << "\n";
        if (capture)
        {
            void *screens[2];
            if (!console->GPU.GetFramebuffers(&screens[0],&screens[1])) return 5;
            std::ofstream pixels("shot-"+std::to_string(frames)+".raw",std::ios::binary);
            for (auto screen:screens) pixels.write((char*)screen,256*192*4);
            pixels.close();
            if (!pixels) return 7;
        }
        if (std::find(dumps.begin(),dumps.end(),frames)!=dumps.end())
            std::ofstream("memory-"+std::to_string(frames)+".bin",std::ios::binary).write((char*)console->MainRAM,16<<20);
        frames++;
    }
#ifdef TEST_PICO
    if (pico) pico->finish();
#endif
    console->Stop(Platform::StopReason::External);
    std::fprintf(stderr,"frames=%d samples=%d\n",frames,total);
    pcm.close();
    timing.close();
    return sequence.eof() && frames>0 && pcm && timing ? 0 : 8;
}
