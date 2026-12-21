#include "mirror.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int16_t left[USB_RING],right[USB_RING],packet[USB_FRAMES*2];

static void quality(int hz)
{
    const double omega = 2*acos(-1)*round(hz*USB_RING*704.0/33513982.0)/USB_RING;
    for (int i=0;i<USB_RING;i++)
    {
        left[i]=lrint(29000*cos(omega*i));
        right[i]=lrint(29000*sin(omega*i));
    }
    mirror_t s={.locked=true,.fade=128,.position=0xfff70011u};
    double err=0, power=0, peak=0;
    for (int k=0;k<1024;k++)
    {
        uint32_t pos=s.position;
        mirror_render(&s,left,right,(pos>>16)+USB_DELAY,packet);
        for (int i=0;i<USB_FRAMES;i++,pos+=USB_STEP)
        {
            double f=omega*pos/65536.0;
            for (int c=0;c<2;c++)
            {
                double ideal=29000*(c?sin(f):cos(f));
                double delta=packet[i*2+c]-ideal;
                err+=delta*delta;
                power+=ideal*ideal;
                if (fabs(delta)>peak) peak=fabs(delta);
            }
        }
        assert(s.position==pos);
    }
    double snr=10*log10(power/err);
    printf("USB tone %.2f Hz: %.2f dB vs ideal, max %.1f LSB\n",
           omega*33513982/(2*acos(-1)*704.0),snr,peak);
    assert(!s.resets && !s.clips);
    assert(snr>(hz<500?93:hz<2000?80:hz<15000?78:hz<19000?76:71) && peak<14);
}

static void drift(int ppm)
{
    for (int i=0;i<USB_RING;i++) { left[i]=32767; right[i]=-32768; }
    mirror_t s={0};
    double head=8000;
    int min=USB_DELAY,max=USB_DELAY;
    for (unsigned n=0;n<60000;n++)
    {
        int jitter=(int)(rand()%15)-7;
        if (n%521==200) jitter=46;
        uint16_t sample=(uint16_t)((int)head+jitter);
        mirror_render(&s,left,right,sample,packet);
        head+=33513982.0/704000*(1+ppm/1000000.0);
        int delay=(int16_t)((uint32_t)head-(s.position>>16));
        if (delay<min) min=delay;
        if (delay>max) max=delay;
        if (n>3) for (unsigned i=0;i<USB_FRAMES;i++)
            assert(packet[i*2]==32767 && packet[i*2+1]==-32768);
    }
    printf("USB drift %+d ppm: delay %d..%d frames, resets %lu\n",
           ppm,min,max,(unsigned long)s.resets);
    assert(min>=USB_DELAY-36 && max<=USB_DELAY+36 && !s.resets && !s.clips);
    mirror_render(&s,left,right,(uint32_t)head+300,packet);
    assert(s.resets==1 && !packet[0] && !packet[1]);
    mirror_render(&s,NULL,NULL,0,packet);
    assert(!s.locked);
    for (unsigned i=0;i<USB_FRAMES*2;i++) assert(!packet[i]);
}

int main(void)
{
    quality(100); quality(997); quality(8000); quality(14000); quality(18000); quality(20000);
    drift(-500); drift(0); drift(500);
    // Deliberate overshoot, saturate rather than wrap polarity.
    mirror_t s={.locked=true,.fade=128};
    for (int i=0;i<USB_RING;i++) left[i]=right[i]=(i&2)?32767:-32768;
    mirror_render(&s,left,right,USB_DELAY,packet);
    assert(s.clips>0);
    for (int i=0;i<USB_FRAMES;i++) assert(packet[2*i]==packet[2*i+1]);
    puts("USB FIR PASS: polarity, DC, wrap, drift and overload");
}
