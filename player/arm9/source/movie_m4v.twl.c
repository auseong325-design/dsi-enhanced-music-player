// MPEG-4 Part 2 (ISO/IEC 14496-2) and H.263 baseline decoder.
// I, P, B and S (global motion) pictures, both quantisers, quarter samples,
// interlaced macroblocks, video packets, partitioned data with reversible
// codes, and packed B pictures. Not here: shapes, static sprites, scalable
// layers, and the optional modes of H.263.
#include "movie_m4v_int.h"
#include <stdlib.h>
#include <string.h>

#define RARE static APART

// One macroblock of a partitioned packet. coded: DC has its own code
typedef struct part { uint8_t type, cbp, qp, ac, dirs, coded; int16_t dc[6]; } part_t;

const uint8_t m4v_zigzag[64]={
    0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
};
const uint8_t m4v_across[64]={
    0,1,2,3,8,9,16,17,10,11,4,5,6,7,15,14,13,12,19,18,24,25,32,33,26,27,20,21,22,23,28,29,
    30,31,34,35,40,41,48,49,42,43,36,37,38,39,44,45,46,47,50,51,56,57,58,59,52,53,54,55,60,61,62,63
};
const uint8_t m4v_down[64]={
    0,8,16,24,1,9,2,10,17,25,32,40,48,56,57,49,41,33,26,18,3,11,4,12,19,27,34,42,50,58,35,43,
    51,59,20,28,5,13,6,14,21,29,36,44,52,60,37,45,53,61,22,30,7,15,23,31,38,46,54,62,39,47,55,63
};
#define R(n) (0xffffffffu/(n)+1)
#define R4(n) R(n),R((n)+1),R((n)+2),R((n)+3)
const uint32_t m4v_inverse[64]={
    0,0xffffffffu,R(2),R(3),R4(4),R4(8),R4(12),R4(16),R4(20),R4(24),R4(28),R4(32),R4(36),R4(40),R4(44),
    R4(48),R4(52),R4(56),R4(60)
};

// Codes are kept to the left of 16 bits, a one marks their end. The run and
// level of a code follow from its place: runs in order, for each run its
// levels. The numbers are the largest levels, first for codes inside a block,
// then for the last code of a block. The final code is the escape.
static const uint8_t inter_levels[]={
    27,12,6,4,3,3,3,3,2,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    41,3,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
};
static const uint16_t inter_codes[]={
    0xa000,0xf800,0x5600,0x2f00,0x1f80,0x12c0,0x1240,0x0860,0x0820,0x00f0,0x00d0,0x0410,
    0xd000,0x5200,0x1e80,0x03e0,0x0430,0x0508,0xe800,0x1d80,0x03a0,0x0518,0x6c00,0x11c0,
    0x0360,0x6400,0x1140,0x0528,0x5c00,0x0320,0x0538,0x4e00,0x02e0,0x0548,0x4a00,0x02a0,
    0x4600,0x0260,0x4200,0x0220,0x2d00,0x0558,0x2b00,0x2900,0x1c80,0x1b80,0x10c0,0x1040,
    0x0fc0,0x0f40,0x0ec0,0x0e40,0x0dc0,0x0d40,0x0450,0x0470,0x0568,0x0578,0x7800,0x0cc0,
    0x00b0,0x3e00,0x0090,0x3a00,0x3600,0x3200,0x2700,0x2500,0x2300,0x2100,0x1a80,0x1980,
    0x1880,0x1780,0x1680,0x1580,0x1480,0x1380,0x0c40,0x0bc0,0x0b40,0x0ac0,0x0a40,0x09c0,
    0x0940,0x08c0,0x01e0,0x01a0,0x0160,0x0120,0x0490,0x04b0,0x04d0,0x04f0,0x0588,0x0598,
    0x05a8,0x05b8,0x05c8,0x05d8,0x05e8,0x05f8,0x0700,
};
static const uint8_t intra_levels[]={
    15,27,10,5,4,3,3,3,3,2,2,1,1,1,1,1,
    21,8,3,2,2,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
};
static const uint16_t intra_codes[]={
    0xa000,0xd000,0xf800,0x6c00,0x6400,0x5600,0x4e00,0x4a00,0x2f00,0x1f80,0x1e80,0x1d80,
    0x12c0,0x1240,0x11c0,0x10c0,0x0860,0x0820,0x03e0,0x03a0,0x00f0,0x00d0,0x0410,0x0430,
    0x0508,0x0518,0x0528,0xe800,0x5200,0x2d00,0x1c80,0x1040,0x0fc0,0x0360,0x0450,0x0538,
    0x0558,0x5c00,0x2b00,0x0f40,0x0320,0x0568,0x4600,0x1b80,0x0ec0,0x02e0,0x4200,0x1140,
    0x02a0,0x3600,0x0e40,0x0220,0x2500,0x0dc0,0x0548,0x2900,0x0d40,0x0578,0x1980,0x0260,
    0x1880,0x0470,0x1780,0x0cc0,0x0c40,0x01e0,0x0588,0x7800,0x3200,0x1680,0x0bc0,0x01a0,
    0x00b0,0x0090,0x0598,0x3e00,0x0b40,0x0160,0x3a00,0x0120,0x2300,0x0490,0x2100,0x04b0,
    0x2700,0x05a8,0x1580,0x05b8,0x1480,0x1380,0x1a80,0x0ac0,0x0a40,0x09c0,0x0940,0x08c0,
    0x04d0,0x04f0,0x05c8,0x05d8,0x05e8,0x05f8,0x0700,
};
static const uint8_t inter_back_levels[]={
    39,19,10,7,7,5,4,4,4,3,3,2,2,2,2,2,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    45,5,5,3,2,2,2,2,2,2,2,2,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
};
static const uint16_t inter_back_codes[]={
    0xd000,0x1800,0x2400,0x3900,0x3c80,0x3d80,0x3e40,0x3f20,0x3f60,0x3f90,0x3fb0,0x3fc8,
    0x3fe4,0x3fec,0x5fe4,0x5fec,0x3ff2,0x3ff6,0x3ff9,0xf000,0x3200,0x5c80,0x3ec0,0x5f20,
    0x5f90,0x3fd8,0x6fe4,0x5ff2,0x5ff6,0xa800,0x3b00,0x5e40,0x5fb0,0x5fc8,0x6ff2,0x6ff6,
    0x2c00,0x5d80,0x5f60,0x5fd8,0x6fec,0x77f2,0x3ffb,0x4400,0x6c80,0x6f90,0x77e4,0x5ff9,
    0x4c00,0x5ec0,0x6fb0,0x77ec,0x3600,0x6f20,0x6fc8,0x77f6,0x5200,0x6f60,0x6fd8,0x5ffb,
    0x5600,0x7720,0x7be4,0x5900,0x7760,0x7bf2,0x5b00,0x7790,0x6900,0x77c8,0x6d80,0x7bec,
    0x7480,0x7bf6,0x7580,0x7df2,0x6e40,0x7df6,0x6ec0,0x7ef2,0x7640,0x6ff9,0x7b20,0x7b60,
    0x7d20,0x77b0,0x7b90,0x7bb0,0x7d90,0x7db0,0x7e90,0x77d8,0x7bc8,0x7bd8,0x7de4,0x7dec,
    0x7ee4,0x7eec,0x7ef6,0x7f72,0x7f76,0x6ffb,0x77f9,0xb800,0x7880,0x7eb0,0x7f64,0x7fb2,
    0x9400,0x76c0,0x7dc8,0x7fb6,0x77fb,0x9c00,0x7f10,0x7bf9,0x6200,0x7dd8,0x6600,0x7ec8,
    0x8a00,0x7f6c,0x8e00,0x7fa4,0x6b00,0x7fac,0x7100,0x7fc4,0x7300,0x7fcc,0x8500,0x7fd2,
    0x8700,0x7fd6,0x7980,0x7fe2,0x8280,0x7bfb,0x8380,0x7a40,0x7ac0,0x7c40,0x7cc0,0x8140,
    0x81c0,0x7d60,0x7e20,0x7e60,0x80a0,0x80e0,0x7f30,0x8050,0x8070,0x7ed8,0x7f48,0x7f58,
    0x7f88,0x7f98,0x8028,0x8038,0x8014,0x801c,0x7fe6,0x800a,0x800e,0x7df9,0x7dfb,0x7ef9,
    0x7efb,0x0800,
};
static const uint8_t intra_back_levels[]={
    20,27,13,11,9,6,6,5,5,4,4,2,2,2,1,1,1,1,1,1,1,
    45,5,5,3,2,2,2,2,2,2,2,2,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
};
static const uint16_t intra_back_codes[]={
    0xd000,0xf000,0xa800,0x4c00,0x5200,0x5600,0x6900,0x7480,0x7580,0x6ec0,0x7640,0x7b20,
    0x7b60,0x7d20,0x7d90,0x7db0,0x7e90,0x77d8,0x7bc8,0x7dec,0x7ee4,0x7bd8,0x7eec,0x7ef6,
    0x7f72,0x7f76,0x3ff9,0x1800,0x4400,0x5b00,0x6c80,0x6d80,0x6e40,0x7760,0x7b90,0x7bb0,
    0x77c8,0x7de4,0x7df6,0x7ef2,0x2400,0x5900,0x5e40,0x7720,0x7790,0x77b0,0x77ec,0x7be4,
    0x7bec,0x7bf6,0x7df2,0x2c00,0x5c80,0x5ec0,0x6fb0,0x6fc8,0x77e4,0x77f6,0x7bf2,0x3ffb,
    0x3200,0x5d80,0x6f60,0x3fd8,0x6fd8,0x6ff6,0x3600,0x3ec0,0x5f90,0x5fc8,0x6ff2,0x77f2,
    0x3900,0x5f20,0x5fb0,0x5fd8,0x5ff9,0x3b00,0x5f60,0x6f90,0x6fec,0x5ffb,0x3c80,0x6f20,
    0x5fec,0x5ff6,0x3d80,0x3fb0,0x6fe4,0x6ff9,0x3e40,0x3fc8,0x3f20,0x5fe4,0x3f60,0x6ffb,
    0x3f90,0x3fe4,0x3fec,0x3ff2,0x3ff6,0x5ff2,0x77f9,0xb800,0x7880,0x7eb0,0x7f64,0x7fb2,
    0x9400,0x76c0,0x7dc8,0x7fb6,0x77fb,0x9c00,0x7f10,0x7bf9,0x6200,0x7dd8,0x6600,0x7ec8,
    0x8a00,0x7f6c,0x8e00,0x7fa4,0x6b00,0x7fac,0x7100,0x7fc4,0x7300,0x7fcc,0x8500,0x7fd2,
    0x8700,0x7fd6,0x7980,0x7fe2,0x8280,0x7bfb,0x8380,0x7a40,0x7ac0,0x7c40,0x7cc0,0x8140,
    0x81c0,0x7d60,0x7e20,0x7e60,0x80a0,0x80e0,0x7f30,0x8050,0x8070,0x7ed8,0x7f48,0x7f58,
    0x7f88,0x7f98,0x8028,0x8038,0x8014,0x801c,0x7fe6,0x800a,0x800e,0x7df9,0x7dfb,0x7ef9,
    0x7efb,0x0800,
};
// Coded chroma blocks (2 bits) for: inter, intra, both with a new quantiser,
// four vectors, stuffing, four vectors with a new quantiser
static const uint16_t mcbpc_p_codes[]={
    0xc000,0x3800,0x2800,0x1600,0x1c00,0x0480,0x0380,0x0700,0x7000,0x0f00,0x0d00,0x02c0,
    0x1200,0x0240,0x01c0,0x0140,0x5000,0x0b00,0x0900,0x0580,0x00c0,0x0000,0x0000,0x0000,
    0x0050,0x0064,0x0074,0x007c
};
static const uint16_t mcbpc_i_codes[]={
    0xc000,0x3000,0x5000,0x7000,0x1800,0x0600,0x0a00,0x0e00,0x00c0
};
static const uint16_t cbpy_codes[]={
    0x3800,0x2c00,0x2400,0x9800,0x1c00,0x7800,0x0a00,0xb800,0x1400,0x0e00,0x5800,0xa800,
    0x4800,0x8800,0x6800,0xe000
};
static const uint16_t mvd_codes[]={
    0xc000,0x6000,0x3000,0x1800,0x0e00,0x0b00,0x0900,0x0700,0x05c0,0x0540,0x04c0,0x0460,
    0x0420,0x03e0,0x03a0,0x0360,0x0320,0x02e0,0x02a0,0x0260,0x0220,0x01e0,0x01a0,0x0160,
    0x0120,0x00f0,0x00d0,0x00b0,0x0090,0x0070,0x0050,0x0038,0x0028
};

void bits_open(bits_t *b, const uint8_t *data, const uint8_t *start, const uint8_t *end)
{
    b->start=start;
    b->end=end;
    b->p=data+2;
    b->hold=(uint32_t)(data[0]<<8|data[1])<<16;
    b->need=0;
}

static unsigned code_length(uint16_t code) { return 15-__builtin_ctz(code); }

// Every index that starts with the code gets the entry.
RARE void put_code(uint16_t *table, unsigned size, unsigned bits, uint16_t code, uint16_t entry)
{
    unsigned n=code_length(code);
    if (n>bits) return;
    unsigned at=(code&(code-1))>>(16-bits), count=1u<<(bits-n);
    if (at+count<=size) while (count--) table[at++]=entry;
}

RARE void make_codes(uint16_t *small, unsigned small_bits, uint16_t *large, unsigned large_size,
                       unsigned large_bits, const uint16_t *codes, const uint8_t *levels,
                       uint8_t (*top)[64], uint8_t (*far)[64])
{
    for (unsigned last=0;last<2;last++)
    {
        unsigned runs=*levels++;
        for (unsigned run=0;run<runs;run++)
        {
            unsigned most=*levels++;
            for (unsigned level=1;level<=most;level++)
            {
                unsigned entry=last<<11|run<<5|level, code=*codes++;
                entry|=code_length(code)<<12;
                if (small) put_code(small,1u<<small_bits,small_bits,code,entry);
                put_code(large,large_size,large_bits,code,entry);
                if (far) far[last][level]=run;
            }
            if (top) top[last][run]=most;
        }
    }
    unsigned escape=code_length(*codes)<<12;
    if (small) put_code(small,1u<<small_bits,small_bits,*codes,escape);
    put_code(large,large_size,large_bits,*codes,escape);
}

APART void m4v_make_table(coef_table_t *t, const uint16_t *codes, const uint8_t *levels)
{
    make_codes(t->small,7,t->large,512,12,codes,levels,t->level,t->run);
}

RARE void make_tables(m4v_t *v)
{
    m4v_make_table(&v->coef[0],inter_codes,inter_levels);
    m4v_make_table(&v->coef[1],intra_codes,intra_levels);
    for (unsigned i=1;i<9;i++)
        put_code(v->mcbpc_i,256,9,mcbpc_i_codes[i],code_length(mcbpc_i_codes[i])<<8|i);
    for (unsigned i=1;i<21;i++)
        put_code(v->mcbpc_p,256,9,mcbpc_p_codes[i],code_length(mcbpc_p_codes[i])<<8|i);
    for (unsigned i=0;i<16;i++)
        put_code(v->cbpy,64,6,cbpy_codes[i],code_length(cbpy_codes[i])<<8|i);
    for (unsigned i=1;i<33;i++)
    {
        unsigned entry=code_length(mvd_codes[i])<<8|i;
        put_code(v->mvd,128,7,mvd_codes[i],entry);
        put_code(v->mvd_long,96,12,mvd_codes[i],entry);
    }
}

// Pictures. Rows are an odd number of cache lines apart, or the lines of a
// block would drive each other out of the small data cache.

APART bool m4v_allocate(m4v_t *v, unsigned w, unsigned h)
{
    if (!w || !h || w>1024 || h>1024 || (w+15)/16*((h+15)/16)>1200) return false;
    if (((w+15)&~15u)<v->want_w || ((h+15)&~15u)<v->want_h) return false; // the caller shows that much
    if (v->ready) return v->w==w && v->h==h;
    v->w=w;
    v->h=h;
    v->mbw=(w+15)/16;
    v->mbh=(h+15)/16;
    v->mbs=v->mbw*v->mbh;
    v->mb_bits=v->mbs>1 ? 32-__builtin_clz(v->mbs-1) : 1;
    v->stride=((v->mbw+1)/2|1)*32;
    v->rows=v->mbh*16;
    unsigned size=v->stride*v->rows*3/2+64;
    for (unsigned i=0;i<2;i++)
    {
        if (!(v->memory[i]=malloc(size))) return false;
        v->pic[i]=v->memory[i]+(-(uintptr_t)v->memory[i]&31);
        memset(v->memory[i],128,size);
    }
    v->mbtype=calloc(v->mbs,1);
    v->mvs=calloc(v->mbs,sizeof(*v->mvs));
    v->above=calloc(v->mbw,sizeof(*v->above));
    v->tail=v->queue=malloc(M4V_QUEUE*4);
    return v->ready=v->mbtype && v->mvs && v->above && v->queue;
}

bool m4v_begin(m4v_t *v, bool b)
{
    unsigned to=b ? 2 : v->newest^1;
    if (!v->pic[to])
    {
        unsigned size=v->stride*v->rows*3/2+64;
        if (!(v->memory[to]=malloc(size))) return false;
        v->pic[to]=v->memory[to]+(-(uintptr_t)v->memory[to]&31);
        memset(v->memory[to],128,size);
    }
    v->cur=v->pic[to];
    for (unsigned i=0;i<v->mbw;i++) v->above[i].mb=0xffff;
    v->left.mb=v->corner.mb=0xffff;
    v->mb=v->slice=0;
    v->tail=v->queue;
    return true;
}

void m4v_move_to(m4v_t *v, unsigned mb)
{
    v->mb=mb;
    v->y=mb/v->mbw;
    v->x=mb-v->y*v->mbw;
    m4v_find_place(v);
}

READ void m4v_next(m4v_t *v)
{
    v->mb++;
    v->luma_at+=16;
    v->chroma_at+=8;
    if (++v->x==v->mbw) m4v_move_to(v,v->mb);
}

// Vector prediction from the left, above and above right, inside a packet
READ static int middle(int a, int b, int c)
{
    if (a>b) { int t=a; a=b; b=t; }
    return c<a ? a : c>b ? b : c;
}

READ mv_t m4v_predict_mv(const m4v_t *v, unsigned block)
{
    static const mv_t none;
    const mv_t (*mv)[4]=(const mv_t (*)[4])v->mvs+v->mb;
    const mv_t *a, *b, *c;
    int first=v->mb-v->slice; // macroblocks of this packet so far
    bool above=first>=v->mbw, right=v->x+1<v->mbw && first+1>=v->mbw;
    bool left=v->x && first;
    if (block==3) { a=&mv[0][2]; b=&mv[0][0]; c=&mv[0][1]; }
    else if (block==2) { a=left ? &mv[-1][3] : &none; b=&mv[0][0]; c=&mv[0][1]; }
    else
    {
        c=right ? &mv[1-v->mbw][2] : &none;
        b=above ? &mv[-v->mbw][2+block] : &none;
        if (block) { a=&mv[0][0]; left=true; }
        else a=left ? &mv[-1][1] : &none;
        // With two of the three missing the third counts alone.
        if (!above && !right) return *a;
        if (!above && !left) return *c;
    }
    return (mv_t){middle(a->x,b->x,c->x),middle(a->y,b->y,c->y)};
}

// One component. false: no such code
READ static bool get_vector(m4v_t *v, int *out, int pred, unsigned fcode)
{
    bits_t *b=&v->b;
    bits_fill(b);
    if (b->hold>>31) { bits_skip(b,1); *out=pred; return true; }
    unsigned e=b->hold>>25;
    e=e>=3 ? v->mvd[e] : v->mvd_long[b->hold>>20];
    if (!e) return false;
    bits_skip(b,e>>8);
    int delta=e&255;
    int from=pred;
    unsigned minus=bits_one(b);
    if (fcode>1) delta=((delta-1)<<(fcode-1)|(int)bits_get(b,fcode-1))+1;
    pred+=minus ? -delta : delta;
    if (v->long_vectors)
    {
        // H.263 annex D
        if (from<-31 && pred<-63) pred+=64;
        else if (from>32 && pred>63) pred-=64;
        *out=pred;
        return true;
    }
    int range=32<<fcode;
    *out=((pred+range/2)&(range-1))-range/2;
    return true;
}

READ static bool get_mv(m4v_t *v, mv_t *mv, mv_t pred, unsigned fcode)
{
    int x, y;
    if (!get_vector(v,&x,pred.x,fcode) || !get_vector(v,&y,pred.y,fcode)) return false;
    *mv=(mv_t){x,y};
    return true;
}

// Coefficients

typedef struct { int run, level; bool last; } symbol_t;

INLINE unsigned look(const coef_table_t *t, uint32_t hold)
{
    return hold>>29 ? t->small[hold>>25] : t->large[hold>>20];
}

// The code said escape and is already gone. false: damaged
READ NOINLINE bool get_escape(const m4v_t *v, bits_t *b, const coef_table_t *t, symbol_t *s)
{
    bits_fill(b);
    if (v->short_header)
    {
        unsigned c=bits_get(b,15);
        s->last=c>>14;
        s->run=(c>>8)&63;
        s->level=(int8_t)c;
        if (s->level==-128)
        {
            // Annex T: five low bits, then six high ones
            int low=bits_get(b,5);
            s->level=low|((int)(bits_get(b,6)<<26)>>21);
        }
        return s->level!=0;
    }
    unsigned mode=b->hold>>30;
    if (mode==3)
    {
        unsigned c=bits_get(b,10); // 2 + last, run, marker
        s->last=(c>>7)&1;
        s->run=(c>>1)&63;
        unsigned l=bits_get(b,13);
        s->level=(int)(l<<19)>>20;
        return (c&l&1) && s->level;
    }
    bits_skip(b,mode==2 ? 2 : 1);
    bits_fill(b);
    unsigned e=look(t,b->hold);
    s->level=e&31;
    s->last=(e>>11)&1;
    s->run=(e>>5)&63;
    if (!s->level) return false;
    bits_skip(b,e>>12);
    if (mode==2) s->run+=t->run[s->last][s->level]+1;
    else s->level+=t->level[s->last][s->run];
    if (bits_one(b)) s->level=-s->level;
    return true;
}

// Inter block of the H.263 quantiser: straight to the queue. false: damaged
READ static __attribute__((noinline)) bool inter_block(m4v_t *v)
{
    const coef_table_t *t=&v->coef[0];
    const uint8_t *scan=v->scan, *end=scan+63;
    uint32_t *to=v->tail;
    bits_t b=v->b;
    int twice=v->qp*2, odd=(v->qp-1)|1;
    for (;;)
    {
        bits_fill(&b);
        unsigned e=look(t,b.hold);
        int level=e&31;
        if (level)
        {
            // code and sign: 13 bits at most
            unsigned n=e>>12;
            int sign=(int)(b.hold<<n)>>31;
            bits_skip(&b,n+1);
            scan+=(e>>5)&63;
            if (scan>end) return false;
            level=((level*twice+odd)^sign)-sign;
            e&=1<<11;
        }
        else
        {
            symbol_t s;
            if (!e) return false;
            bits_skip(&b,e>>12);
            if (!get_escape(v,&b,t,&s)) return false;
            scan+=s.run;
            if (scan>end) return false;
            level=s.level*twice+(s.level<0 ? -odd : odd);
            if (level>2047) level=2047;
            if (level<-2048) level=-2048;
            e=s.last;
        }
        unsigned at=*scan++;
        if (e) at|=LAST_ENTRY;
        *to++=ENTRY(at,level);
        if (e) break;
    }
    v->tail=to;
    v->b=b;
    return true;
}

// Quantised levels of any block, their places in list. scan+from is the
// first place. Returns their number, 0: damaged
READ static __attribute__((noinline)) unsigned raw_block(m4v_t *v, int16_t *block, uint8_t *list,
                                                    const uint8_t *scan, unsigned from, unsigned table)
{
    const coef_table_t *t=&v->coef[table];
    const uint8_t *end=scan+63;
    bits_t b=v->b;
    unsigned count=0;
    scan+=from;
    for (;;)
    {
        bits_fill(&b);
        unsigned e=look(t,b.hold);
        int level=e&31;
        if (level)
        {
            unsigned n=e>>12;
            int sign=(int)(b.hold<<n)>>31;
            bits_skip(&b,n+1);
            scan+=(e>>5)&63;
            level=(level^sign)-sign;
            e&=1<<11;
        }
        else
        {
            symbol_t s;
            if (!e) return 0;
            bits_skip(&b,e>>12);
            if (!get_escape(v,&b,t,&s)) return 0;
            scan+=s.run;
            level=s.level;
            e=s.last;
        }
        if (scan>end) return 0;
        unsigned at=*scan++;
        block[at]=level;
        list[count++]=at;
        if (e) break;
    }
    v->b=b;
    return count;
}

// The same with the reversible codes of partitioned data
NOINLINE unsigned back_block(m4v_t *v, int16_t *block, uint8_t *list, const uint8_t *scan, unsigned from, unsigned table)
{
    const uint16_t *t=v->reverse[table];
    bits_t *b=&v->b;
    unsigned count=0, at=from;
    for (;;)
    {
        bits_fill(b);
        unsigned e=t[b->hold>>17], last=(e>>11)&1;
        int level=e&31;
        if (!e) return 0;
        bits_skip(b,e>>12);
        if (level) at+=(e>>5)&63;
        else
        {
            unsigned c=bits_get(b,9); // marker, last, run, marker
            level=bits_get(b,11);
            if ((c&0x101)!=0x101 || bits_get(b,5)!=16) return 0;
            last=(c>>7)&1;
            at+=(c>>1)&63;
        }
        if (bits_one(b)) level=-level;
        if (at>63) return 0;
        block[scan[at]]=level;
        list[count++]=scan[at++];
        if (last) return count;
    }
}

READ static unsigned levels(m4v_t *v, int16_t *block, uint8_t *list, const uint8_t *scan, unsigned from, unsigned table)
{
    return v->reversible ? back_block(v,block,list,scan,from,table) : raw_block(v,block,list,scan,from,table);
}

INLINE int hold12(int a) { return a>2047 ? 2047 : a<-2048 ? -2048 : a; }

// Quantised levels to coefficients in the queue. An intra block has its DC in
// place, which is not in the list. Leaves the block clean.
READ void m4v_push(m4v_t *v, int16_t *block, const uint8_t *list, unsigned count, bool intra)
{
    uint32_t *to=v->tail;
    int twice=v->qp*2, sum=0;
    if (intra)
    {
        sum=block[0];
        *to++=ENTRY(0,sum);
        block[0]=0;
    }
    if (!v->mpeg_quant)
    {
        int odd=(v->qp-1)|1;
        while (count--)
        {
            unsigned at=*list++;
            int l=block[at];
            block[at]=0;
            if (l) *to++=ENTRY(at,hold12(l<0 ? l*twice-odd : l*twice+odd));
        }
    }
    else
    {
        const uint8_t *matrix=intra ? v->intra_q : v->inter_q;
        int far=0;
        while (count--)
        {
            unsigned at=*list++;
            int l=block[at];
            block[at]=0;
            if (!l) continue;
            unsigned size=l<0 ? -l : l;
            size=(intra ? size*twice : (2*size+1)*(twice/2))*matrix[at]>>4;
            l=hold12(l<0 ? -(int)size : (int)size);
            sum+=l;
            if (at==63) far=l;
            else *to++=ENTRY(at,l);
        }
        // The sum of a block has to be odd.
        if (!(sum&1)) far^=1;
        if (far) *to++=ENTRY(63,far);
    }
    if (to==v->tail) *to++=ENTRY(0,0);
    to[-1]|=LAST_ENTRY;
    v->tail=to;
}

READ static bool coded_blocks(m4v_t *v, unsigned cbp)
{
    if (!v->mpeg_quant && !v->reversible)
    {
        for (unsigned bit=32;bit;bit>>=1) if (cbp&bit && !inter_block(v)) return false;
        return true;
    }
    int16_t block[64] __attribute__((aligned(4)));
    uint8_t list[64];
    m4v_clear(block);
    for (unsigned bit=32;bit;bit>>=1)
    {
        if (!(cbp&bit)) continue;
        unsigned count=levels(v,block,list,v->scan,0,0);
        if (!count) return false;
        m4v_push(v,block,list,count,false);
    }
    return true;
}

READ void m4v_job(m4v_t *v, unsigned mode, unsigned cbp, unsigned flags, const motion_t *f, const motion_t *b)
{
    if (v->tail>v->queue+M4V_QUEUE-JOB_ROOM) m4v_flush(v);
    uint32_t *to=v->job=v->tail;
    if (f) flags|=JOB_FORWARD;
    if (b) flags|=JOB_BACKWARD;
    *to++=v->x|v->y<<8|cbp<<16|mode<<JOB_MODE|flags;
    unsigned words=mode==MB_FOUR ? 4 : mode==MB_FIELD ? 5 : 1;
    if (!f) { f=b; b=NULL; }
    for (;f;f=b,b=NULL)
    {
        const word_t *from=(const word_t *)f;
        for (unsigned i=0;i<words;i++) *to++=from[i];
    }
    v->tail=to;
}

// The macroblock turned out to be damaged.
READ static bool drop_job(m4v_t *v)
{
    v->tail=v->job;
    return false;
}

// Intra macroblocks

INLINE unsigned dc_scale(unsigned qp, bool chroma)
{
    if (qp<5) return 8;
    if (chroma) return qp<25 ? (qp+13)/2 : qp-6;
    return qp<9 ? 2*qp : qp<25 ? qp+8 : 2*qp-16;
}

READ void m4v_intra_begin(m4v_t *v, intra_t *s)
{
    edge_t *a=s->above=v->above+v->x, *l=&v->left;
    int first=(int)(v->mb-v->slice);
    s->left_ok=v->x && first>0 && l->mb==v->mb-1;
    s->above_ok=first>=v->mbw && a->mb==v->mb-v->mbw;
    for (unsigned i=0;i<4;i++) s->corner[i]=1024;
    if (v->x && first>v->mbw)
    {
        unsigned at=v->mb-v->mbw-1;
        if (v->corner.mb==at) memcpy(s->corner,v->corner.dc,8);
        else if (a[-1].mb==at) memcpy(s->corner,a[-1].dc,8);
    }
    v->corner.mb=a->mb;
    memcpy(v->corner.dc,a->dc,8);
    if (!s->left_ok) for (unsigned i=0;i<4;i++) l->dc[i]=1024;
    if (!s->above_ok) for (unsigned i=0;i<4;i++) a->dc[i]=1024;
    if (!s->left_ok) l->any=0;
    if (!s->above_ok) a->any=0;
}

READ void m4v_intra_end(m4v_t *v, intra_t *s)
{
    v->left.mb=s->above->mb=v->mb;
    v->left.qp=s->above->qp=v->qp;
}

READ static int predict_dc(const m4v_t *v, const intra_t *s, unsigned n, bool *from_above)
{
    int a=v->left.dc[LEFT(n)], c=s->above->dc[ABOVE(n)], b;
    if (n==1) b=s->above0;
    else if (n==2) b=s->left0;
    else if (n==3) b=s->dc0;
    else b=s->corner[n ? n-2 : 1];
    *from_above=abs(a-b)<abs(b-c);
    return *from_above ? c : a;
}

// Keep the DC of block n for its neighbours, in units of one.
READ static int keep_dc(m4v_t *v, intra_t *s, unsigned n, int level, unsigned scale)
{
    int dc=level*(int)scale;
    if (dc<0) dc=0;
    else if (dc>2047 && !v->dc_bug) dc=2047;
    if (dc>32767) dc=32767;
    if (n==0)
    {
        s->above0=s->above->dc[0];
        s->left0=v->left.dc[0];
        s->dc0=dc;
    }
    v->left.dc[LEFT(n)]=s->above->dc[ABOVE(n)]=dc;
    return level;
}

// DC difference by its own code. -4096: damaged
READ static int get_dc(m4v_t *v, bool chroma)
{
    bits_t *b=&v->b;
    bits_fill(b);
    unsigned zeros=b->hold ? __builtin_clz(b->hold) : 32, size;
    if (zeros>11) return -4096;
    if (chroma)
    {
        size=zeros ? zeros+1 : !((b->hold>>30)&1);
        bits_skip(b,zeros ? zeros+1 : 2);
    }
    else if (zeros<2)
    {
        static const uint8_t of[8]={0,0,3,0,2,2,1,1};
        unsigned top=b->hold>>29;
        size=of[top];
        bits_skip(b,zeros ? 3 : 2);
    }
    else
    {
        size=zeros+2;
        bits_skip(b,zeros+1);
    }
    if (size>12) return -4096;
    if (!size) return 0;
    int level=bits_get(b,size);
    if (!(level>>(size-1))) level-=(1<<size)-1;
    if (size>8) bits_one(b);
    return level;
}

INLINE int rescale(int level, unsigned from, unsigned to)
{
    if (!level || from==to) return level;
    int size=m4v_divide((unsigned)abs(level)*from+to/2,to);
    return level<0 ? -size : size;
}

// AC prediction of block n and the values its neighbours will want
READ unsigned m4v_predict_ac(m4v_t *v, intra_t *s, unsigned n, int16_t *block, uint8_t *list, unsigned count,
                           bool use, bool from_above)
{
    edge_t *l=&v->left, *a=s->above;
    unsigned li=LEFT(n), ai=ABOVE(n);
    if (use)
    {
        const edge_t *e=from_above ? a : l;
        unsigned i=from_above ? ai : li, step=from_above ? 1 : 8;
        if (e->any>>i&1)
        {
            bool own=from_above ? n==2 || n==3 : n==1 || n==3;
            unsigned qp=own ? v->qp : e->qp;
            for (unsigned k=1;k<8;k++)
            {
                int add=rescale(e->ac[i][k],qp,v->qp);
                if (!add) continue;
                unsigned at=k*step;
                if (!block[at]) list[count++]=at;
                block[at]+=add;
            }
        }
    }
    // Only a few blocks have any: nothing to write for the others.
    int any=block[8]|block[16]|block[24]|block[32]|block[40]|block[48]|block[56];
    l->any=any ? l->any|1u<<li : l->any&~(1u<<li);
    if (any) for (unsigned k=1;k<8;k++) l->ac[li][k]=block[k*8];
    any=block[1]|block[2]|block[3]|block[4]|block[5]|block[6]|block[7];
    a->any=any ? a->any|1u<<ai : a->any&~(1u<<ai);
    if (any) for (unsigned k=1;k<8;k++) a->ac[ai][k]=block[k];
    return count;
}

READ static bool intra_blocks(m4v_t *v, unsigned cbp, bool ac, bool fields, const part_t *part, bool dc_code)
{
    int16_t block[64] __attribute__((aligned(4)));
    uint8_t list[80];
    intra_t s;
    if (!v->short_header) m4v_intra_begin(v,&s);
    m4v_job(v,MB_INTRA,63,fields ? JOB_FIELDS : 0,NULL,NULL);
    m4v_clear(block);
    for (unsigned n=0;n<6;n++)
    {
        bool coded=cbp&(32u>>n), above=false;
        unsigned count=0, scale=8;
        if (v->short_header)
        {
            int dc=bits_get(&v->b,8);
            if (dc==255) dc=128;
            if (coded && !(count=raw_block(v,block,list,m4v_zigzag,1,0))) return drop_job(v);
            block[0]=dc*8;
        }
        else
        {
            scale=dc_scale(v->qp,n>3);
            int dc=0, pred=0;
            const uint8_t *scan=v->scan;
            if (part)
            {
                dc=part->dc[n];
                above=part->dirs>>n&1;
            }
            else
            {
                pred=m4v_divide(predict_dc(v,&s,n,&above)+scale/2,scale);
                if (dc_code)
                {
                    int d=get_dc(v,n>3);
                    if (d==-4096) return drop_job(v);
                    dc=pred+d;
                }
            }
            if (ac) scan=above && !v->alternate ? m4v_across : m4v_down;
            if (coded && !(count=levels(v,block,list,scan,dc_code || part,1))) return drop_job(v);
            if (!dc_code && !part)
            {
                dc=pred+block[0];
                if (count && !list[0]) { list[0]=list[count-1]; count--; }
            }
            keep_dc(v,&s,n,dc,scale);
            block[0]=0;
            count=m4v_predict_ac(v,&s,n,block,list,count,ac,above);
            block[0]=hold12(dc*(int)scale);
        }
        m4v_push(v,block,list,count,true);
    }
    if (!v->short_header) m4v_intra_end(v,&s);
    return true;
}

// Macroblock headers

enum { STUFFING=20 };

INLINE int get_mcbpc_i(m4v_t *v) // -1: damaged
{
    bits_fill(&v->b);
    if (v->b.hold>>31) { bits_skip(&v->b,1); return 0; }
    unsigned e=v->mcbpc_i[v->b.hold>>23];
    if (!e) return -1;
    bits_skip(&v->b,e>>8);
    return e&255;
}

INLINE int get_mcbpc_p(m4v_t *v)
{
    bits_fill(&v->b);
    uint32_t hold=v->b.hold;
    if (hold>>31) { bits_skip(&v->b,1); return 0; }
    unsigned e=v->mcbpc_p[hold>>23];
    if (!e)
    {
        // Four vectors and a new quantiser: 11 or 13 bits
        unsigned c=hold>>19;
        if (c>>2==2) e=11<<8|24;
        else if (c>=12 && c<16 && c!=13) e=13<<8|(c==12 ? 25 : c+12);
        else return -1;
    }
    bits_skip(&v->b,e>>8);
    return e&255;
}

INLINE int get_cbpy(m4v_t *v)
{
    bits_fill(&v->b);
    unsigned e=v->cbpy[v->b.hold>>26];
    if (!e) return -1;
    bits_skip(&v->b,e>>8);
    return e&15;
}

READ static void change_qp(m4v_t *v, int by)
{
    int qp=v->qp+by;
    v->qp=qp<1 ? 1 : qp>31 ? 31 : qp;
}

READ static void new_qp(m4v_t *v)
{
    static const int8_t by[4]={-1,-2,1,2};
    change_qp(v,by[bits_get(&v->b,2)]);
}

READ void m4v_set_vectors(m4v_t *v, mv_t mv)
{
    mv_t *to=v->mvs[v->mb];
    to[0]=to[1]=to[2]=to[3]=mv;
}

// The mean vector of global motion in this macroblock, for its neighbours
static int mean_warp(const m4v_t *v, unsigned n)
{
    int sum=0, bits=v->accuracy, q=v->qpel;
    if (v->warp_points<2)
    {
        int at=v->warp_at[0][n]*(1<<q);
        if (v->divx==500 && v->build==413 && bits>=q) sum=v->warp_at[0][n]/(1<<(bits-q));
        else sum=bits ? (at+(1<<(bits-1)))>>bits : at;
    }
    else
    {
        unsigned shift=v->warp_shift;
        int dx=v->warp_dx[n], dy=v->warp_dy[n], one=1<<(shift+bits+1);
        if (n) dy-=one;
        else dx-=one;
        int row=v->warp_at[0][n]+(dx*(int)v->x+dy*(int)v->y)*16;
        for (unsigned y=0;y<16;y++,row+=dy)
            for (int x=0, at=row;x<16;x++,at+=dx) sum+=at>>shift;
        bits+=8-q;
        sum=(sum+(1<<(bits-1)))>>bits;
    }
    int range=16<<v->fcode;
    return sum<-range ? -range : sum>=range ? range-1 : sum;
}

READ static bool intra_header(m4v_t *v, unsigned cbpc, bool quant)
{
    bool ac=v->short_header ? false : bits_one(&v->b);
    int cbpy=get_cbpy(v);
    if (cbpy<0) return false;
    // The code for DC is chosen by the quantiser before its change.
    bool dc_code=v->qp<v->threshold;
    if (quant) new_qp(v);
    bool fields=v->interlaced && bits_one(&v->b);
    return intra_blocks(v,cbpy<<2|cbpc,ac,fields,NULL,dc_code);
}

READ static bool predicted_mb(m4v_t *v, const motion_t *m, unsigned mode, unsigned cbp, bool fields)
{
    m4v_job(v,mode,cbp,fields ? JOB_FIELDS : 0,m,NULL);
    return !cbp || coded_blocks(v,cbp) || drop_job(v);
}

static void keep_fields(m4v_t *v, const motion_t *m)
{
    mv_t *to=v->field_mvs[v->mb];
    to[0]=m->mv[0];
    to[1]=m->mv[1];
    v->field_select[v->mb]=m->select[0]|m->select[1]<<1;
    // Neighbours see the mean, in rows of the whole picture.
    m4v_set_vectors(v,(mv_t){m4v_floor2(m->mv[0].x+m->mv[1].x),m->mv[0].y+m->mv[1].y});
}

typedef enum { DONE, DAMAGED, PACKET_END } result_t;
static bool at_marker(m4v_t *v);

READ static result_t intra_mb(m4v_t *v)
{
    int c;
    while ((c=get_mcbpc_i(v))==8) if (bits_over(&v->b) || at_marker(v)) return PACKET_END;
    if (c<0) return DAMAGED;
    v->mbtype[v->mb]=MB_INTRA;
    return intra_header(v,c&3,c&4) ? DONE : DAMAGED;
}

READ static result_t inter_mb(m4v_t *v)
{
    bits_t *b=&v->b;
    motion_t m;
    int c;
    bool warp=v->type==3;
    do
    {
        if (bits_one(b))
        {
            unsigned mode=warp ? MB_WARP : MB_INTER;
            m.mv[0]=warp ? (mv_t){mean_warp(v,0),mean_warp(v,1)} : (mv_t){0,0};
            m4v_set_vectors(v,m.mv[0]);
            v->mbtype[v->mb]=warp ? MB_WARP : MB_SKIP;
            predicted_mb(v,&m,mode,0,false);
            return DONE;
        }
        c=get_mcbpc_p(v);
        if (c<0) return DAMAGED;
        if (c==STUFFING && (bits_over(b) || at_marker(v))) return PACKET_END;
    }
    while (c==STUFFING);
    if (c&4)
    {
        m4v_set_vectors(v,(mv_t){0,0});
        v->mbtype[v->mb]=MB_INTRA;
        return intra_header(v,c&3,c&8) ? DONE : DAMAGED;
    }
    bool four=c&16;
    warp=warp && !four && bits_one(b);
    int cbpy=get_cbpy(v);
    if (cbpy<0) return DAMAGED;
    unsigned cbp=(cbpy^15)<<2|(c&3), mode=four ? MB_FOUR : warp ? MB_WARP : MB_INTER;
    if (c&8) new_qp(v);
    bool fields=v->interlaced && (cbp || v->ilace_bug) && bits_one(b);
    if (four)
    {
        for (unsigned i=0;i<4;i++)
        {
            if (!get_mv(v,&m.mv[i],m4v_predict_mv(v,i),v->fcode)) return DAMAGED;
            v->mvs[v->mb][i]=m.mv[i];
        }
    }
    else if (warp)
    {
        m.mv[0]=(mv_t){mean_warp(v,0),mean_warp(v,1)};
        m4v_set_vectors(v,m.mv[0]);
    }
    else if (v->interlaced && bits_one(b))
    {
        mode=MB_FIELD;
        m.select[0]=bits_one(b);
        m.select[1]=bits_one(b);
        mv_t p=m4v_predict_mv(v,0);
        p.y/=2;
        if (!get_mv(v,&m.mv[0],p,v->fcode) || !get_mv(v,&m.mv[1],p,v->fcode)) return DAMAGED;
        keep_fields(v,&m);
    }
    else
    {
        if (!get_mv(v,&m.mv[0],m4v_predict_mv(v,0),v->fcode)) return DAMAGED;
        m4v_set_vectors(v,m.mv[0]);
    }
    v->mbtype[v->mb]=mode;
    return predicted_mb(v,&m,mode,cbp,fields) ? DONE : DAMAGED;
}

// B pictures: forward, backward, both, or the vectors of the next reference
// divided by time

static int scaled(const int16_t *table, int a, int by, int per)
{
    unsigned size=abs(a);
    int s=size<128 ? table[size] : (int)(size*(unsigned)by/(unsigned)per);
    return a<0 ? -s : s;
}

static mv_t direct_one(const m4v_t *v, mv_t of, mv_t delta, int trb, int trd, mv_t *back)
{
    bool usual=trb==v->trb && trd==v->trd;
    mv_t f;
    if (usual)
    {
        f.x=scaled(v->scale_f,of.x,trb,trd)+delta.x;
        f.y=scaled(v->scale_f,of.y,trb,trd)+delta.y;
        back->x=delta.x ? f.x-of.x : -scaled(v->scale_b,of.x,trd-trb,trd);
        back->y=delta.y ? f.y-of.y : -scaled(v->scale_b,of.y,trd-trb,trd);
        return f;
    }
    f.x=of.x*trb/trd+delta.x;
    f.y=of.y*trb/trd+delta.y;
    back->x=delta.x ? f.x-of.x : of.x*(trb-trd)/trd;
    back->y=delta.y ? f.y-of.y : of.y*(trb-trd)/trd;
    return f;
}

static unsigned direct_motion(const m4v_t *v, mv_t delta, motion_t *f, motion_t *b)
{
    unsigned of=v->mbtype[v->mb];
    const mv_t *mv=v->mvs[v->mb];
    if (of==MB_FOUR)
    {
        for (unsigned i=0;i<4;i++) f->mv[i]=direct_one(v,mv[i],delta,v->trb,v->trd,&b->mv[i]);
        return MB_FOUR;
    }
    if (of==MB_FIELD && v->field_mvs)
    {
        for (int i=0;i<2;i++)
        {
            int select=v->field_select[v->mb]>>i&1, shift=v->top_first ? i-select : select-i;
            f->select[i]=select;
            b->select[i]=i;
            f->mv[i]=direct_one(v,v->field_mvs[v->mb][i],delta,v->field_trb+shift,v->field_trd+shift,&b->mv[i]);
        }
        return MB_FIELD;
    }
    static const mv_t still; // an I picture leaves mvs as they were
    f->mv[0]=direct_one(v,of==MB_INTRA ? still : mv[0],delta,v->trb,v->trd,&b->mv[0]);
    if (!v->qpel || v->direct_bug) return MB_INTER;
    // Quarter samples: each 8x8 block is filtered for itself.
    f->mv[1]=f->mv[2]=f->mv[3]=f->mv[0];
    b->mv[1]=b->mv[2]=b->mv[3]=b->mv[0];
    return MB_FOUR;
}

static bool b_vectors(m4v_t *v, unsigned way, unsigned mode, motion_t *m, unsigned fcode)
{
    mv_t *last=v->last_mv[way];
    if (mode==MB_INTER)
    {
        if (!get_mv(v,&m->mv[0],last[0],fcode)) return false;
        last[0]=last[1]=m->mv[0];
        return true;
    }
    for (unsigned i=0;i<2;i++)
    {
        if (!get_mv(v,&m->mv[i],(mv_t){last[i].x,last[i].y/2},fcode)) return false;
        last[i]=(mv_t){m->mv[i].x,m->mv[i].y*2};
    }
    return true;
}

static result_t b_mb(m4v_t *v)
{
    bits_t *b=&v->b;
    motion_t f, back;
    if (!v->x) memset(v->last_mv,0,sizeof(v->last_mv));
    if (v->mbtype[v->mb]==MB_SKIP)
    {
        f.mv[0]=(mv_t){0,0};
        m4v_job(v,MB_INTER,0,0,&f,NULL);
        return DONE;
    }
    unsigned cbp=0, kind=0, mode; // 0 direct, 1 both, 2 backward, 3 forward
    bool fields=false, plain=bits_one(b);
    if (!plain)
    {
        bool empty=bits_one(b);
        while (kind<4 && !bits_one(b)) kind++;
        if (kind>3) return DAMAGED;
        if (!empty) cbp=bits_get(b,6);
        if (kind && cbp && bits_one(b)) change_qp(v,bits_one(b) ? 2 : -2);
        mode=MB_INTER;
        if (v->interlaced)
        {
            if (cbp) fields=bits_one(b);
            if (kind && bits_one(b))
            {
                mode=MB_FIELD;
                if (kind!=2) { f.select[0]=bits_one(b); f.select[1]=bits_one(b); }
                if (kind!=3) { back.select[0]=bits_one(b); back.select[1]=bits_one(b); }
            }
        }
        if (kind && kind!=2 && !b_vectors(v,0,mode,&f,v->fcode)) return DAMAGED;
        if (kind && kind!=3 && !b_vectors(v,1,mode,&back,v->bcode)) return DAMAGED;
    }
    if (!kind)
    {
        mv_t delta={0,0};
        if (!plain && !get_mv(v,&delta,delta,1)) return DAMAGED;
        mode=direct_motion(v,delta,&f,&back);
    }
    m4v_job(v,mode,cbp,fields ? JOB_FIELDS : 0,kind==2 ? NULL : &f,kind==3 ? NULL : &back);
    return !cbp || coded_blocks(v,cbp) || drop_job(v) ? DONE : DAMAGED;
}

// Macroblocks that did not arrive: the same place of the picture before.
APART void m4v_conceal(m4v_t *v, unsigned to)
{
    m4v_flush(v);
    motion_t m={.mv={{0,0}}};
    unsigned rounding=v->rounding;
    v->rounding=0;
    while (v->mb<to)
    {
        if (v->type!=2)
        {
            m4v_set_vectors(v,m.mv[0]);
            v->mbtype[v->mb]=MB_INTER;
        }
        if (v->refs) m4v_copy(v,m4v_reference(v,false),&m);
        else
        {
            uint8_t grey[384];
            memset(grey,128,sizeof(grey));
            m4v_put(v,grey);
        }
        m4v_next(v);
    }
    v->rounding=rounding;
}

// Video packets. The marker is 16 or more zeros and a one on a byte
// boundary, after 1 to 8 bits of stuffing: a zero, then ones.

static unsigned marker_zeros(const m4v_t *v)
{
    if (v->type==0) return 16;
    unsigned code=v->fcode;
    if (v->type==2)
    {
        if (v->bcode>code) code=v->bcode;
        if (code<2) code=2;
    }
    return 15+code;
}

// data: a byte boundary. True for a marker with exactly these zeros
RARE bool marker_here(const m4v_t *v, const uint8_t *p)
{
    if (p+4>v->b.end || p[0] || p[1]) return false;
    unsigned n=marker_zeros(v)-16;
    return (p[2]<<8|p[3])>>(15-n)==1;
}

RARE const uint8_t *after_stuffing(const bits_t *b)
{
    return b->start+bits_at(b)/8+1;
}

static bool at_marker(m4v_t *v)
{
    if (!v->markers) return false;
    bits_t *b=&v->b;
    bits_fill(b);
    // Bits left in this byte, 8 when at its start
    unsigned left=((-bits_at(b)-1)&7)+1;
    if (b->hold>>(32-left)!=(1u<<(left-1))-1) return false;
    return marker_here(v,after_stuffing(b));
}

RARE bool get_trajectory(m4v_t *v);

// At a marker: read the packet header. false: nothing usable
RARE bool packet_header(m4v_t *v, const uint8_t *p)
{
    bits_t *b=&v->b, before=*b;
    m4v_flush(v); // the header may change global motion
    bits_open(b,p,b->start,b->end);
    bits_get(b,16);
    while (!bits_one(b)) if (bits_over(b)) goto bad;
    unsigned mb=bits_get(b,v->mb_bits), qp=bits_get(b,v->quant_bits);
    if (!mb || mb>=v->mbs || mb<=v->slice) goto bad;
    if (bits_one(b))
    {
        while (bits_one(b)) if (bits_over(b)) goto bad;
        bits_one(b);
        bits_get(b,v->time_bits);
        bits_one(b);
        bits_get(b,2);
        bits_get(b,3);
        if (v->type==3 && !get_trajectory(v)) goto bad;
        if (v->type) bits_get(b,3);
        if (v->type==2) bits_get(b,3);
    }
    if (v->new_pred)
    {
        unsigned n=v->time_bits+3>15 ? 15 : v->time_bits+3;
        bits_get(b,n);
        if (bits_one(b)) bits_get(b,n);
        bits_one(b);
    }
    if (bits_over(b)) goto bad;
    if (qp) v->qp=qp>31 ? 31 : qp;
    if (mb>v->mb) m4v_conceal(v,mb);
    m4v_move_to(v,mb);
    v->slice=mb;
    memset(v->last_mv,0,sizeof(v->last_mv));
    return true;
bad:
    *b=before;
    return false;
}

// After damage: the next marker with a usable header. false: end of picture
RARE bool find_packet(m4v_t *v)
{
    if (!v->markers) return false;
    const uint8_t *p=v->b.start+bits_at(&v->b)/8, *end=v->b.end;
    p=p-v->b.start>v->packet_at+8 ? p-4 : v->b.start+v->packet_at+4;
    for (;p+4<=end;p++)
    {
        if (p[1]) { p++; continue; }
        if (p[0]) continue;
        if (p[2]==1) return false;
        if (marker_here(v,p) && packet_header(v,p)) return true;
    }
    return false;
}

// Partitioned packets: all headers and vectors or DC first, then the block
// patterns, then the coefficients.

RARE bool part_dc(m4v_t *v, part_t *p)
{
    intra_t s;
    m4v_intra_begin(v,&s);
    p->dirs=0;
    for (unsigned n=0;n<6;n++)
    {
        unsigned scale=dc_scale(v->qp,n>3);
        bool above;
        int pred=m4v_divide(predict_dc(v,&s,n,&above)+scale/2,scale), d=get_dc(v,n>3);
        if (d==-4096) return false;
        p->dc[n]=keep_dc(v,&s,n,pred+d,scale);
        p->dirs|=above<<n;
    }
    m4v_intra_end(v,&s);
    return true;
}

static bool peek(bits_t *b, unsigned n, unsigned want)
{
    bits_t t=*b;
    unsigned got=bits_get(&t,n>16 ? 16 : n);
    if (n>16) got=got<<(n-16)|bits_get(&t,n-16);
    if (got!=want) return false;
    return true;
}

RARE bool partitions(m4v_t *v)
{
    bits_t *b=&v->b;
    unsigned first=v->mb, count=0, marker=v->type ? 17 : 19, value=v->type ? 0x1f001 : 0x6b001, qp=v->qp;
    for (;;)
    {
        if (peek(b,marker,value)) break;
        if (v->mb>=v->mbs || bits_over(b)) return false;
        part_t *p=v->part+v->mb;
        *p=(part_t){.qp=v->qp};
        if (!v->type)
        {
            int c=get_mcbpc_i(v);
            if (c<0) return false;
            if (c==8) continue;
            p->type=MB_INTRA;
            p->cbp=c&3;
            p->coded=v->qp<v->threshold;
            if (c&4) new_qp(v);
            p->qp=v->qp;
            if (p->coded && !part_dc(v,p)) return false;
        }
        else if (bits_one(b))
        {
            p->type=v->type==3 ? MB_WARP : MB_SKIP;
            m4v_set_vectors(v,v->type==3 ? (mv_t){mean_warp(v,0),mean_warp(v,1)} : (mv_t){0,0});
        }
        else
        {
            int c=get_mcbpc_p(v);
            if (c<0) return false;
            if (c==STUFFING) continue;
            p->cbp=(c&3)|(c&8)<<4|64; // 64: more to come in the second part
            if (c&4)
            {
                p->type=MB_INTRA;
                m4v_set_vectors(v,(mv_t){0,0});
            }
            else if (c&16)
            {
                p->type=MB_FOUR;
                for (unsigned i=0;i<4;i++)
                    if (!get_mv(v,&v->mvs[v->mb][i],m4v_predict_mv(v,i),v->fcode)) return false;
            }
            else if (v->type==3 && bits_one(b))
            {
                p->type=MB_WARP;
                m4v_set_vectors(v,(mv_t){mean_warp(v,0),mean_warp(v,1)});
            }
            else
            {
                mv_t mv;
                p->type=MB_INTER;
                if (!get_mv(v,&mv,m4v_predict_mv(v,0),v->fcode)) return false;
                m4v_set_vectors(v,mv);
            }
        }
        v->mbtype[v->mb]=p->type;
        m4v_next(v);
        count++;
    }
    bits_get(b,16);
    bits_get(b,marker-16);
    if (!count) return false;
    unsigned end=first+count;
    m4v_move_to(v,first);
    if (v->type) v->qp=qp;
    while (v->mb<end)
    {
        part_t *p=v->part+v->mb;
        if (!v->type || p->cbp&64)
        {
            if (p->type==MB_INTRA) p->ac=bits_one(b);
            int c=get_cbpy(v);
            if (c<0) return false;
            if (p->type!=MB_INTRA) c^=15;
            if (v->type) p->coded=v->qp<v->threshold;
            if (p->cbp&128) new_qp(v);
            if (v->type) p->qp=v->qp;
            p->cbp=(p->cbp&3)|c<<2;
            if (v->type && p->type==MB_INTRA && p->coded && !part_dc(v,p)) return false;
        }
        m4v_next(v);
    }
    m4v_move_to(v,first);
    while (v->mb<end)
    {
        const part_t *p=v->part+v->mb;
        v->qp=p->qp;
        bool good=true;
        if (p->type==MB_INTRA) good=intra_blocks(v,p->cbp,p->ac,false,p->coded ? p : NULL,p->coded);
        else
        {
            motion_t m;
            memcpy(m.mv,v->mvs[v->mb],sizeof(m.mv));
            good=predicted_mb(v,&m,p->type==MB_SKIP ? MB_INTER : p->type,p->cbp,false);
        }
        if (!good) return false;
        m4v_next(v);
    }
    return true;
}

// The macroblocks of a picture, packet by packet
READ static void picture_data(m4v_t *v)
{
    m4v_move_to(v,0);
    memset(v->last_mv,0,sizeof(v->last_mv));
    bool split=v->parts && v->type!=2;
    v->reversible=split && v->back;
    v->packet_at=bits_at(&v->b)/8;
    while (v->mb<v->mbs)
    {
        result_t r=DONE;
        if (split)
        {
            if (!partitions(v)) r=DAMAGED;
            else if (v->mb<v->mbs) r=at_marker(v) ? PACKET_END : DAMAGED;
        }
        else while (v->mb<v->mbs)
        {
            r=v->type==0 ? intra_mb(v) : v->type==2 ? b_mb(v) : inter_mb(v);
            if (r) break;
            m4v_next(v);
            if (at_marker(v)) { r=PACKET_END; break; }
            if (bits_over(&v->b)) { r=DAMAGED; break; }
        }
        if (v->mb>=v->mbs) break;
        const uint8_t *next=after_stuffing(&v->b);
        if (r==DAMAGED || !v->markers || !marker_here(v,next) || !packet_header(v,next))
        {
            v->lost++;
            if (!find_packet(v)) { m4v_conceal(v,v->mbs); break; }
        }
        v->packet_at=bits_at(&v->b)/8;
    }
    m4v_flush(v);
    v->reversible=false;
}

// H.263: a group of blocks, or in version 2 a slice, starts with 16 zeros, a
// one, and its number or first macroblock.

static unsigned get_first(const m4v_t *v, bits_t *b)
{
    unsigned last=v->mbs-1;
    return bits_get(b,last<48 ? 6 : last<99 ? 7 : last<396 ? 9 : last<1584 ? 11 : 13);
}

RARE bool gob_header(m4v_t *v, bits_t b)
{
    bits_get(&b,16);
    unsigned zeros=0;
    while (!bits_one(&b)) if (++zeros>8) return false;
    unsigned mb, qp;
    if (v->slices)
    {
        if (!bits_one(&b)) return false;
        mb=get_first(v,&b);
        if (v->mbs>1584) bits_one(&b);
        qp=bits_get(&b,5);
        bits_get(&b,3);
    }
    else
    {
        mb=bits_get(&b,5)*(v->h<=400 ? 1 : v->h<=800 ? 2 : 4)*v->mbw;
        bits_get(&b,2);
        qp=bits_get(&b,5);
    }
    if (!qp || mb<=v->slice || mb>=v->mbs || bits_over(&b)) return false;
    v->b=b;
    v->qp=qp;
    if (mb>v->mb) m4v_conceal(v,mb);
    m4v_move_to(v,mb);
    v->slice=mb;
    return true;
}

static void short_picture_data(m4v_t *v)
{
    m4v_move_to(v,0);
    while (v->mb<v->mbs)
    {
        if (v->mb && (v->slices || !v->x))
        {
            bits_fill(&v->b);
            if (!(v->b.hold>>16)) gob_header(v,v->b);
        }
        result_t r=v->type ? inter_mb(v) : intra_mb(v);
        if (r==DONE && !bits_over(&v->b)) { m4v_next(v); continue; }
        v->lost++;
        const uint8_t *p=v->b.start+bits_at(&v->b)/8, *end=v->b.end;
        if (p-v->b.start>8) p-=4;
        bool found=false;
        for (;!found && p+4<=end;p++)
            if (!p[0] && !p[1] && p[2]&128)
            {
                bits_t b;
                bits_open(&b,p,v->b.start,end);
                found=gob_header(v,b);
            }
        if (!found) m4v_conceal(v,v->mbs);
    }
    m4v_flush(v);
}

// Global motion: up to three points of the picture and where they come from

RARE int get_shift(m4v_t *v)
{
    bits_t *b=&v->b;
    bits_fill(b);
    unsigned top=b->hold>>29, size, ones=0;
    // 00, 010 ... 110, then 1110, 11110 ... for 6 and more bits
    if (top<7) { size=top<2 ? 0 : top-1; bits_skip(b,top<2 ? 2 : 3); }
    else
    {
        bits_skip(b,3);
        while (ones<9 && bits_one(b)) ones++;
        if (ones==9) return 0;
        size=6+ones;
    }
    if (!size) return 0;
    int a=bits_get(b,size);
    return a>>(size-1) ? a : a-(1<<size)+1;
}

INLINE int64_t divide_near(int64_t a, int64_t b) // half away from zero, b>0
{
    return a<0 ? -((-a+b/2)/b) : (a+b/2)/b;
}

RARE bool get_trajectory(m4v_t *v)
{
    int d[3][2]={{0,0},{0,0},{0,0}}, points=v->points;
    bool odd_divx=v->divx==500 && v->build==413;
    for (int i=0;i<points;i++)
    {
        d[i][0]=get_shift(v);
        if (!odd_divx) bits_one(&v->b);
        d[i][1]=get_shift(v);
        bits_one(&v->b);
    }
    int w=v->w, h=v->h, one=2<<v->accuracy, r=16/one, k=odd_divx ? 1 : one/2;
    int64_t at[3][2], v1[2], v2[2];
    // Corners of the picture in the reference, in 1/one samples
    for (int n=0;n<2;n++)
    {
        at[0][n]=k*d[0][n];
        at[1][n]=(n ? 0 : (int64_t)one*w)+k*(d[0][n]+d[1][n]);
        at[2][n]=(n ? (int64_t)one*h : 0)+k*(d[0][n]+d[2][n]);
    }
    memset(v->warp_at,0,sizeof(v->warp_at));
    v->warp_dx[0]=v->warp_dy[1]=one;
    v->warp_dy[0]=v->warp_dx[1]=0;
    v->warp_shift=0;
    v->warp_points=points<2 ? points : 1;
    if (points<2)
    {
        for (int n=0;n<2;n++)
        {
            v->warp_at[0][n]=at[0][n];
            v->warp_at[1][n]=m4v_floor2(at[0][n]);
        }
        return true;
    }
    // Move the points to a width and height that are powers of two. From
    // there on the vectors in 1/16 samples need no more division.
    int alpha=1, beta=0;
    while (1<<alpha<w) alpha++;
    while (1<<beta<h) beta++;
    int64_t w2=1<<alpha, h2=1<<beta;
    for (int n=0;n<2;n++)
    {
        int64_t base=r*at[0][n];
        v1[n]=(n ? 0 : 16*w2)+divide_near((w-w2)*base+w2*(r*at[1][n]-(n ? 0 : 16*w)),w);
        v2[n]=(n ? 16*h2 : 0)+divide_near((h-h2)*base+h2*(r*at[2][n]-(n ? 16*h : 0)),h);
    }
    int64_t dx[2], dy[2], from[2][2];
    int shift;
    if (points==2)
    {
        // Shift, turn and zoom
        shift=alpha+3-v->accuracy;
        dx[0]=v1[0]-r*at[0][0];
        dx[1]=v1[1]-r*at[0][1];
        dy[0]=-dx[1];
        dy[1]=dx[0];
    }
    else
    {
        int less=alpha<beta ? alpha : beta;
        int64_t w3=w2>>less, h3=h2>>less;
        shift=alpha+beta+3-v->accuracy-less;
        for (int n=0;n<2;n++)
        {
            dx[n]=(v1[n]-r*at[0][n])*h3;
            dy[n]=(v2[n]-r*at[0][n])*w3;
        }
    }
    for (int n=0;n<2;n++)
    {
        from[0][n]=at[0][n]*((int64_t)1<<shift)+((int64_t)1<<(shift-1));
        // Chroma samples lie between those of luma.
        from[1][n]=dx[n]+dy[n]+2*at[0][n]*((int64_t)1<<shift)-((int64_t)16<<(shift-3+v->accuracy))
                  +((int64_t)1<<(shift+1));
    }
    if (dx[0]==(int64_t)one<<shift && dy[1]==dx[0] && !dy[0] && !dx[1])
    {
        for (int n=0;n<2;n++)
        {
            v->warp_at[0][n]=from[0][n]>>shift;
            v->warp_at[1][n]=from[1][n]>>(shift+2);
        }
        return true;
    }
    // Luma in the finer units of chroma. Everything stays inside 32 bits,
    // also for a block beyond the picture.
    for (int n=0;n<2;n++)
    {
        int64_t far=(llabs(dx[n])*(w+32)+llabs(dy[n])*(h+32)+llabs(from[0][n]))*4+llabs(from[1][n]);
        if (far>0x7fffffff || ((int64_t)one<<(shift+2))*(w+h+64)>0x7fffffff) return false;
        v->warp_at[0][n]=from[0][n]*4;
        v->warp_at[1][n]=from[1][n];
        v->warp_dx[n]=dx[n]*4;
        v->warp_dy[n]=dy[n]*4;
    }
    v->warp_shift=shift+2;
    v->warp_points=points;
    return true;
}

// Stream headers

RARE bool get_matrix(m4v_t *v, uint8_t *m)
{
    unsigned last=0, i=0;
    for (;i<64;i++)
    {
        unsigned q=bits_get(&v->b,8);
        if (!q) break;
        m[m4v_zigzag[i]]=last=q;
    }
    for (;i<64;i++) m[m4v_zigzag[i]]=last;
    return last!=0;
}

static const uint8_t default_intra[64]={
    8,17,18,19,21,23,25,27, 17,18,19,21,23,25,27,28, 20,21,22,23,24,26,28,30, 21,22,23,24,26,28,30,32,
    22,23,24,26,28,30,32,35, 23,24,26,28,30,32,35,38, 25,26,28,30,32,35,38,41, 27,28,30,32,35,38,41,45
};
static const uint8_t default_inter[64]={
    16,17,18,19,20,21,22,23, 17,18,19,20,21,22,23,24, 18,19,20,21,22,23,24,25, 19,20,21,22,23,24,26,27,
    20,21,22,23,25,26,27,28, 21,22,23,24,26,27,28,30, 22,23,24,26,27,28,30,31, 23,24,25,27,28,30,31,33
};

// Bits of effort figures in front of every picture, nothing we want
RARE bool get_costs(m4v_t *v)
{
    bits_t *b=&v->b;
    unsigned method=bits_get(b,2);
    v->cost_i=v->cost_p=v->cost_b=0;
    if (method>1) return false;
    if (!bits_one(b)) for (unsigned i=0;i<6;i++) v->cost_i+=8*bits_one(b);
    if (!bits_one(b))
    {
        v->cost_i+=8*bits_one(b);
        v->cost_p+=8*bits_one(b);
        v->cost_p+=8*bits_one(b);
        v->cost_i+=8*bits_one(b);
    }
    if (!bits_one(b)) return false;
    if (!bits_one(b))
    {
        for (unsigned i=0;i<3;i++) v->cost_i+=8*bits_one(b);
        v->cost_i+=4*bits_one(b);
    }
    if (!bits_one(b))
        for (unsigned i=0;i<6;i++)
        {
            if (i==2) v->cost_b+=8*bits_one(b);
            else v->cost_p+=8*bits_one(b);
        }
    if (!bits_one(b)) return false;
    if (method)
    {
        v->cost_i+=8*bits_one(b);
        v->cost_p+=8*bits_one(b);
    }
    return true;
}

RARE bool sequence_header(m4v_t *v)
{
    bits_t *b=&v->b;
    unsigned version=1;
    bits_get(b,9); // random access, type
    if (bits_one(b)) { version=bits_get(b,4); bits_get(b,3); }
    if (bits_get(b,4)==15) bits_get(b,16);
    if ((v->control=bits_one(b)))
    {
        bits_get(b,3); // 4:2:0, low delay
        if (bits_one(b)) for (unsigned i=0;i<5;i++) bits_get(b,i==3 ? 15 : 16);
    }
    if (bits_get(b,2)) return false; // only rectangles
    bits_one(b);
    v->resolution=bits_get(b,16);
    if (!v->resolution) return false;
    bits_one(b);
    v->time_bits=v->resolution>1 ? 32-__builtin_clz(v->resolution-1) : 1;
    if (bits_one(b)) bits_get(b,v->time_bits);
    bits_one(b);
    unsigned w=bits_get(b,13);
    bits_one(b);
    unsigned h=bits_get(b,13);
    bits_one(b);
    v->interlaced=bits_one(b);
    bits_one(b);
    unsigned sprite=bits_get(b,version==1 ? 1 : 2);
    if (sprite && (version==1 || sprite!=2)) return false; // a static sprite
    if ((v->gmc=sprite==2))
    {
        v->points=bits_get(b,6);
        v->accuracy=bits_get(b,2);
        if (v->points>3 || bits_one(b)) return false;
    }
    v->quant_bits=5;
    if (bits_one(b))
    {
        v->quant_bits=bits_get(b,4);
        if (v->quant_bits<3 || v->quant_bits>9 || bits_get(b,4)!=8) return false;
    }
    if ((v->mpeg_quant=bits_one(b)))
    {
        memcpy(v->intra_q,default_intra,64);
        memcpy(v->inter_q,default_inter,64);
        if (bits_one(b) && !get_matrix(v,v->intra_q)) return false;
        if (bits_one(b) && !get_matrix(v,v->inter_q)) return false;
    }
    v->qpel=version!=1 && bits_one(b);
    v->cost_i=v->cost_p=v->cost_b=0;
    if (!bits_one(b))
    {
        bits_t before=*b;
        if (!get_costs(v)) { *b=before; v->cost_i=v->cost_p=v->cost_b=0; }
    }
    v->markers=!bits_one(b);
    v->parts=bits_one(b);
    v->back=v->parts && bits_one(b);
    v->new_pred=false;
    if (version!=1)
    {
        if ((v->new_pred=bits_one(b))) bits_get(b,3);
        if (bits_one(b)) return false; // pictures of half the size
    }
    if (bits_one(b))
    {
        // A layer on top of another one. Some old encoders set the bit by
        // mistake, their layer has no size.
        bits_get(b,6);
        unsigned a=bits_get(b,10), c=bits_get(b,10);
        if ((a&31) && a>>5 && (c&31) && c>>5) return false;
    }
    if (bits_over(b) || (v->parts && v->interlaced) || !m4v_allocate(v,w,h)) return false;
    if (v->parts && !v->part && !(v->part=calloc(v->mbs,sizeof(*v->part)))) return false;
    if (v->interlaced && !v->field_mvs)
    {
        v->field_mvs=calloc(v->mbs,sizeof(*v->field_mvs));
        v->field_select=calloc(v->mbs,1);
        if (!v->field_mvs || !v->field_select) return false;
    }
    if (v->back && !v->reverse[0])
    {
        for (unsigned i=0;i<2;i++)
        {
            if (!(v->reverse[i]=calloc(32768,2))) return false;
            make_codes(NULL,0,v->reverse[i],32768,15,i ? intra_back_codes : inter_back_codes,
                       i ? intra_back_levels : inter_back_levels,NULL,NULL);
        }
    }
    return true;
}

// The name an encoder left behind tells which mistakes to repeat.

RARE bool number(const uint8_t **p, const uint8_t *end, int *n)
{
    const uint8_t *s=*p;
    int a=0;
    while (s<end && *s>='0' && *s<='9' && a<100000000) a=a*10+*s++-'0';
    if (s==*p) return false;
    *p=s;
    *n=a;
    return true;
}

RARE bool word(const uint8_t **p, const uint8_t *end, const char *text)
{
    size_t n=strlen(text);
    if ((size_t)(end-*p)<n || memcmp(*p,text,n)) return false;
    *p+=n;
    return true;
}

RARE void encoder_name(m4v_t *v, const uint8_t *p, const uint8_t *end)
{
    int a, b, c;
    if (word(&p,end,"DivX"))
    {
        if (!number(&p,end,&a) || (!word(&p,end,"Build") && !word(&p,end,"b")) || !number(&p,end,&b)) return;
        v->divx=a;
        v->build=b;
        if (p<end && *p=='p') v->packed=true;
    }
    else if (word(&p,end,"XviD")) { if (number(&p,end,&a)) v->xvid=a; }
    else if (word(&p,end,"Lavc"))
    {
        if (number(&p,end,&a) && word(&p,end,".") && number(&p,end,&b) && word(&p,end,".") && number(&p,end,&c))
            v->lavc=(a&255)<<16|(b&255)<<8|(c&255);
    }
    else if (word(&p,end,"ffmpeg")) v->lavc=4600;
}

static bool is(const m4v_t *v, const char *name) { return !memcmp(&v->fourcc,name,4); }

RARE void known_mistakes(m4v_t *v)
{
    int divx=v->divx, build=v->build, xvid=v->xvid, lavc=v->lavc;
    if (divx<0 && xvid<0 && lavc<0)
    {
        if (is(v,"XVID") || is(v,"XVIX") || is(v,"RMP4")) xvid=0;
        else if (is(v,"DIVX") && !v->control) divx=400;
    }
    if (xvid>=0) divx=build=-1;
    v->unnamed_xvid=!xvid && v->xvid<0;
    if (!v->ilace_tried) v->ilace_bug=is(v,"XVIX");
    v->qpel_bug=(divx>=500 && build<1814) || (xvid>=0 && xvid<=1);
    v->qpel_bug2=divx>502 && build<1814;
    v->edge_bug=(xvid>=0 && xvid<=12) || (divx>=0 && divx<500) || (lavc>=0 && lavc<4670);
    v->dc_bug=(xvid>=0 && xvid<=32) || (lavc>=0 && lavc<=4712);
    v->direct_bug=divx>=0 || (lavc>=0 && lavc<4655);
    v->field_bug=divx>=0;
    v->edge_w=v->edge_bug ? v->w : v->mbw*16;
    v->edge_h=v->edge_bug ? v->h : v->mbh*16;
}

// Pictures

typedef enum { LOST, CODED, EMPTY, UNSUPPORTED } found_t;

static int near_unit(int64_t t, int unit) { return (int)((t+unit/2)/unit); }

// Some files carry a clock in the header of the layer that is not the one of
// their pictures. Then the bits after the time tell its width.
RARE void find_time_bits(m4v_t *v)
{
    for (unsigned n=1;n<17;n++)
    {
        bits_t b=v->b;
        bits_get(&b,n);
        // marker, coded, for some the rounding, and three bits that are rarely set
        if (v->type==1 || (v->type==3 && v->gmc) ? (bits_get(&b,6)&0x37)==0x30 : bits_get(&b,5)==0x18)
        {
            v->time_bits=n;
            return;
        }
    }
}

// type and the times; the rest follows for coded pictures
RARE found_t picture_header(m4v_t *v, bool pass_b)
{
    bits_t *b=&v->b;
    v->type=bits_get(b,2);
    unsigned seconds=0;
    while (bits_one(b)) if (++seconds>3600) return LOST;
    bits_one(b);
    bits_t probe=*b;
    bits_get(&probe,v->time_bits);
    if (!bits_one(&probe)) find_time_bits(v);
    unsigned ticks=bits_get(b,v->time_bits);
    if (v->type!=2)
    {
        int64_t last=v->time;
        v->last_base=v->time_base;
        v->time_base+=seconds;
        v->time=(int64_t)v->time_base*v->resolution+ticks;
        int64_t trd=v->time-last;
        v->trd=trd>0 && trd<1<<24 ? (int)trd : 0;
    }
    else
    {
        int64_t at=(int64_t)(v->last_base+seconds)*v->resolution+ticks, trb=v->trd-(v->time-at);
        if (trb<=0 || trb>=v->trd) v->trb=0;
        else
        {
            v->trb=trb;
            if (!v->field_unit) v->field_unit=v->trb;
            int64_t from=v->time-v->trd;
            int base=near_unit(from%v->field_unit,v->field_unit);
            from-=from%v->field_unit;
            v->field_trd=2*(near_unit(v->time-from,v->field_unit)-base);
            v->field_trb=2*(near_unit(at-from,v->field_unit)-base);
            if (v->field_trd<=v->field_trb || v->field_trb<=1) { v->field_trb=2; v->field_trd=4; }
        }
    }
    bits_one(b);
    if (!bits_one(b)) return EMPTY;
    if (v->type==2 && (pass_b || v->refs<2)) return CODED;
    if (v->new_pred)
    {
        unsigned n=v->time_bits+3>15 ? 15 : v->time_bits+3;
        bits_get(b,n);
        if (bits_one(b)) bits_get(b,n);
        bits_one(b);
    }
    v->rounding=(v->type==1 || (v->type==3 && v->gmc)) && bits_one(b);
    unsigned skip=v->cost_i+(v->type ? v->cost_p : 0)+(v->type==2 ? v->cost_b : 0);
    for (;skip>16;skip-=16) bits_get(b,16);
    if (skip) bits_get(b,skip);
    static const uint8_t threshold[8]={99,13,15,17,19,21,23,0};
    v->threshold=threshold[bits_get(b,3)];
    v->alternate=false;
    if (v->interlaced)
    {
        v->top_first=bits_one(b);
        v->alternate=bits_one(b);
    }
    v->scan=v->alternate ? m4v_down : m4v_zigzag;
    if (v->type==3)
    {
        if (!v->gmc) return UNSUPPORTED;
        if (!get_trajectory(v)) return LOST;
    }
    unsigned qp=bits_get(b,v->quant_bits);
    v->qp=qp>31 ? 31 : qp;
    v->fcode=v->bcode=1;
    if (v->type) v->fcode=bits_get(b,3);
    if (v->type==2) v->bcode=bits_get(b,3);
    return !qp || !v->fcode || !v->bcode || bits_over(b) ? LOST : CODED;
}

RARE void direct_tables(m4v_t *v)
{
    unsigned f=0, fr=0, b=0, br=0, trd=v->trd, back=v->trd-v->trb;
    for (unsigned i=0;i<128;i++)
    {
        v->scale_f[i]=f;
        v->scale_b[i]=b;
        if ((fr+=v->trb)>=trd) { fr-=trd; f++; }
        if ((br+=back)>=trd) { br-=trd; b++; }
    }
}

// H.263 picture header after its start code
RARE found_t short_header(m4v_t *v)
{
    static const uint16_t sizes[8][2]={{0,0},{128,96},{176,144},{352,288},{704,576}};
    bits_t *b=&v->b;
    if (bits_get(b,16) || bits_get(b,6)!=32) return LOST;
    bits_get(b,8);
    if (bits_get(b,2)!=2) return LOST;
    bits_get(b,3);
    unsigned format=bits_get(b,3), w, h, options;
    bool annex_d=false, plus=format==7;
    v->rounding=0;
    if (!plus)
    {
        v->type=bits_one(b);
        options=bits_get(b,4);
        annex_d=options&8;
        if (options&7) return UNSUPPORTED; // arithmetic coding, overlapping, PB
        w=sizes[format][0];
        h=sizes[format][1];
        v->qp=bits_get(b,5);
        if (bits_one(b)) bits_get(b,2);
    }
    else
    {
        unsigned update=bits_get(b,3);
        if (update==1)
        {
            format=bits_get(b,3);
            options=bits_get(b,15);
            v->plus_clock=options>>14;
            v->plus_format=format;
            v->plus_slices=options>>8&1;
            // Every other option but slices, these only in plain order
            v->plus_bad=(options>>4&0x3ef)!=0;
        }
        else if (update || !v->plus_format) return UNSUPPORTED;
        format=v->plus_format;
        unsigned kind=bits_get(b,9);
        v->type=kind>>6;
        v->rounding=kind>>3&1;
        if (v->type>1 || v->plus_bad || kind&0x30) return UNSUPPORTED;
        if (bits_one(b)) bits_get(b,2);
        w=v->w;
        h=v->h;
        if (format==6)
        {
            if (update)
            {
                unsigned aspect=bits_get(b,4);
                w=(bits_get(b,9)+1)*4;
                bits_one(b);
                h=bits_get(b,9)*4;
                if (aspect==15) bits_get(b,16);
            }
        }
        else { w=sizes[format][0]; h=sizes[format][1]; }
        if (v->plus_clock)
        {
            if (update) bits_get(b,8);
            bits_get(b,2);
        }
        if (v->plus_slices && bits_get(b,2)) return UNSUPPORTED;
        v->qp=bits_get(b,5);
    }
    while (bits_one(b)) { bits_get(b,8); if (bits_over(b)) return LOST; }
    if (!v->qp || bits_over(b)) return LOST;
    if (!m4v_allocate(v,w,h)) return UNSUPPORTED;
    v->long_vectors=annex_d;
    if ((v->slices=plus && v->plus_slices))
    {
        bits_one(b);
        get_first(v,b);
        bits_one(b);
    }
    v->fcode=1;
    v->threshold=0;
    v->scan=m4v_zigzag;
    v->edge_w=v->mbw*16;
    v->edge_h=v->mbh*16;
    return CODED;
}

APART m4v_t *movie_m4v_open(m4v_kind_t kind, uint32_t fourcc, const uint8_t *extra, unsigned bytes,
                      unsigned w, unsigned h)
{
    if (!w || !h || w>1024 || h>1024) return NULL;
    m4v_t *v=calloc(1,sizeof(*v));
    if (!v) return NULL;
    v->kind=kind;
    v->fourcc=fourcc;
    v->want_w=w;
    v->want_h=h;
    v->divx=v->build=v->xvid=v->lavc=-1;
    make_tables(v);
    if (kind==M4V_DIV3 && !div3_open(v)) goto bad;
    if (kind==M4V_MPEG4 && bytes>4)
    {
        // The stream header may stand in front of the file instead of in it.
        uint8_t *copy=malloc(bytes+M4V_PAD);
        if (!copy) goto bad;
        memcpy(copy,extra,bytes);
        movie_m4v_feed(v,copy,bytes);
        m4v_image_t none;
        m4v_step_t r=movie_m4v_step(v,false,&none);
        free(copy);
        v->len=v->at=0;
        v->spare=v->refs=0;
        v->waiting=false;
        if (r==M4V_BAD) goto bad;
    }
    return v;
bad:
    movie_m4v_close(v);
    return NULL;
}

APART void movie_m4v_close(m4v_t *v)
{
    if (!v) return;
    if (v->div3) div3_close(v);
    for (unsigned i=0;i<3;i++) free(v->memory[i]);
    free(v->mbtype);
    free(v->mvs);
    free(v->field_mvs);
    free(v->field_select);
    free(v->above);
    free(v->queue);
    free(v->part);
    free(v->reverse[0]);
    free(v->reverse[1]);
    free(v);
}

APART void movie_m4v_reset(m4v_t *v)
{
    v->refs=v->spare=0;
    v->waiting=false;
    v->at=v->len=0;
}

unsigned movie_m4v_delay(const m4v_t *v) { return v->kind==M4V_MPEG4 && !v->short_header; }

void movie_m4v_feed(m4v_t *v, uint8_t *data, unsigned len)
{
    memset(data+len,0,M4V_PAD);
    v->data=data;
    v->len=len;
    v->at=0;
    v->in_chunk=0;
    v->fresh=true;
}

static void show(const m4v_t *v, const uint8_t *pic, m4v_image_t *out)
{
    out->planes[0]=pic;
    out->planes[1]=pic+v->stride*v->rows;
    out->planes[2]=out->planes[1]+m4v_second_chroma(v);
    out->stride=v->stride;
}

// A new reference is ready: show the one before. false: none was waiting
static bool advance(m4v_t *v, bool decoded, m4v_image_t *out)
{
    bool ready=v->waiting;
    if (ready && !v->blank && v->refs) show(v,v->pic[v->newest],out);
    v->waiting=true;
    v->blank=!decoded;
    if (decoded)
    {
        v->newest^=1;
        if (v->refs<2) v->refs++;
    }
    return ready;
}

// One picture of the MPEG-4 stream at the start code before v->b
static m4v_step_t mpeg4_picture(m4v_t *v, bool pass_b, m4v_image_t *out)
{
    found_t f=picture_header(v,pass_b);
    if (f==UNSUPPORTED && !v->refs) return M4V_BAD;
    if (v->type==2 && f==CODED)
    {
        if (pass_b || !v->trb || v->refs<2 || !m4v_begin(v,true))
        {
            // Pictures in front of the first reference after a jump: hold that.
            if (v->refs==1) show(v,v->pic[v->newest],out);
            return M4V_PICTURE;
        }
        direct_tables(v);
        picture_data(v);
        show(v,v->pic[2],out);
        return M4V_PICTURE;
    }
    if (f==EMPTY)
    {
        // The rest of a packed pair, or a picture like the one before
        if (v->in_chunk>1) return M4V_MORE;
        if (v->spare) { v->spare--; return M4V_MORE; }
    }
    if (f!=CODED || (v->type && !v->refs))
    {
        if (v->type==2)
        {
            if (v->refs) show(v,v->pic[v->newest^(v->refs>1)],out);
            return M4V_PICTURE;
        }
        // Nothing new: the last reference stays for one more picture.
        bool blank=!v->refs;
        if (!v->waiting) { v->waiting=true; v->blank=blank; return M4V_MORE; }
        if (!blank) show(v,v->pic[v->newest],out);
        return M4V_PICTURE;
    }
    if (!m4v_begin(v,false)) return M4V_BAD;
    if (v->type && v->interlaced && v->unnamed_xvid && !v->ilace_tried)
    {
        // The first interlacing Xvid versions wrote one bit more and left no
        // version number: what loses its place in one reading may fit the other.
        bits_t start=v->b;
        unsigned qp=v->qp, lost=v->lost;
        picture_data(v);
        if (v->lost!=lost)
        {
            for (int i=0;i<2 && v->lost!=lost;i++)
            {
                v->ilace_bug=!v->ilace_bug;
                v->b=start;
                v->qp=qp;
                v->lost=lost;
                m4v_begin(v,false);
                picture_data(v);
                if (!i) v->ilace_tried=v->lost==lost;
            }
        }
    }
    else picture_data(v);
    return advance(v,true,out) ? M4V_PICTURE : M4V_MORE;
}

static m4v_step_t single_picture(m4v_t *v, m4v_image_t *out)
{
    // No B pictures: each packet is shown at once.
    if (!v->fresh) return M4V_MORE;
    v->fresh=false;
    v->at=v->len;
    if (v->len>4)
    {
        found_t f=CODED;
        bits_open(&v->b,v->data,v->data,v->data+v->len);
        if (v->div3) f=div3_header(v) ? CODED : LOST;
        else f=short_header(v);
        if (f==UNSUPPORTED && !v->refs) return M4V_BAD;
        if (f==CODED && (!v->type || v->refs))
        {
            if (!m4v_begin(v,false)) return M4V_BAD;
            if (v->div3) div3_data(v);
            else short_picture_data(v);
            v->newest^=1;
            if (v->refs<2) v->refs++;
        }
    }
    if (v->refs) show(v,v->pic[v->newest],out);
    return M4V_PICTURE;
}

m4v_step_t movie_m4v_step(m4v_t *v, bool pass_b, m4v_image_t *out)
{
    memset(out,0,sizeof(*out));
    if (v->kind==M4V_MPEG4 && v->fresh && v->len>4 && !v->data[0] && !v->data[1] && (v->data[2]&0xfc)==0x80)
        v->short_header=true;
    if (v->kind!=M4V_MPEG4 || v->short_header)
    {
        v->short_header=v->kind!=M4V_DIV3;
        return single_picture(v,out);
    }
    const uint8_t *data=v->data;
    while (v->at+4<=v->len)
    {
        const uint8_t *p=data+v->at;
        if (p[2]>1) { v->at+=3; continue; }
        if (p[0] || p[1] || p[2]!=1) { v->at++; continue; }
        unsigned code=p[3];
        v->at+=4;
        bits_open(&v->b,data+v->at,data,data+v->len);
        if (code>=0x20 && code<=0x2f)
        {
            // A damaged header later on: keep what the first one said.
            enum { FROM=offsetof(m4v_t,resolution), TO=offsetof(m4v_t,divx) };
            uint8_t before[TO-FROM];
            memcpy(before,(uint8_t *)v+FROM,sizeof(before));
            bool had=v->ready;
            if (!sequence_header(v))
            {
                if (!had) return M4V_BAD;
                memcpy((uint8_t *)v+FROM,before,sizeof(before));
            }
            known_mistakes(v);
        }
        else if (code==0xb2)
        {
            encoder_name(v,data+v->at,data+v->len);
            if (v->ready) known_mistakes(v);
        }
        else if (code==0xb3)
        {
            unsigned hours=bits_get(&v->b,5), minutes=bits_get(&v->b,6);
            bits_one(&v->b);
            v->time_base=bits_get(&v->b,6)+60*(minutes+60*hours);
        }
        else if (code==0xb6 && v->ready)
        {
            v->fresh=false;
            if (v->in_chunk++ && v->spare<8) v->spare++;
            m4v_step_t r=mpeg4_picture(v,pass_b,out);
            unsigned at=bits_at(&v->b)/8;
            if (at>v->at && at<=v->len) v->at=at;
            if (r!=M4V_MORE) return r;
        }
    }
    v->at=v->len;
    if (v->fresh && v->ready)
    {
        // An empty packet, or one with only a stray byte: no change
        v->fresh=false;
        if (v->spare) { v->spare--; return M4V_MORE; }
        if (v->len<8 && v->waiting)
        {
            if (v->refs && !v->blank) show(v,v->pic[v->newest],out);
            return M4V_PICTURE;
        }
    }
    return M4V_MORE;
}

APART bool movie_m4v_last(m4v_t *v, m4v_image_t *out)
{
    memset(out,0,sizeof(*out));
    if (!v->waiting) return false;
    v->waiting=false;
    if (v->refs && !v->blank) show(v,v->pic[v->newest],out);
    return true;
}

// The start of a packet is enough to tell a key picture.
APART bool movie_m4v_key(m4v_kind_t kind, const uint8_t *data, unsigned len)
{
    if (kind==M4V_DIV3) return len && data[0]<0x40;
    if (len>4 && !data[0] && !data[1] && (data[2]&0xfc)==0x80) return !(data[4]&2);
    if (kind==M4V_H263) return false;
    for (unsigned i=0;i+4<len;i++)
    {
        if (data[i] || data[i+1] || data[i+2]!=1) continue;
        unsigned code=data[i+3];
        if (code==0xb6) return data[i+4]<0x40;
        if (code<0x30 || code==0xb0 || code==0xb3) return true;
    }
    return false;
}
