// Run the actual BlocksDS Teak executable including its startup, mailbox
// handshakes, DMA setup and fixed-point FFT. No DSi ROM, BIOS or NAND used.
#include <teakra/teakra.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <vector>
extern "C" {
#include "analyzer.h"
}
#include "fft_link.h"

static void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

static void load(Teakra::Teakra& t, const char* filename)
{
    std::ifstream stream(filename, std::ios::binary);
    std::vector<uint8_t> f((std::istreambuf_iterator<char>(stream)), {});
    auto u16 = [&](size_t p) { return uint16_t(f.at(p) | (f.at(p+1)<<8)); };
    require(u16(0)==0x4c54 && u16(2)==0x3046 && f.at(4)==0, "expected TLF0");
    for (unsigned i=0;i<f.at(5);i++)
    {
        unsigned p=8+12*i, address=u16(p), length=u16(p+2), type=f.at(p+4);
        size_t off=u16(p+8)|(unsigned(u16(p+10))<<16);
        require(!(length&1) && off+length<=f.size() && type<=1 &&
                address+length/2 <= (type ? FFT_RESULT : 0x8000), "invalid TLF section");
        for (unsigned k=0;k<length;k+=2)
        {
            if (!type) t.ProgramWrite(address+k/2,u16(off+k));
            else t.DataWrite(address+k/2,u16(off+k));
        }
    }
}

static constexpr uint32_t base=0x021ffc00;
static int16_t pcm[FFT_WINDOW*2];
static unsigned reads,max_ticks;
static int test(const char* path, bool all)
{
    Teakra::Teakra t(Teakra::UserConfig{});
    t.Reset();
    load(t,path);
    Teakra::AHBMCallback access{};
    access.read16 = [](uint32_t addr) {
        require(reads<FFT_WINDOW*2 && addr==base+2*reads,"unexpected DMA read");
        return uint16_t(pcm[reads++]);
    };
    t.SetAHBMCallback(access);
    auto wait = [&]() {
        unsigned ticks=0;
        while (!t.RecvDataIsReady(0))
        {
            t.Run(1024);
            ticks+=1024;
            if (ticks>=5000000)
            {
                std::fprintf(stderr,"mailbox timeout: %u reads, command empty %d/%d/%d\n",reads,
                    t.SendDataIsEmpty(0),t.SendDataIsEmpty(1),t.SendDataIsEmpty(2));
                throw std::runtime_error("Teak timeout");
            }
        }
        max_ticks=std::max(max_ticks,ticks);
        return t.RecvData(0);
    };
    require(wait()==FFT_BOOT,"no boot signature");
    auto request = [&](uint16_t seq, uint32_t addr) {
        reads=0;
        require(t.SendDataIsEmpty(0)&&t.SendDataIsEmpty(1)&&t.SendDataIsEmpty(2),"unread command");
        t.SendData(2,addr>>16);
        t.SendData(1,uint16_t(addr));
        t.SendData(0,seq);
        return wait();
    };
    for (auto addr:{0u,base+4u,0x02fffc00u,0x03000000u})
        require(request(1,addr)==FFT_ERROR && reads==0,"bad address accepted");
    unsigned cases=0;
    auto compare=[&]() {
        spectrum_t cpu{};
        analyze_pcm(&cpu,pcm);
        uint16_t sum=0;
        for (auto x:pcm) sum+=uint16_t(x);
        uint16_t seq=uint16_t(++cases);
        uint16_t reply=request(seq,base);
        if (reply!=seq || reads!=FFT_WINDOW*2) std::fprintf(stderr,"case %u: response %04x reads %u ticks %u\n",cases,reply,reads,max_ticks);
        require(reply==seq && reads==2*FFT_WINDOW,"DMA or sequence failed");
        auto word=[&](int i) { return t.DataRead(FFT_RESULT+i); };
        require(word(13)==FFT_RESULT_MAGIC && word(15)==seq, "mailbox layout");
        require(word(14)==sum, "input checksum");
        for (unsigned i=0;i<2*FFT_WINDOW;i++)
            require(t.DataRead(FFT_SNAPSHOT+i)==uint16_t(pcm[i]),"sample changed");
        for (unsigned b=0;b<FFT_BANDS;b++)
        {
            unsigned got=(word(b/2)>>(b%2*8))&255;
            if (got!=cpu.bars[b] || word(12)!=cpu.strongest_bin)
            {
                std::fprintf(stderr,"case %u band %u DSP %u ref %u peak %u/%u\n",
                    cases,b,got,cpu.bars[b],word(12),cpu.strongest_bin);
                throw std::runtime_error("FFT mismatch");
            }
        }
    };
    compare();
    for (unsigned i=0;i<FFT_WINDOW;i++) { pcm[2*i]=-32768; pcm[2*i+1]=32767; }
    compare();
    for (unsigned bin=1;bin<=512;bin+=all?1:69)
    {
        for (int sign:{1,-1})
        {
            for (unsigned i=0;i<FFT_WINDOW;i++)
            {
                int16_t x=int16_t(std::lrint(28000*std::cos(6.283185307179586*bin*i/FFT_WINDOW)));
                pcm[2*i]=x;
                pcm[2*i+1]=sign*x;
            }
            compare();
        }
    }
    std::mt19937 rng(1);
    for (int i=0;i<(all?64:4);i++)
    {
        for (auto& x:pcm) x=int16_t(rng())>>(i&15);
        compare();
    }
    std::printf("Teak FFT PASS: %u complete windows, 24 bands, peak bin, 2048 input words, max %u Teakra ticks/window\n",
                cases,max_ticks);
    return 0;
}

int main(int argc, char** argv)
{
    try {
        if (argc<2) return 2;
        return test(argv[1],argc>2);
    } catch (const std::exception& e) {
        std::fprintf(stderr,"FAIL: %s\n",e.what());
        return 1;
    }
}
