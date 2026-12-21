// Teak analysis firmware. It only reads a private copy of 1024 stereo
// samples. The SPU and its clock run independently of this program.
#include "dsp_hw.h"
#include "fft_link.h"

#define N FFT_WINDOW
#define BUF(i) (*(volatile int16_t *)(FFT_SNAPSHOT + (uint16_t)(i)))
#define OUT(i) (*(volatile uint16_t *)(FFT_RESULT + (uint16_t)(i)))
static const int16_t sine[257] = {
#include "quarter_sine.inc"
};
static const uint16_t edge[FFT_BANDS+1] = {
    1,2,3,4,5,6,8,10,13,16,20,25,32,40,50,63,80,101,127,160,202,255,322,406,513
};
static int16_t z[2*N];
extern void butterfly(int16_t *a, int16_t *b, const volatile int16_t *twiddle, uint16_t count);

static int16_t wave(uint16_t n)
{
    uint16_t i = n & 255;
    int16_t a = sine[(n & 256) ? 256 - i : i];
    return (n & 512) ? -a : a;
}

extern int32_t product(int16_t a, int16_t b);

static uint16_t transform(void)
{
    uint16_t rev=0, checksum=0;
    for (uint16_t i=0;i<N;i++)
    {
        int16_t left=BUF(i*2), right=BUF(i*2+1);
        checksum += (uint16_t)left + (uint16_t)right;
        int16_t hann=(int16_t)((32767-wave(i+256))>>1);
        z[2*rev]=(int16_t)(product(left,hann)>>16);
        z[2*rev+1]=(int16_t)(product(right,hann)>>16);
        uint16_t bit=N/2;
        while (rev & bit) { rev ^= bit; bit >>= 1; }
        rev |= bit;
    }
    uint16_t stride=N/2;
    for (uint16_t half=1;half<N;half*=2)
    {
        uint16_t phase=0;
        for (uint16_t k=0;k<half;k++)
        {
            // Reuse two mailbox words, unpublished until the sequence reply.
            OUT(0)=wave(phase+256);
            OUT(1)=wave(phase);
            phase+=stride;
            butterfly(&z[2*k],&z[2*(k+half)],(const volatile int16_t *)FFT_RESULT,stride);
        }
        stride >>= 1;
    }
    return checksum;
}

static uint32_t norm(uint16_t i)
{
    int16_t x=z[2*i], y=z[2*i+1];
    return (uint32_t)product(x,x)+(uint32_t)product(y,y);
}

static uint16_t level(uint32_t p)
{
    if (!p) return 0;
    int16_t db=60+(31-26)*3;
    while (!(p & 0x80000000u))
    {
        p<<=1;
        db-=3;
        if (db < -2) return 0;
    }
    uint16_t step=(uint16_t)(p>>29)-4;
    db+=(step+1)>>1;  // step 0,1,2,3 -> 0,1,1,2
    return db < 0 ? 0 : db > 60 ? 60 : (uint16_t)db;
}

static void analyze(uint16_t seq)
{
    uint16_t checksum=transform(), strongest=0, lo=0;
    uint32_t best=0;
    for (uint16_t b=0;b<FFT_BANDS;b++)
    {
        uint32_t top=0;
        for (uint16_t i=edge[b];i<edge[b+1];i++)
        {
            uint32_t power=norm(i)+norm(N-i);
            if (power>top) top=power;
            if (power>best) { best=power; strongest=i; }
        }
        if (b&1) OUT(b>>1) = lo | (level(top)<<8);
        else lo=level(top);
    }
    OUT(12)=strongest;
    OUT(13)=FFT_RESULT_MAGIC;
    OUT(14)=checksum;
    OUT(15)=seq;
}

static int fetch(uint32_t source)
{
    if (source < 0x02000000u || source > 0x02FFF000u || (source & 1023)) return 0;
    for (uint16_t i=0; i<4; i++)
    {
        if (HW_DMA_START(source, FFT_SNAPSHOT+i*512, 512)) return 0;
        uint16_t spins=60000;
        while (HW_DMA_BUSY()) if (--spins==0) return 0;
        HW_DMA_DONE();
        source+=1024;
    }
    return 1;
}

int main(void)
{
    teakInit();
    apbpSendData(0, FFT_BOOT);
    for (;;)
    {
        const uint16_t mask=APBP_STAT_CMD0_NEW|APBP_STAT_CMD1_NEW|APBP_STAT_CMD2_NEW;
        if ((REG_APBP_STAT & mask)!=mask) continue;
        uint32_t source=(uint32_t)apbpReceiveData(2)<<16;
        source|=apbpReceiveData(1);
        uint16_t seq=apbpReceiveData(0);
        if (!seq || seq==FFT_ERROR || !fetch(source))
        {
            apbpSendData(0, FFT_ERROR);
            continue;
        }
        analyze(seq);
        apbpSendData(0, seq);
    }
}
