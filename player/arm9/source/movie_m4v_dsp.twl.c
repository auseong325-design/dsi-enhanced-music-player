// Pixels of the MPEG-4 decoder: inverse transform, motion compensation, and
// the macroblocks out of the queue. The code of an ordinary picture stands
// together and just fits in the 8 KiB cache; the rare parts are at the end.
// Every function has a plain C form. Results are the same bit for bit.
#include "movie_m4v_int.h"
#include <string.h>

#define ONES 0x01010101u
#define LOW7 0x7f7f7f7fu
#define EVEN 0x00ff00ffu

// 8x8 inverse DCT with 14 bit constants: rows with 11 fraction bits off,
// then columns with 20. Broken data may overflow the unsigned sums. cos(n*pi/16)*sqrt(2)*2^14
enum { W1=22725, W2=21407, W3=19266, W4=16383, W5=12873, W6=8867, W7=4520 };
enum { HALF=32 }; // times W4 the rounding of the columns; the first row carries it

static void idct_any(uint8_t *d, unsigned ds, int16_t *b, unsigned rows);
uint32_t m4v_clipped(uint32_t p, uint32_t even, uint32_t odd);
static void average(uint8_t *dst, const uint8_t *src);

INLINE unsigned clip(int v) { return (unsigned)v>255 ? (unsigned)~(v>>31)&255 : (unsigned)v; }

// Two differences in one word, as their sum: the pixels of a word take the
// even and the odd ones with one addition each.
INLINE uint32_t two(int a, int b) { return (uint32_t)a+((uint32_t)b<<16); }

uint32_t m4v_clipped(uint32_t p, uint32_t even, uint32_t odd)
{
    int a=(int16_t)even, c=(int)(even-(uint32_t)a)>>16;
    int b=(int16_t)odd, d=(int)(odd-(uint32_t)b)>>16;
    return clip((int)(p&255)+a)|clip((int)(p>>8&255)+b)<<8|
           clip((int)(p>>16&255)+c)<<16|clip((int)(p>>24)+d)<<24;
}
INLINE uint32_t add_four(uint32_t p, uint32_t even, uint32_t odd)
{
    uint32_t e=(p&EVEN)+even, o=((p>>8)&EVEN)+odd;
    // A sum outside of 0..255 leaves bits above its byte.
    if (__builtin_expect(((e|o)&~EVEN)!=0,0)) return m4v_clipped(p,even,odd);
    return e|o<<8;
}

#ifdef __arm__
// The same for ds 16. The rows go to the stack with x and y exchanged, so
// that a row there is a column: two words when the last four rows are zero.
// The stack is not used below its pointer: interrupts share it.
//   r8 W1 W2, r9 W3 W4, r10 W5 W6, r11 W7
//   few:  r2 x0 x1, r3 x2 x3; then r0 even part, r6 and r7 products of x2,
//         r3 -x3; r4 and r5 sums; r1, lr free
//   many: r0 r6 r7 lr even parts, r2 x1 x3, r4 x5 x7; r3 and r5 sums; r1 free
void m4v_idct16(uint8_t *dst, int16_t *block, unsigned rows);
void m4v_wide16(uint8_t *dst, int16_t *block, unsigned one);
void m4v_flat16(uint8_t *dst, int dc);
__asm__(
"   .syntax unified\n"
"   .arm\n"
"   .text\n"
"   .macro m4v_few\n"
"   smulbt  r0, r2, r9\n"
"   smulbt  r6, r3, r8\n"
"   smulbt  r7, r3, r10\n"
"   .endm\n"
"   .macro m4v_minus\n"
"   mov     r3, r3, asr #16\n"
"   rsb     r3, r3, #0\n"
"   .endm\n"
"   .macro m4v_many\n"
"   smulbt  r0, r2, r9\n"
"   smulbt  r1, r4, r9\n"
"   smulbt  r7, r3, r8\n"
"   smlabt  r7, r5, r10, r7\n"
"   sub     r6, r0, r1\n"
"   add     r0, r0, r1\n"
"   smulbt  lr, r3, r10\n"
"   smulbt  r1, r5, r8\n"
"   mov     r2, r2, lsr #16\n"
"   mov     r3, r3, lsr #16\n"
"   sub     lr, lr, r1\n"
"   orr     r2, r2, r3, lsl #16\n"
"   mov     r4, r4, lsr #16\n"
"   mov     r5, r5, lsr #16\n"
"   orr     r4, r4, r5, lsl #16\n"
"   .endm\n"
"   .macro m4v_odd0\n"
"   smulbb  r5, r2, r8\n"
"   smlatb  r5, r2, r9, r5\n"
"   smlabb  r5, r4, r10, r5\n"
"   smlatb  r5, r4, r11, r5\n"
"   .endm\n"
"   .macro m4v_odd1\n"
"   smultb  r1, r2, r11\n"
"   smlabb  r1, r4, r8, r1\n"
"   smlatb  r1, r4, r10, r1\n"
"   smulbb  r5, r2, r9\n"
"   .endm\n"
"   .macro m4v_odd2\n"
"   smulbb  r5, r2, r10\n"
"   smlabb  r5, r4, r11, r5\n"
"   smlatb  r5, r4, r9, r5\n"
"   smultb  r1, r2, r8\n"
"   .endm\n"
"   .macro m4v_odd3\n"
"   smultb  r1, r2, r10\n"
"   smlatb  r1, r4, r8, r1\n"
"   smulbb  r5, r2, r11\n"
"   smlabb  r5, r4, r9, r5\n"
"   .endm\n"
// Two results of a row: the halves of r12 wait for them 16 bytes apart.
"   .macro m4v_keep at, t, a, b\n"
"   add     \\t, \\a, \\b\n"
"   sub     \\a, \\a, \\b\n"
"   mov     \\t, \\t, asr #11\n"
"   strh    \\t, [r12, #16*\\at]\n"
"   mov     \\a, \\a, asr #11\n"
"   strh    \\a, [r12, #112-16*\\at]\n"
"   .endm\n"
// Two pixels of a column
"   .macro m4v_few_out at, op, x, k1, h, k2\n"
"   ldrb    r1, [r12, #16*\\at]\n"
"   smultb  r5, r2, \\k1\n"
"   smla\\h\\()b r5, r3, \\k2, r5\n"
"   \\op     r4, r0, \\x\n"
"   add     lr, r4, r5\n"
"   sub     r4, r4, r5\n"
"   ldrb    r5, [r12, #112-16*\\at]\n"
"   add     r1, r1, lr, asr #20\n"
"   cmp     r1, #255\n"
"   mvnhi   r1, r1, asr #31\n"
"   add     r5, r5, r4, asr #20\n"
"   strb    r1, [r12, #16*\\at]\n"
"   cmp     r5, #255\n"
"   mvnhi   r5, r5, asr #31\n"
"   strb    r5, [r12, #112-16*\\at]\n"
"   .endm\n"
"   .macro m4v_many_out at\n"
"   add     r1, r3, r5\n"
"   sub     r3, r3, r5\n"
"   ldrb    r5, [r12, #16*\\at]\n"
"   add     r1, r5, r1, asr #20\n"
"   ldrb    r5, [r12, #112-16*\\at]\n"
"   cmp     r1, #255\n"
"   mvnhi   r1, r1, asr #31\n"
"   strb    r1, [r12, #16*\\at]\n"
"   add     r5, r5, r3, asr #20\n"
"   cmp     r5, #255\n"
"   mvnhi   r5, r5, asr #31\n"
"   strb    r5, [r12, #112-16*\\at]\n"
"   .endm\n"
"   .align  2\n"
"   .global m4v_idct16\n"
"   .type   m4v_idct16, %function\n"
"m4v_idct16:\n"
"   stmfd   sp!, {r4-r11, lr}\n"
"   bl      m4v_idct_rows\n"
"   ldr     r0, [sp, #136]\n"
"   ldr     r12, [sp, #128]\n"
"   tst     r0, #0xf0\n"
"   bne     2f\n"
"1: ldr     r3, [sp, #4]\n"
"   ldr     r2, [sp], #16\n"
"   m4v_few\n"
"   m4v_few_out 0, add, r6, r8, t, r9\n"
"   m4v_minus\n"
"   m4v_few_out 1, add, r7, r9, b, r11\n"
"   m4v_few_out 2, sub, r7, r10, b, r8\n"
"   m4v_few_out 3, sub, r6, r11, b, r10\n"
"   add     r12, r12, #1\n"
"   tst     r12, #7\n"
"   bne     1b\n"
"   add     sp, sp, #24\n"
"   ldmfd   sp!, {r4-r11, pc}\n"
"2: ldmfd   sp!, {r2-r5}\n"
"   m4v_many\n"
"   m4v_odd0\n"
"   add     r3, r0, r7\n"
"   m4v_many_out 0\n"
"   m4v_odd1\n"
"   add     r3, r6, lr\n"
"   sub     r5, r5, r1\n"
"   m4v_many_out 1\n"
"   m4v_odd2\n"
"   sub     r3, r6, lr\n"
"   sub     r5, r5, r1\n"
"   m4v_many_out 2\n"
"   m4v_odd3\n"
"   sub     r3, r0, r7\n"
"   sub     r5, r5, r1\n"
"   m4v_many_out 3\n"
"   add     r12, r12, #1\n"
"   tst     r12, #7\n"
"   bne     2b\n"
"   add     sp, sp, #24\n"
"   ldmfd   sp!, {r4-r11, pc}\n"
"   .size   m4v_idct16, .-m4v_idct16\n"
"   .align  2\n"
"m4v_weights:\n"
"   .short  22725, 21407, 19266, 16383, 12873, 8867, 4520, 0\n"
// The rows. Afterwards 128 bytes on the stack, then dst, block, rows, the
// rows to come, a spare word and lr.
"   .type   m4v_idct_rows, %function\n"
"m4v_idct_rows:\n"
"   mov     r4, #32\n"
"   mov     r5, #0\n"
"   mov     r6, #0\n"
"   mov     r7, #0\n"
"   stmfd   sp!, {r0-r3, r12, lr}\n"
"   .rept   8\n"
"   stmfd   sp!, {r4-r7}\n"
"   .endr\n"
"   adr     r12, m4v_weights\n"
"   ldmia   r12, {r8-r11}\n"
"   mov     r12, sp\n"
"1: movs    r2, r2, lsr #1\n"
"   str     r2, [sp, #140]\n"
"   addcc   r1, r1, #16\n"
"   bcc     4f\n"
"   ldmia   r1, {r2-r5}\n"
"   mov     r0, #0\n"
"   str     r0, [r1], #4\n"
"   str     r0, [r1], #4\n"
"   str     r0, [r1], #4\n"
"   str     r0, [r1], #4\n"
"   orrs    lr, r4, r5\n"
"   bne     3f\n"
"   orrs    lr, r3, r2, lsr #16\n"
"   beq     2f\n"
"   m4v_few\n"
"   add     r0, r0, #1024\n"
"   cmp     r12, sp\n"
"   addeq   r0, r0, #65536\n"
"   smultb  r5, r2, r8\n"
"   smlatb  r5, r3, r9, r5\n"
"   add     r4, r0, r6\n"
"   m4v_keep 0, lr, r4, r5\n"
"   m4v_minus\n"
"   smultb  r5, r2, r9\n"
"   smlabb  r5, r3, r11, r5\n"
"   add     r4, r0, r7\n"
"   m4v_keep 1, lr, r4, r5\n"
"   smultb  r5, r2, r10\n"
"   smlabb  r5, r3, r8, r5\n"
"   sub     r4, r0, r7\n"
"   m4v_keep 2, lr, r4, r5\n"
"   smultb  r5, r2, r11\n"
"   smlabb  r5, r3, r10, r5\n"
"   sub     r4, r0, r6\n"
"   m4v_keep 3, lr, r4, r5\n"
"4: ldr     r2, [sp, #140]\n"
"   add     r12, r12, #2\n"
"   cmp     r2, #0\n"
"   bne     1b\n"
"   ldr     pc, [sp, #148]\n"
"2: mov     r2, r2, lsl #3\n" // only x0
"   cmp     r12, sp\n"
"   addeq   r2, r2, #32\n"
"   strh    r2, [r12]\n"
"   strh    r2, [r12, #16]\n"
"   strh    r2, [r12, #32]\n"
"   strh    r2, [r12, #48]\n"
"   strh    r2, [r12, #64]\n"
"   strh    r2, [r12, #80]\n"
"   strh    r2, [r12, #96]\n"
"   strh    r2, [r12, #112]\n"
"   b       4b\n"
"3: str     r1, [sp, #144]\n"
"   m4v_many\n"
"   add     r0, r0, #1024\n"
"   add     r6, r6, #1024\n"
"   cmp     r12, sp\n"
"   addeq   r0, r0, #65536\n"
"   addeq   r6, r6, #65536\n"
"   m4v_odd0\n"
"   add     r3, r0, r7\n"
"   m4v_keep 0, r1, r3, r5\n"
"   m4v_odd1\n"
"   add     r3, r6, lr\n"
"   sub     r5, r5, r1\n"
"   m4v_keep 1, r1, r3, r5\n"
"   m4v_odd2\n"
"   sub     r3, r6, lr\n"
"   sub     r5, r5, r1\n"
"   m4v_keep 2, r1, r3, r5\n"
"   m4v_odd3\n"
"   sub     r3, r0, r7\n"
"   sub     r5, r5, r1\n"
"   m4v_keep 3, r1, r3, r5\n"
"   ldr     r1, [sp, #144]\n"
"   b       4b\n"
// The same eight or, for only a DC, the one difference in all rows: r4 to r7
// hold them for the even and odd pixels of both words.
"   .macro m4v_two to, x, y\n"
"   ldrsh   r0, [sp, #16*\\x]\n"
"   ldrsh   r1, [sp, #16*\\y]\n"
"   smulbt  r0, r0, r9\n"
"   smulbt  r1, r1, r9\n"
"   mov     r0, r0, asr #20\n"
"   mov     r1, r1, asr #20\n"
"   add     \\to, r0, r1, lsl #16\n"
"   .endm\n"
"   .align  2\n"
"   .global m4v_wide16\n"
"   .type   m4v_wide16, %function\n"
"m4v_wide16:\n"
"   stmfd   sp!, {r4-r11, lr}\n"
"   bl      m4v_idct_rows\n"
"   m4v_two r4, 0, 2\n"
"   m4v_two r5, 1, 3\n"
"   m4v_two r6, 4, 6\n"
"   m4v_two r7, 5, 7\n"
"   ldr     r8, [sp, #128]\n"
"   add     sp, sp, #152\n"
"1: ldr     r9, 5f\n"
"   add     r10, r8, #128\n"
"2: ldr     r0, [r8]\n"
"   ldr     r11, [r8, #4]\n"
"   and     r2, r9, r0\n"
"   and     r3, r9, r0, lsr #8\n"
"   add     r2, r2, r4\n"
"   add     r3, r3, r5\n"
"   orr     r1, r2, r3\n"
"   tst     r1, r9, lsl #8\n" // outside of 0..255
"   orr     r1, r2, r3, lsl #8\n"
"   bne     3f\n"
"6: str     r1, [r8]\n"
"   and     r2, r9, r11\n"
"   and     r3, r9, r11, lsr #8\n"
"   add     r2, r2, r6\n"
"   add     r3, r3, r7\n"
"   orr     r1, r2, r3\n"
"   tst     r1, r9, lsl #8\n"
"   orr     r1, r2, r3, lsl #8\n"
"   bne     4f\n"
"7: str     r1, [r8, #4]\n"
"   add     r8, r8, #16\n"
"   cmp     r8, r10\n"
"   bne     2b\n"
"   ldmfd   sp!, {r4-r11, pc}\n"
"3: mov     r1, r4\n"
"   mov     r2, r5\n"
"   bl      m4v_clipped\n"
"   mov     r1, r0\n"
"   b       6b\n"
"4: mov     r0, r11\n"
"   mov     r1, r6\n"
"   mov     r2, r7\n"
"   bl      m4v_clipped\n"
"   mov     r1, r0\n"
"   b       7b\n"
"5: .word   0x00ff00ff\n"
"   .size   m4v_wide16, .-m4v_wide16\n"
"   .global m4v_flat16\n"
"   .type   m4v_flat16, %function\n"
"m4v_flat16:\n"
"   mov     r1, r1, lsl #19\n"
"   add     r1, r1, #0x200000\n"
"   mov     r1, r1, asr #16\n"
"   rsb     r1, r1, r1, lsl #14\n"
"   movs    r1, r1, asr #20\n"
"   bxeq    lr\n"
"   stmfd   sp!, {r4-r11, lr}\n"
"   mov     r8, r0\n"
"   add     r4, r1, r1, lsl #16\n"
"   mov     r5, r4\n"
"   mov     r6, r4\n"
"   mov     r7, r4\n"
"   b       1b\n"
"   .size   m4v_flat16, .-m4v_flat16\n"
"   .irp    name, m4v_few, m4v_minus, m4v_many, m4v_odd0, m4v_odd1, m4v_odd2, m4v_odd3, m4v_keep\n"
"   .purgem \\name\n"
"   .endr\n"
"   .irp    name, m4v_few_out, m4v_many_out, m4v_two\n"
"   .purgem \\name\n"
"   .endr\n"
);
#endif

// Add a transformed block to the prediction. rows: one bit for each row with
// coefficients. The block is all zero afterwards. d is aligned to 8 bytes.
static void idct(uint8_t *d, unsigned ds, int16_t *b, unsigned rows)
{
#ifdef __arm__
    if (ds==16)
    {
        if (rows==1) m4v_wide16(d,b,rows);
        else m4v_idct16(d,b,rows);
        return;
    }
#endif
    idct_any(d,ds,b,rows);
}

// Only a DC
static void idct_flat(uint8_t *d, unsigned ds, int dc)
{
#ifdef __arm__
    if (ds==16) { m4v_flat16(d,dc); return; }
#endif
    int t=(W4*(int16_t)(dc*8+HALF))>>20;
    for (unsigned y=0;y<8;y++,d+=ds)
    {
        word_t *o=(word_t *)d;
        o[0]=add_four(o[0],two(t,t),two(t,t));
        o[1]=add_four(o[1],two(t,t),two(t,t));
    }
}

typedef struct { word_t w[4]; } line_t;
typedef struct { word_t w[2]; } half_line_t;

NOINLINE void store_luma(uint8_t *y, unsigned stride, const uint8_t *src, unsigned rows)
{
    for (;rows--;y+=stride,src+=16) *(line_t *)y=*(const line_t *)src;
}

NOINLINE void store_chroma(uint8_t *u, uint8_t *v, unsigned stride, const uint8_t *src)
{
    for (unsigned i=0;i<8;i++,u+=stride,src+=16) *(half_line_t *)u=*(const half_line_t *)src;
    src-=128-8;
    for (unsigned i=0;i<8;i++,v+=stride,src+=16) *(half_line_t *)v=*(const half_line_t *)src;
}

typedef void move_t(uint8_t *dst, unsigned ds, const uint8_t *src, unsigned ss, unsigned h);
// (a+b+1)/2 or (a+b)/2 in each byte
INLINE uint32_t mean(uint32_t a, uint32_t b, bool down)
{
    uint32_t half=((a^b)>>1)&LOW7;
    return down ? (a&b)+half : (a|b)-half;
}

#define JOIN(a,b,off) ((off) ? (a)>>(8*(off))|(b)<<((32-8*(off))&31) : (a))
#define NEXT(a,b,off) ((off)==3 ? (b) : (a)>>(8*(off)+8)|(b)<<((24-8*(off))&31))

// Aligned loads only: this processor has no others. off: src&3
INLINE void move_rows(uint8_t *dst, unsigned ds, const uint8_t *src, unsigned ss, unsigned h,
                      unsigned words, unsigned half, bool down, unsigned off)
{
    uint32_t low[4], high[4];
    for (unsigned y=0;y<h+(half>>1);y++)
    {
        const word_t *s=(const word_t *)src;
        word_t *d=(word_t *)dst;
        uint32_t a=s[0];
        for (unsigned i=0;i<words;i++)
        {
            uint32_t b=off || (half&1) ? s[i+1] : 0;
            uint32_t p=JOIN(a,b,off);
            if (half==0) d[i]=p;
            else if (half==1) d[i]=mean(p,NEXT(a,b,off),down);
            else if (half==2)
            {
                if (y) d[i]=mean(low[i],p,down);
                low[i]=p;
            }
            else
            {
                uint32_t q=NEXT(a,b,off);
                uint32_t l=(p&(3*ONES))+(q&(3*ONES));
                uint32_t t=((p>>2)&(63*ONES))+((q>>2)&(63*ONES));
                if (y) d[i]=high[i]+t+(((low[i]+l+(down ? ONES : 2*ONES))>>2)&(15*ONES));
                low[i]=l;
                high[i]=t;
            }
            a=off || (half&1) ? b : s[i+1<words ? i+1 : i];
        }
        src+=ss;
        if (y || half<2) dst+=ds;
    }
}

#define MOVE(name,words,half,down) \
static void name(uint8_t *dst, unsigned ds, const uint8_t *src, unsigned ss, unsigned h) \
{ \
    unsigned off=(uintptr_t)src&3; \
    src-=off; \
    switch (off) \
    { \
        case 0: move_rows(dst,ds,src,ss,h,words,half,down,0); break; \
        case 1: move_rows(dst,ds,src,ss,h,words,half,down,1); break; \
        case 2: move_rows(dst,ds,src,ss,h,words,half,down,2); break; \
        default: move_rows(dst,ds,src,ss,h,words,half,down,3); \
    } \
}
MOVE(copy16,4,0,false)
MOVE(copy8,2,0,false)
MOVE(right8,2,1,false)
MOVE(below8,2,2,false)
MOVE(both8,2,3,false)
MOVE(right8_down,2,1,true)
MOVE(below8_down,2,2,true)
MOVE(both8_down,2,3,true)

// [rounding control][y half, x half]
static move_t *const half_moves[2][4]={
    {copy8,right8,below8,both8},{copy8,right8_down,below8_down,both8_down}
};

// Copy w x h samples at (x, y) of a plane, repeating its edges.
NOINLINE void copy_edges(uint8_t *dst, unsigned ds, const uint8_t *plane, unsigned stride, int x, int y,
                         unsigned step, unsigned w, unsigned h, unsigned pw, unsigned ph)
{
    int right=(int)pw-1, bottom=(int)ph-1, last=-1;
    // Samples before the picture, inside and behind it
    int before=x<0 ? -x : 0, inside;
    if (before>(int)w-1) before=w-1;
    inside=right-(x+before)+1;
    if (inside<1) inside=1;
    if (inside>(int)w-before) inside=w-before;
    int from=x+before;
    if (from<0) from=0;
    if (from>right) from=right;
    for (unsigned i=0;i<h;i++,y+=step,dst+=ds)
    {
        int at=y<0 ? 0 : y>bottom ? bottom : y;
        if (at==last)
        {
            for (unsigned j=0;j<w;j+=4) *(word_t *)(dst+j)=*(const word_t *)(dst+j-ds);
            continue;
        }
        last=at;
        const uint8_t *s=plane+(unsigned)at*stride+from;
        uint8_t *d=dst;
        if (inside==(int)w)
        {
            unsigned off=(uintptr_t)s&3;
            const word_t *t=(const word_t *)(s-off);
            uint32_t a=*t++;
            for (unsigned j=0;j<w;j+=4)
            {
                // Not one word more than the row has
                uint32_t b=j+4-off<w ? *t++ : 0;
                *(word_t *)(d+j)=off ? a>>(8*off)|b<<(32-8*off) : a;
                a=b;
            }
            continue;
        }
        unsigned p=*s;
        for (int n=before;n>0;n--) *d++=p;
        for (int n=inside;n>0;n--) *d++=p=*s++;
        for (int n=(int)w-before-inside;n>0;n--) *d++=p;
    }
}

// Motion compensation

static void quarter_block(const m4v_t *v, uint8_t *dst, unsigned ds, const uint8_t *plane, int x, int y,
                          unsigned n, unsigned first, unsigned step);
static void global_motion(const m4v_t *v, const uint8_t *ref, uint8_t *out);

static int four_chroma(int sum) // sum of four half sample vectors, to a half
{
    static const uint8_t round[16]={0,0,0,1,1,1,1,1,1,1,1,1,1,1,2,2};
    return round[sum&15]+((sum>>3)&~1);
}

// One block in half sample steps, 16 or 8 wide. step 2 takes every second row, from first.
NOINLINE void half_block(const m4v_t *v, uint8_t *dst, unsigned ds, const uint8_t *plane, unsigned stride,
                         int x, int y, unsigned wide, unsigned h, int pw, int ph, unsigned first, unsigned step)
{
    unsigned half=(x&1)|(y&1)<<1;
    x>>=1;
    y=(y>>1)*(int)step+(int)first;
    int right=wide+(half&1), down=(h-1+(half>>1))*step+1;
    const uint8_t *src=plane+y*(int)stride+x;
    uint8_t edge[17*20] __attribute__((aligned(4)));
    if (x<0 || y<0 || x+right>pw || y+down>ph)
    {
        // Also for a field the border is the first or last row of the picture.
        copy_edges(edge,20,plane,stride,x,y,step,wide+1,h+1,pw,ph);
        src=edge;
        stride=20;
        step=1;
    }
    stride*=step;
    if (wide==16 && !half) { copy16(dst,ds,src,stride,h); return; }
    half_moves[v->rounding][half](dst,ds,src,stride,h);
    if (wide==16) half_moves[v->rounding][half](dst+8,ds,src+8,stride,h);
}

static void chroma_blocks(const m4v_t *v, uint8_t *u, uint8_t *w, unsigned ds, const uint8_t *ref, int x, int y,
                          unsigned h, unsigned first, unsigned step)
{
    const uint8_t *plane=ref+v->stride*v->rows;
    half_block(v,u,ds,plane,v->stride/2,x,y,8,h,v->edge_w/2,v->edge_h/2,first,step);
    half_block(v,w,ds,plane+m4v_second_chroma(v),v->stride/2,x,y,8,h,v->edge_w/2,v->edge_h/2,first,step);
}

static int quarter_chroma(const m4v_t *v, int a)
{
    // Early encoders each had their own idea of this rounding.
    static const uint8_t up[8]={0,0,1,1,0,0,0,1};
    if (v->qpel_bug2) return m4v_floor2((a>>1)+up[a&7]);
    if (v->qpel_bug) return m4v_floor2(m4v_floor2(a));
    return m4v_floor2(a/2);
}

// The prediction of the whole macroblock into a 16 byte wide buffer
NOINLINE void predict(m4v_t *v, const uint8_t *ref, const motion_t *m, unsigned mode, uint8_t *out)
{
    int x=v->x*16, y=v->y*16, cx, cy;
    if (mode==MB_WARP) { global_motion(v,ref,out); return; }
    if (mode==MB_FIELD)
    {
        for (unsigned i=0;i<2;i++)
        {
            int mx=m->mv[i].x, my=m->mv[i].y;
            unsigned from=m->select[i];
            if (v->qpel)
            {
                quarter_block(v,out+16*i,32,ref,4*x+mx,2*y+my,8,from,2);
                quarter_block(v,out+16*i+8,32,ref,4*x+32+mx,2*y+my,8,from,2);
                cx=m4v_floor2(mx/2);
                cy=m4v_floor2(my>>1);
            }
            else
            {
                half_block(v,out+16*i,32,ref,v->stride,2*x+mx,y+my,16,8,v->edge_w,v->edge_h,from,2);
                cx=m4v_floor2(mx);
                cy=v->field_bug ? my>>1 : m4v_floor2(my);
            }
            chroma_blocks(v,out+256+16*i,out+264+16*i,32,ref,x+cx,y/2+cy,4,from,2);
        }
        return;
    }
    if (mode==MB_FOUR)
    {
        int sx=0, sy=0;
        for (unsigned i=0;i<4;i++)
        {
            int mx=m->mv[i].x, my=m->mv[i].y, bx=x+(i&1)*8, by=y+(i>>1)*8;
            uint8_t *d=out+(i&1)*8+(i>>1)*128;
            if (v->qpel)
            {
                quarter_block(v,d,16,ref,4*bx+mx,4*by+my,8,0,1);
                mx/=2;
                my/=2;
            }
            else half_block(v,d,16,ref,v->stride,2*bx+mx,2*by+my,8,8,v->edge_w,v->edge_h,0,1);
            sx+=mx;
            sy+=my;
        }
        cx=four_chroma(sx);
        cy=four_chroma(sy);
    }
    else
    {
        int mx=m->mv[0].x, my=m->mv[0].y;
        if (v->qpel)
        {
            quarter_block(v,out,16,ref,4*x+mx,4*y+my,16,0,1);
            cx=quarter_chroma(v,mx);
            cy=quarter_chroma(v,my);
        }
        else
        {
            half_block(v,out,16,ref,v->stride,2*x+mx,2*y+my,16,16,v->edge_w,v->edge_h,0,1);
            cx=m4v_floor2(mx);
            cy=m4v_floor2(my);
        }
    }
    chroma_blocks(v,out+256,out+264,16,ref,x+cx,y+cy,8,0,1);
}

void m4v_put(m4v_t *v, const uint8_t *from)
{
    uint8_t *u=v->cur+v->chroma_at;
    store_luma(v->cur+v->luma_at,v->stride,from,16);
    store_chroma(u,u+m4v_second_chroma(v),v->stride/2,from+256);
}

// The same straight into the picture, for a macroblock without coefficients
// and with one half sample vector
void m4v_copy(m4v_t *v, const uint8_t *ref, const motion_t *m)
{
    int x=v->x*16, y=v->y*16, mx=m->mv[0].x, my=m->mv[0].y;
    uint8_t *to=v->cur+v->luma_at, *u=v->cur+v->chroma_at;
    if ((mx|my)&1)
    {
        // Eight samples of a row at a time: that is slow in the main memory.
        uint8_t luma[256] __attribute__((aligned(8)));
        half_block(v,luma,16,ref,v->stride,2*x+mx,2*y+my,16,16,v->edge_w,v->edge_h,0,1);
        store_luma(to,v->stride,luma,16);
    }
    else half_block(v,to,v->stride,ref,v->stride,2*x+mx,2*y+my,16,16,v->edge_w,v->edge_h,0,1);
    chroma_blocks(v,u,u+m4v_second_chroma(v),v->stride/2,ref,x+m4v_floor2(mx),y+m4v_floor2(my),8,0,1);
}

// Coefficients from the queue into the prediction, and the macroblock into
// the picture. Writing to the main memory is slow, but it goes on by itself
// for some 12 words: a quarter of the luma follows each block.
static const uint32_t *build_blocks(m4v_t *v, const uint32_t *q, uint8_t *mb, int16_t *block,
                                    unsigned cbp, bool fields)
{
    uint8_t *y=v->cur+v->luma_at, *u=v->cur+v->chroma_at;
    for (unsigned n=0;n<6;n++)
    {
        if (n>1 && !fields) store_luma(y+(n-2)*4*v->stride,v->stride,mb+(n-2)*64,4);
        if (!(cbp&(32u>>n))) continue;
        uint8_t *to=mb+(n&1)*8;
        unsigned ds=16;
        if (n>3) to+=256;
        else if (fields) { to+=(n>>1)*16; ds=32; }
        else to+=(n>>1)*128;
        uint32_t e=*q++;
        if ((e&255)==LAST_ENTRY)
        {
            idct_flat(to,ds,(int)e>>16);
            continue;
        }
        unsigned rows=0;
        for (;;e=*q++)
        {
            unsigned at=e&63;
            block[at]=(int)e>>16;
            rows|=1u<<(at>>3);
            if (e&LAST_ENTRY) break;
        }
        idct(to,ds,block,rows);
    }
    if (fields) store_luma(y,v->stride,mb,16);
    store_chroma(u,u+m4v_second_chroma(v),v->stride/2,mb+256);
    return q;
}

NOINLINE void second_motion(m4v_t *v, const motion_t *m, unsigned mode, uint8_t *mb)
{
    uint8_t other[384] __attribute__((aligned(4)));
    predict(v,m4v_reference(v,true),m,mode,other);
    average(mb,other);
}

// Build the macroblocks that wait in the queue.
void m4v_flush(m4v_t *v)
{
    unsigned x=v->x, y=v->y;
    const uint32_t *q=v->queue;
    int16_t block[64] __attribute__((aligned(8)));
    memset(block,0,sizeof(block)); // and so the transform leaves it
    while (q<v->tail)
    {
        uint32_t job=*q++;
        unsigned mode=job>>JOB_MODE&7, cbp=job>>16&63;
        v->x=job&255;
        v->y=job>>8&255;
        m4v_find_place(v);
        const motion_t *m=(const motion_t *)q;
        unsigned words=mode==MB_FOUR ? 4 : mode==MB_FIELD ? 5 : 1;
        if (!cbp && mode==MB_INTER && !(job&JOB_BACKWARD))
        {
            motion_t half;
            q++;
            half.mv[0]=m->mv[0];
            if (!v->qpel) { m4v_copy(v,m4v_reference(v,false),&half); continue; }
            if (!((half.mv[0].x|half.mv[0].y)&3))
            {
                half.mv[0].x/=2;
                half.mv[0].y/=2;
                m4v_copy(v,m4v_reference(v,false),&half);
                continue;
            }
            q--;
        }
        uint8_t mb[384] __attribute__((aligned(8)));
        if (mode==MB_INTRA)
            for (unsigned i=0;i<24;i++) ((line_t *)mb)[i]=(line_t){{0}};
        else
        {
            predict(v,m4v_reference(v,!(job&JOB_FORWARD)),m,mode,mb);
            q+=words;
            if ((job&JOB_FORWARD) && (job&JOB_BACKWARD))
            {
                second_motion(v,(const motion_t *)q,mode,mb);
                q+=words;
            }
        }
        if (cbp) q=build_blocks(v,q,mb,block,cbp,job&JOB_FIELDS);
        else m4v_put(v,mb);
    }
    v->tail=v->queue;
    v->x=x;
    v->y=y;
    m4v_find_place(v);
}

// Rare parts

// The transform of any block, as plain as possible
// One row or column: eight sums, not yet shifted
static void butterfly(int *t, const int16_t *x, unsigned step, uint32_t round)
{
    int x0=x[0], x1=x[step], x2=x[2*step], x3=x[3*step];
    int x4=x[4*step], x5=x[5*step], x6=x[6*step], x7=x[7*step];
    uint32_t e0=(uint32_t)W4*x0+(uint32_t)W4*x4+round, e1=(uint32_t)W4*x0-(uint32_t)W4*x4+round;
    uint32_t f0=W2*x2+(uint32_t)W6*x6, f1=W6*x2-(uint32_t)W2*x6;
    uint32_t b0=(uint32_t)W1*x1+W3*x3+W5*x5+W7*x7, b1=(uint32_t)W3*x1-W7*x3-W1*x5-W5*x7;
    uint32_t b2=(uint32_t)W5*x1-W1*x3+W7*x5+W3*x7, b3=(uint32_t)W7*x1-W5*x3+W3*x5-W1*x7;
    t[0]=e0+f0+b0;
    t[7]=e0+f0-b0;
    t[1]=e1+f1+b1;
    t[6]=e1+f1-b1;
    t[2]=e1-f1+b2;
    t[5]=e1-f1-b2;
    t[3]=e0-f0+b3;
    t[4]=e0-f0-b3;
}

INLINE void idct_rows(int16_t *r, unsigned rows)
{
    unsigned half=HALF;
    for (; rows; rows>>=1, r+=8, half=0)
    {
        if (!(rows&1)) continue;
        const word_t *w=(const word_t *)r;
        uint32_t high=w[2]|w[3];
        if (!((uint16_t)r[1]|w[1]|high))
        {
            uint32_t dc=(uint16_t)(r[0]*8+half);
            dc|=dc<<16;
            word_t *o=(word_t *)r;
            o[0]=o[1]=o[2]=o[3]=dc;
            continue;
        }
        uint32_t a0=W4*r[0]+(1<<10)+(half<<11), a1=a0, a2=a0, a3=a0;
        a0+=W2*r[2];
        a1+=W6*r[2];
        a2-=W6*r[2];
        a3-=W2*r[2];
        uint32_t b0=W1*r[1]+W3*r[3], b1=W3*r[1]-W7*r[3];
        uint32_t b2=W5*r[1]-W1*r[3], b3=W7*r[1]-W5*r[3];
        if (high)
        {
            a0+=W4*r[4]+W6*r[6];
            a1-=W4*r[4]+W2*r[6];
            a2-=W4*r[4]-W2*r[6];
            a3+=W4*r[4]-W6*r[6];
            b0+=W5*r[5]+W7*r[7];
            b1-=W1*r[5]+W5*r[7];
            b2+=W7*r[5]+W3*r[7];
            b3+=W3*r[5]-W1*r[7];
        }
        r[0]=(int)(a0+b0)>>11;
        r[7]=(int)(a0-b0)>>11;
        r[1]=(int)(a1+b1)>>11;
        r[6]=(int)(a1-b1)>>11;
        r[2]=(int)(a2+b2)>>11;
        r[5]=(int)(a2-b2)>>11;
        r[3]=(int)(a3+b3)>>11;
        r[4]=(int)(a3-b3)>>11;
    }
}

APART NOINLINE void idct_any(uint8_t *d, unsigned ds, int16_t *b, unsigned rows)
{
    idct_rows(b,rows);
    if (!(rows&1)) for (unsigned x=0;x<8;x++) b[x]=HALF;
    for (unsigned x=0;x<8;x++,d++)
    {
        int t[8];
        butterfly(t,b+x,8,0);
        for (unsigned y=0;y<8;y++) d[y*ds]=clip(d[y*ds]+(t[y]>>20));
    }
    memset(b,0,128);
}

// The mean of two predictions
static void average(uint8_t *dst, const uint8_t *src)
{
    word_t *d=(word_t *)dst;
    const word_t *s=(const word_t *)src;
    for (unsigned i=0;i<96;i++) d[i]=mean(d[i],s[i],false);
}

// The filter -1 3 -6 20 20 -6 3 -1 for two pixels in the halves of a word.
// 128 is added to each result, which so stays above zero.
INLINE uint32_t taps(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f,
                     uint32_t g, uint32_t h, uint32_t round)
{
    uint32_t inner=5*(d+e), outer=b+g-2*(c+f);
    return ((4*inner+3*outer-(a+h)+round)>>5)&0x07ff07ff;
}
INLINE uint32_t join(uint32_t even, uint32_t odd)
{
    even-=0x00800080;
    odd-=0x00800080;
    if (__builtin_expect(((even|odd)&~EVEN)!=0,0)) return m4v_clipped(0,even,odd);
    return even|odd<<8;
}
#define ACROSS(a,b) ((a)>>16|(b)<<16)

// n+1 samples of a row are the source. Outside of these the filter sees them
// mirrored, never the rest of the picture. from has rows of 20 bytes and room
// for the mirrored end; side: 1 or 3 take the mean with the left or right one.
NOINLINE void filter_right(word_t *to, word_t *from, unsigned n, unsigned h, unsigned side, bool down)
{
    uint32_t round=(4096+16-down)*0x00010001u;
    unsigned words=n/4;
    for (;h--;from+=5,to+=4)
    {
        uint32_t w=from[0], next, last=from[words-1];
        uint32_t end=from[words]&255;
        end|=end<<8|(last>>24)<<16|(last&0xff0000)<<8;
        from[words]=end;
        uint32_t o0=(w>>16&255)|(w&255)<<16, e0=(w&0xff00)<<8; // p2 p0, and p1 above
        uint32_t e1=w&EVEN, o1=(w>>8)&EVEN, a=ACROSS(e0,e1), b=ACROSS(o0,o1);
        for (unsigned i=0;i<words;i++)
        {
            next=from[i+1];
            uint32_t e2=next&EVEN, o2=(next>>8)&EVEN;
            uint32_t c=ACROSS(e1,e2), d=ACROSS(o1,o2);
            uint32_t p=join(taps(o0,a,b,e1,o1,c,d,e2,round),taps(a,b,e1,o1,c,d,e2,o2,round));
            if (side==1) p=mean(p,w,down);
            else if (side==3) p=mean(p,w>>8|next<<24,down);
            to[i]=p;
            w=next; o0=o1; e1=e2; o1=o2; a=c; b=d;
        }
    }
}

NOINLINE void filter_below(uint8_t *to, unsigned ds, const word_t *from, unsigned fs, unsigned n,
                           unsigned side, bool down)
{
    uint32_t lines[2*(17+6)], round=(4096+16-down)*0x00010001u;
    for (unsigned x=0;x<n;x+=4,to+=4,from++)
    {
        uint32_t *t=lines+6;
        const word_t *s=from;
        for (unsigned y=0;y<=n;y++,s+=fs,t+=2) t[0]=*s&EVEN, t[1]=(*s>>8)&EVEN;
        for (unsigned i=0;i<6;i+=2)
        {
            lines[4-i]=lines[6+i];
            lines[5-i]=lines[7+i];
            t[i]=t[-2-(int)i];
            t[i+1]=t[-1-(int)i];
        }
        uint8_t *d=to;
        s=from+(side==3 ? fs : 0);
        t=lines;
        for (unsigned y=0;y<n;y++,d+=ds,s+=fs,t+=2)
        {
            uint32_t p=join(taps(t[0],t[2],t[4],t[6],t[8],t[10],t[12],t[14],round),
                            taps(t[1],t[3],t[5],t[7],t[9],t[11],t[13],t[15],round));
            *(word_t *)d=side==2 ? p : mean(p,*s,down);
        }
    }
}

// at: y quarter*4+x quarter, not 0. from has rows of 20 bytes.
static void quarter_move(uint8_t *dst, unsigned ds, word_t *from, unsigned n, unsigned at, bool down)
{
    word_t wide[17*4];
    unsigned x=at&3, y=at>>2, fs=5;
    if (x)
    {
        // Across first: one more row for the vertical filter below.
        filter_right(wide,from,n,n+(y!=0),x,down);
        from=wide;
        fs=4;
    }
    if (y) filter_below(dst,ds,from,fs,n,y,down);
    else (n==8 ? copy8 : copy16)(dst,ds,(const uint8_t *)from,16,n);
}

NOINLINE void quarter_block(const m4v_t *v, uint8_t *dst, unsigned ds, const uint8_t *plane, int x, int y,
                            unsigned n, unsigned first, unsigned step)
{
    unsigned at=(x&3)|(y&3)<<2, stride=v->stride;
    x>>=2;
    y=(y>>2)*(int)step+(int)first;
    if (!at && x>=0 && y>=0 && x+n<=v->edge_w && y+(n-1)*step<v->edge_h)
    {
        (n==8 ? copy8 : copy16)(dst,ds,plane+(unsigned)y*stride+x,stride*step,n);
        return;
    }
    word_t from[17*5];
    copy_edges((uint8_t *)from,20,plane,stride,x,y,step,n+1,n+1,v->edge_w,v->edge_h);
    if (at) quarter_move(dst,ds,from,n,at,v->rounding);
    else (n==8 ? copy8 : copy16)(dst,ds,(const uint8_t *)from,20,n);
}

// Global motion. Positions are in units of 1/(one<<shift) sample.
APART NOINLINE void global_motion(const m4v_t *v, const uint8_t *ref, uint8_t *out)
{
    unsigned bits=v->accuracy+1, one=1u<<bits, round=(1u<<(2*bits-1))-v->rounding, shift=v->warp_shift;
    int ax=v->warp_dx[0], ay=v->warp_dx[1], bx=v->warp_dy[0], by=v->warp_dy[1];
    for (unsigned part=0;part<3;part++)
    {
        const uint8_t *plane=ref;
        unsigned stride=v->stride, chroma=part!=0;
        int n=chroma ? 8 : 16, right=v->edge_w-1, bottom=v->edge_h-1;
        uint8_t *d=out;
        if (part)
        {
            plane=ref+stride*v->rows+(part==2 ? m4v_second_chroma(v) : 0);
            stride/=2;
            right=(v->edge_w+1)/2-1;
            bottom=(v->edge_h+1)/2-1;
            d=out+256+(part==2 ? 8 : 0);
        }
        int ox=v->warp_at[chroma][0]+(ax*(int)v->x+bx*(int)v->y)*n;
        int oy=v->warp_at[chroma][1]+(ay*(int)v->x+by*(int)v->y)*n;
        // When the corners are inside, all of it is.
        bool inside=true;
        for (unsigned i=0;i<4;i++)
        {
            int px=ox+(i&1 ? ax*(n-1) : 0)+(i&2 ? bx*(n-1) : 0), py=oy+(i&1 ? ay*(n-1) : 0)+(i&2 ? by*(n-1) : 0);
            px>>=shift+bits;
            py>>=shift+bits;
            if (px<0 || py<0 || px>=right || py>=bottom) inside=false;
        }
        for (int y=0;y<n;y++,d+=16,ox+=bx,oy+=by)
        {
            int px=ox, py=oy;
            for (int x=0;x<n;x++,px+=ax,py+=ay)
            {
                int sx=px>>shift, sy=py>>shift;
                unsigned fx=sx&(one-1), fy=sy&(one-1), dx=1, dy=stride;
                sx>>=bits;
                sy>>=bits;
                if (!inside)
                {
                    if (sx<0) { sx=0; dx=0; }
                    else if (sx>=right) { sx=right; dx=0; }
                    if (sy<0) { sy=0; dy=0; }
                    else if (sy>=bottom) { sy=bottom; dy=0; }
                }
                const uint8_t *s=plane+(unsigned)sy*stride+sx;
                unsigned a=s[0], b=s[dx], c=s[dy], e=s[dx+dy];
                a=a*one+(b-a)*fx;
                c=c*one+(e-c)*fx;
                d[x]=(a*one+(c-a)*fy+round)>>(2*bits);
            }
        }
    }
}
