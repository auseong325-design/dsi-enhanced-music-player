// The picture of a film on the 256x192 screen.
#include "movie_m4v.h"

// YUV 4:2:0 to RGB555 with nearest neighbour scaling, two rows at a time.
// A colour difference moves the pointer into a table of light levels, so a
// pixel takes three loads. Blue has its own copy with the opaque bit.
enum { SPAN=224, LEVELS=256+2*SPAN }; // 516/298*128 is 222
enum { RED=22487, BLUE=28369, GREEN_U=-5498, GREEN_V=-11436 }; // 409 516 -100 -208, /298*2^14
static uint8_t light[2*LEVELS];

typedef struct
{
    const uint8_t *table, *u, *v;
    int32_t red_blue, green;
    const uint16_t *end;
    const uint8_t *first, *second;
    unsigned below; // bytes from one row to the next
} rows_t;

#ifdef __arm__
// r0 dst, r1 bytes to the next row, r2 and r3 rows, r4 columns, r5 table;
// r9 r11 r8 the pointers for red, green and blue; the rest are pixels.
// Single words are slow to write, so four pairs wait on the stack.
void m4v_two_rows(uint16_t *dst, const uint16_t *cols, const rows_t *r);
__asm__(
"   .syntax unified\n"
"   .arm\n"
"   .text\n"
"   .macro  m4v_pair\n"
"   ldrh    r6, [r4], #2\n"
"   ldrh    r7, [r4], #2\n"
"   ldmia   sp, {r5, r8-r11}\n"
"   add     r12, r6, r7\n"
"   add     r12, r12, #1\n"
"   ldrb    r8, [r8, r12, lsr #2]\n"
"   ldrb    r9, [r9, r12, lsr #2]\n"
"   ldrb    lr, [r2, r7]\n"
"   sub     r8, r8, #128\n"
"   sub     r9, r9, #128\n"
"   smulbb  r12, r9, r11\n"
"   ldrb    r7, [r3, r7]\n"
"   smlabt  r11, r8, r11, r12\n"
"   ldrb    r12, [r2, r6]\n"
"   smulbb  r9, r9, r10\n"
"   smulbt  r8, r8, r10\n"
"   add     r11, r5, r11, asr #14\n"
"   add     r9, r5, r9, asr #14\n"
"   add     r8, r5, r8, asr #14\n"
"   add     r8, r8, #704\n"
"   ldrb    r5, [r9, r12]\n"
"   ldrb    r10, [r11, r12]\n"
"   ldrb    r12, [r8, r12]\n"
"   ldrb    r6, [r3, r6]\n"
"   orr     r5, r5, r10, lsl #5\n"
"   ldrb    r10, [r9, lr]\n"
"   orr     r5, r5, r12, lsl #10\n"
"   ldrb    r12, [r11, lr]\n"
"   ldrb    lr, [r8, lr]\n"
"   orr     r5, r5, r10, lsl #16\n"
"   ldrb    r10, [r9, r6]\n"
"   orr     r5, r5, r12, lsl #21\n"
"   ldrb    r12, [r11, r6]\n"
"   orr     r5, r5, lr, lsl #26\n"
"   ldrb    r6, [r8, r6]\n"
"   ldrb    r9, [r9, r7]\n"
"   orr     r10, r10, r12, lsl #5\n"
"   ldrb    r11, [r11, r7]\n"
"   orr     r10, r10, r6, lsl #10\n"
"   ldrb    r8, [r8, r7]\n"
"   orr     r10, r10, r9, lsl #16\n"
"   orr     r10, r10, r11, lsl #21\n"
"   orr     r10, r10, r8, lsl #26\n"
"   .endm\n"
"   .align  2\n"
"   .global m4v_two_rows\n"
"   .type   m4v_two_rows, %function\n"
"m4v_two_rows:\n"
"   stmfd   sp!, {r4-r11, lr}\n"
"   mov     r4, r1\n"
"   ldmia   r2!, {r5-r10}\n"
"   ldmia   r2, {r2, r3, r12}\n"
"   mov     r1, r12\n"
"   sub     sp, sp, #36\n"
"   stmfd   sp!, {r5-r10}\n"
"1: ldr     lr, [sp, #20]\n"
"   sub     lr, lr, r4\n"
"   cmp     lr, #16\n"
"   bcc     3f\n"
"2: m4v_pair\n"
"   str     r5, [sp, #24]\n"
"   str     r10, [sp, #40]\n"
"   m4v_pair\n"
"   str     r5, [sp, #28]\n"
"   str     r10, [sp, #44]\n"
"   m4v_pair\n"
"   str     r5, [sp, #32]\n"
"   str     r10, [sp, #48]\n"
"   m4v_pair\n"
"   str     r5, [sp, #36]\n"
"   str     r10, [sp, #52]\n"
"   add     r12, sp, #20\n"
"   ldmia   r12, {r5-r12, lr}\n" // the end of the columns, then the pixels
"   sub     r5, r5, r4\n"
"   stmia   r0, {r6-r9}\n"
"   add     r9, r0, r1\n"
"   stmia   r9, {r10-r12, lr}\n"
"   add     r0, r0, #16\n"
"   cmp     r5, #16\n"
"   bcs     2b\n"
"   mov     lr, r5\n"
"3: cmp     lr, #0\n"
"   beq     4f\n"
"   m4v_pair\n"
"   str     r10, [r0, r1]\n"
"   str     r5, [r0], #4\n"
"   b       1b\n"
"4: add     sp, sp, #60\n"
"   ldmfd   sp!, {r4-r11, pc}\n"
"   .size   m4v_two_rows, .-m4v_two_rows\n"
"   .purgem m4v_pair\n"
);
#else
static void m4v_two_rows(uint16_t *dst, const uint16_t *cols, const rows_t *r)
{
    uint16_t *next=(uint16_t *)((uint8_t *)dst+r->below);
    for (;cols<r->end;cols+=2,dst+=2,next+=2)
    {
        unsigned i=cols[0], j=cols[1], at=(i+j+1)>>2;
        int cb=r->u[at]-128, cr=r->v[at]-128;
        const uint8_t *red=r->table+(cr*RED>>14), *green=r->table+((cb*GREEN_U+cr*GREEN_V)>>14);
        const uint8_t *blue=r->table+LEVELS+(cb*BLUE>>14);
#define PIXEL(y) (red[y]|green[y]<<5|blue[y]<<10)
        dst[0]=PIXEL(r->first[i]);
        dst[1]=PIXEL(r->first[j]);
        next[0]=PIXEL(r->second[i]);
        next[1]=PIXEL(r->second[j]);
    }
}
#endif

bool movie_m4v_fit(unsigned w, unsigned h, unsigned *ow, unsigned *oh)
{
    if (!w || !h || ((w|h)&1) || w>1024 || h>1024) return false;
    if (w<=256 && h<=192) { *ow=w; *oh=h; }
    else if (3*w>=4*h) { *ow=256; *oh=2*((128*h+w/2)/w); }
    else { *ow=2*((96*w+h/2)/h); *oh=192; }
    return *ow && *oh;
}

void movie_m4v_show(uint16_t *dst, const uint8_t *const *planes, unsigned w, unsigned h, unsigned stride)
{
    uint16_t cols[256];
    unsigned width, height;
    if (!movie_m4v_fit(w,h,&width,&height)) return;
    if (!light[LEVELS-1])
        for (int i=0;i<LEVELS;i++)
        {
            int l=(298*(i-SPAN-16)+149+128)>>11;
            light[i]=l<0 ? 0 : l>31 ? 31 : l;
            light[LEVELS+i]=light[i]|32;
        }
    // Column x shows the sample (2x+1)*w/(2*width).
    for (unsigned x=0,at=0,rest=w;x<width;x++,rest+=2*w)
    {
        while (rest>=2*width) { rest-=2*width; at++; }
        cols[x]=at;
    }
    rows_t r={.table=light+SPAN,.red_blue=RED|BLUE<<16,
              .green=(int)((GREEN_V&0xffff)|(uint32_t)GREEN_U<<16),.end=cols+width,.below=2*width};
    for (unsigned y=0;y<height;y+=2,dst+=2*width)
    {
        unsigned a=(2*y+1)*h/(2*height), b=(2*y+3)*h/(2*height);
        unsigned c=((a+b+1)>>2)*(stride/2);
        r.first=planes[0]+a*stride;
        r.second=planes[0]+b*stride;
        r.u=planes[1]+c;
        r.v=planes[2]+c;
        m4v_two_rows(dst,cols,&r);
    }
}
