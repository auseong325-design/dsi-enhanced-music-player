#include "analyzer.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int16_t pcm[ANALYSIS_FRAMES*2], original[ANALYSIS_FRAMES*2];
static spectrum_t a,b;

static void tone(int bin, int inv, int amp)
{
    for(int i=0;i<ANALYSIS_FRAMES;i++)
    {
        int16_t x=lrint(amp*sin(2*M_PI*i*bin/ANALYSIS_FRAMES));
        pcm[2*i]=x;
        pcm[2*i+1]=inv*x;
    }
}
int main(void)
{
    analyze_pcm(&a,pcm);
    for (int i=0;i<ANALYSIS_BANDS;i++) assert(!a.bars[i]);
    for (int bin=1;bin<512;bin++)
    {
        tone(bin,1,16384);
        memcpy(original,pcm,sizeof(pcm));
        analyze_pcm(&a,pcm);
        assert(!memcmp(original,pcm,sizeof(pcm)) && a.strongest_bin==bin);
        assert(a.peak[0]>=53 && a.peak[0]<=54 && a.peak[0]==a.peak[1]);
        tone(bin,-1,16384);
        analyze_pcm(&b,pcm);
        assert(b.strongest_bin==bin);
        int max_a=0,max_b=0;
        for(int i=0;i<ANALYSIS_BANDS;i++)
        {
            if(a.bars[i]>max_a)max_a=a.bars[i];
            if(b.bars[i]>max_b)max_b=b.bars[i];
        }
        assert(abs(max_a-max_b)<=1 && max_a>=53 && max_a<=55);
    }
    tone(10,0,30000);
    analyze_pcm(&a,pcm);
    assert(a.peak[0]>55 && !a.peak[1]);
    for(int i=0;i<ANALYSIS_FRAMES*2;i++) pcm[i]=(i%3 ? INT16_MIN : INT16_MAX);
    analyze_pcm(&a,pcm);
    assert(a.peak[0]==60 && a.peak[1]==60);
    puts("Stereo FFT PASS: 511 bins, in phase / anti-phase, silence, single channel, s16 limits");
    return 0;
}
