// MPEG audio Layer II. Uses the allocation tables from kjmp2 and the
// existing Helix ARM9 synthesis routines. One private filter per movie.
#include "mp2.h"
#include "../helix/coder.h"
#include <stdlib.h>
#include <string.h>
#include "mp2_tables.inc"

struct mp2_state {
    SubbandInfo filter;
    uint8_t allocation[2][32], scfsi[2][32], sf[2][32][3];
    int subband[2][3][32];
};

mp2_state_t *mp2_open(void) { return calloc(1, sizeof(mp2_state_t)); }
void mp2_reset(mp2_state_t *s) { memset(s, 0, sizeof(*s)); }

unsigned mp2_packet(const uint8_t *h, unsigned *hz)
{
    unsigned v2=(h[1]&8) ? 0 : 1;
    unsigned br=h[2]>>4, rate=(h[2]>>2)&3;
    if (h[0]!=255 || (h[1]&0xf6)!=0xf4 || !br || br==15 || rate==3) return 0;
    *hz=sample_rates[4*v2+rate];
    return 144000u*bitrates[14*v2+br-1]/ *hz+((h[2]>>1)&1);
}

typedef struct {
    const uint8_t *p;
    unsigned pos, end;
    bool error;
} bits_t;

static unsigned bits(bits_t *b, unsigned n)
{
    if (b->pos+n>b->end) { b->error=true; return 0; }
    const uint8_t *p=b->p+b->pos/8;
    unsigned used=(b->pos&7)+n;
    b->pos+=n;
    unsigned word=p[0]<<16;
    if (used>8) word|=p[1]<<8;
    if (used>16) word|=p[2];
    return (word>>(24-used))&((1u<<n)-1);
}

static bool unpack(bits_t *b, unsigned number, int raw[3])
{
    const struct quantizer_spec *q=&quantizer_table[number-1];
    unsigned count=q->nlevels;
    unsigned code=q->grouping ? bits(b,q->cw_bits) : 0;
    for (int i=0;i<3;i++)
    {
        unsigned sample=q->grouping ? code%count : bits(b,q->cw_bits);
        if (q->grouping) code/=count;
        if (sample>=count) return false;
        raw[i]=(int)sample-(int)(count/2);
    }
    return !code && !b->error;
}

// The synthesis input is Q23. Dequantize in one step after reading the
// two scale factors separately, including in the joint-stereo bands.
static void apply_scale(int bands[3][32], int sb, unsigned number, int sf, const int raw[3])
{
    unsigned gain = sf==63 ? 0 : (unsigned)scf_base[sf%3]>>(sf/3);
    unsigned levels=quantizer_table[number-1].nlevels;
    uint32_t step=(uint32_t)(((uint64_t)gain<<7)/levels);
    for (int i=0;i<3;i++)
        bands[i][sb]=(int)(((int64_t)raw[i]*step+64)>>7);
}

bool mp2_decode(mp2_state_t *s, const uint8_t *p, unsigned bytes, int16_t *out)
{
    unsigned hz;
    if (!s || bytes<4 || bytes!=mp2_packet(p,&hz)) return false;
    int mode=p[3]>>6, channels=mode==3 ? 1 : 2;
    int table=2, limit=30;
    if (p[1]&8)
    {
        int cls=quant_lut_step1[channels-1][(p[2]>>4)-1];
        int desc=quant_lut_step2[cls][(p[2]>>2)&3];
        table=desc>>6;
        limit=desc&63;
    }
    int bound=mode==1 ? 4*(((p[3]>>4)&3)+1) : limit;
    if (bound>limit) bound=limit;
    bits_t b={p,(p[1]&1) ? 32u : 48u,bytes*8,false};
    for (int i=0;i<limit;i++)
    {
        unsigned a=quant_lut_step3[table][i];
        s->allocation[0][i]=quant_lut_step4[a&15][bits(&b,a>>4)];
        if (channels==2)
            s->allocation[1][i]=i<bound ? quant_lut_step4[a&15][bits(&b,a>>4)] : s->allocation[0][i];
    }
    for (int i=0;i<limit;i++)
        for (int ch=0;ch<channels;ch++)
            if (s->allocation[ch][i]) s->scfsi[ch][i]=bits(&b,2);
    for (int i=0;i<limit;i++)
        for (int ch=0;ch<channels;ch++)
            if (s->allocation[ch][i])
            {
                uint8_t *sf=s->sf[ch][i];
                unsigned select=s->scfsi[ch][i];
                sf[0]=bits(&b,6);
                sf[1]=select==0 || select==3 ? bits(&b,6) : sf[0];
                sf[2]=select<2 ? bits(&b,6) : sf[1];
            }
    if (b.error) return false;
    SubbandInfo *bank=&s->filter;
    for (int group=0;group<12;group++)
    {
        memset(s->subband,0,sizeof(s->subband));
        for (int i=0;i<limit;i++)
        {
            int raw[3]={0};
            for (int ch=0;ch<channels;ch++)
            {
                unsigned a=s->allocation[ch][i];
                if (!a) continue;
                if ((ch==0 || i<bound) && !unpack(&b,a,raw)) return false;
                apply_scale(s->subband[ch],i,a,s->sf[ch][i][group/4],raw);
            }
        }
        for (int i=0;i<3;i++,out+=64)
        {
            int odd=(group*3+i)&1;
            for (int ch=0;ch<channels;ch++)
                FDCT32(s->subband[ch][i],bank->vbuf+32*ch,bank->vindex,odd,6);
            int *base=bank->vbuf+bank->vindex+VBUF_LENGTH*odd;
            if (channels==2) PolyphaseStereo(out,base,polyCoef);
            else
            {
                PolyphaseMono(out,base,polyCoef);
                for (int k=31;k>=0;k--) out[k*2+1]=out[k*2]=out[k];
            }
            bank->vindex=(bank->vindex-odd)&7;
        }
    }
    return true;
}
