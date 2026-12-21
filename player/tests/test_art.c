// Host-only validation of the actual JPEG / PNG reader and embedded offsets.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "art.h"

void *__real_malloc(size_t);
void *__real_aligned_alloc(size_t,size_t);
void *__real_calloc(size_t,size_t);
void __real_free(void *);
static unsigned bytes, peak, attempts, fail, live, callbacks, stop;
static bool trace;
static void *account(void *p, size_t size)
{
    if (!p || !trace) return p;
    if (++attempts==fail) { __real_free(p); return NULL; }
    bytes+=size;
    live++;
    if (bytes>peak) peak=bytes;
    return p;
}
void *__wrap_malloc(size_t size) { return account(__real_malloc(size),size); }
void *__wrap_calloc(size_t n,size_t size) { return account(__real_calloc(n,size),n*size); }
void *__wrap_aligned_alloc(size_t a,size_t size) { return account(__real_aligned_alloc(a,size),size); }
void __wrap_free(void *p) {
    if (trace && p) { assert(live); live--; }
    __real_free(p);
}
static bool pump(void) { return ++callbacks==stop; }
static uint16_t output[256*256+2], expected[256*256];
#define BG 0xe08b
static bool decode(art_src_t *src,int box)
{
    bytes=attempts=callbacks=0;
    memset(output,0x77,sizeof(output));
    trace=true;
    bool ok=art_decode(src,output+1,box,BG);
    trace=false;
    assert(live==0 && bytes<=269*1024);
    assert(output[0]==0x7777 && output[box*box+1]==0x7777);
    if (!ok) for (int i=1;i<=box*box;i++) assert(output[i]==BG);
    return ok;
}
int main(void)
{
    art_yield=pump;
    FILE *manifest=fopen("expect.txt","r");
    assert(manifest);
    art_src_t src={0};
    int box, result, cases=0, rejects=0;
    char want[128];
    while (fscanf(manifest,"%511s %u %u %d %d %127s",src.path,&src.offset,&src.size,&box,&result,want)==6)
    {
        bool ok=decode(&src,box);
        if (ok!=result)
        {
            fprintf(stderr,"unexpected decode result %s box=%d ok=%d error=%d\n",src.path,box,ok,art_last_error);
            return 1;
        }
        cases++;
        if (!ok) { rejects++; continue; }
        if (strcmp(want,"-"))
        {
            FILE *f=fopen(want,"rb");
            assert(f && fread(expected,2,box*box,f)==(size_t)(box*box));
            fclose(f);
            for (int i=0;i<box*box;i++)
                if (expected[i]!=output[i+1])
                {
                    fprintf(stderr,"bad output in %s pixel=%d,%d expected %04x actual %04x\n",
                            src.path,i%box,i/box,expected[i],output[i+1]);
                    return 1;
                }
        }
        else
        {
            // Solid-color baseline JPEG. Guard the last partial MCU column and row.
            unsigned w,h,s=0;
            assert(sscanf(src.path,"photo-%u-%u.jpg",&w,&h)==2);
            while (s<3 && (w>>(s+1)) && (h>>(s+1)) &&
                  ((w>h?w:h)>>(s+1)) >= (unsigned)box) s++;
            w>>=s; h>>=s;
            int dw=w>=h?box:(box*w+h/2)/h;
            int dh=w>=h?(box*h+w/2)/w:box;
            if (dw==0) dw=1;
            if (dh==0) dh=1;
            int x0=(box-dw)/2,y0=(box-dh)/2;
            uint16_t color=output[1+y0*box+x0];
            assert(color!=BG);
            for (int y=0;y<box;y++)
                for (int x=0;x<box;x++)
                    assert(output[1+y*box+x]==((x>=x0 && x<x0+dw && y>=y0 && y<y0+dh)?color:BG));
        }
        unsigned n=attempts, calls=callbacks;
        for (fail=1;fail<=n;fail++) assert(!decode(&src,box));
        fail=0;
        stop=calls/2;
        assert(stop>0 && !decode(&src,box) && art_last_error==-1);
        stop=0;
    }
    assert(feof(manifest) && cases>30 && rejects>=10);
    fclose(manifest);
    track_info_t info={.art_offset=1,.art_size=10};
    assert(art_load("fake.mp3",&info,output,40,BG,art_decode) && art_last_error==300);
    stop=1;
    callbacks=0;
    assert(!art_load("fake.mp3",&info,output,40,BG,art_decode) && art_last_error==-1 && callbacks==1);
    stop=0;
    assert(!art_decode(&src,output,257,BG) && !art_decode(&src,output,0,BG));
    memset(src.path,'x',sizeof(src.path));
    assert(!art_decode(&src,output,20,BG));
    printf("Art PASS: %d cases, %d rejects, peak workspace %u bytes, all allocation failures + cancel + fallback\n",
           cases,rejects,peak);
}
