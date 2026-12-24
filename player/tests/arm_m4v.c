// The MPEG-4 Part 2, H.263 and DivX 3 decoder as it is linked into the
// player, with its ARM code. A host build of the same file runs the C code.
#include "movie_m4v.h"
#include "arm_harness.h"
#include <stdio.h>
#include <string.h>

static uint8_t packet[256*1024+M4V_PAD] __attribute__((aligned(32)));
static uint16_t pixels[256*192] __attribute__((aligned(32)));

#if defined(__arm__)
ssize_t read(int fd,void *data,size_t bytes) { return fd==0 ? os(3,fd,(long)data,bytes) : -1; }
off_t lseek(int fd,off_t offset,int whence) { return -1; }
int close(int fd) { return -1; }
#endif

static int get_input(void *dst, size_t bytes)
{
    while (bytes)
    {
        ssize_t n=read(0,dst,bytes);
        if (n<=0) return 0;
        dst=(uint8_t *)dst+n;
        bytes-=n;
    }
    return 1;
}

static unsigned word(void)
{
    uint32_t value;
    if (!get_input(&value,sizeof(value))) _exit(220);
    return value;
}

static void picture(const m4v_image_t *image, unsigned w, unsigned h)
{
    unsigned ow, oh;
    if (!image->planes[0] || !movie_m4v_fit(w,h,&ow,&oh)) return;
    for (int c=0; c<3; c++)
        for (unsigned y=0; y<h>>!!c; y++)
            emit(1,image->planes[c]+y*(image->stride>>!!c),w>>!!c);
    movie_m4v_show(pixels,image->planes,w,h,image->stride);
    emit(1,pixels,ow*oh*2);
}

int exercise(unsigned count)
{
    unsigned kind=word(), fourcc=word(), w=word(), h=word(), bytes=word();
    REQUIRE(bytes<=4096 && get_input(packet,bytes));
    m4v_t *v=movie_m4v_open(kind,fourcc,packet,bytes,w,h);
    REQUIRE(v);
    m4v_image_t image;
    for (unsigned i=0; i<count; i++)
    {
        bytes=word();
        REQUIRE(bytes<=sizeof(packet)-M4V_PAD && get_input(packet,bytes));
        movie_m4v_feed(v,packet,bytes);
        m4v_step_t step;
        while ((step=movie_m4v_step(v,false,&image))==M4V_PICTURE) picture(&image,w,h);
        REQUIRE(step==M4V_MORE);
    }
    if (movie_m4v_last(v,&image)) picture(&image,w,h);
    movie_m4v_close(v);
    return 0;
}

int main(void)
{
    for (unsigned count; (count=word())!=0; )
    {
#if defined(__arm__)
        memset(measurement_stack,0xA5,sizeof(measurement_stack));
#endif
        int error=run_case(count);
        if (error) return error;
#if defined(__arm__)
        unsigned i=0;
        while (i<sizeof(measurement_stack) && measurement_stack[i]==0xA5) i++;
        unsigned stack=sizeof(measurement_stack)-i;
        char line[80];
        emit(2,line,snprintf(line,sizeof(line),"stack=%u arena_peak=%lu\n",stack,(unsigned long)high));
        if (stack>4096) return 1;
#endif
    }
    return 0;
}
