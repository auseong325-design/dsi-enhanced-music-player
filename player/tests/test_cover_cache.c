#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include "cover_cache.h"
#include "config.h"
#include "player.h"
#include "storage.h"

static bool playing, loading;
static unsigned fail_at;
ssize_t __real_write(int fd, const void *data, size_t n);
ssize_t __wrap_write(int fd, const void *data, size_t n)
{
    if (fail_at && !--fail_at) return __real_write(fd,data,n/2);
    return __real_write(fd,data,n);
}
bool player_playing(void) { return playing; }
bool player_loading(void) { return loading; }
static uint16_t pixels[96*96] __attribute__((aligned(32)));
static uint16_t expected[96*96] __attribute__((aligned(32)));
static const char *file="sd:/_dsimusic/covers.bin";
static art_src_t src={.path="edges-61.png"};

static off_t length(void)
{
    struct stat s;
    return stat(file,&s)==0 ? s.st_size : -1;
}

static void flip(off_t pos)
{
    unsigned char x;
    int fd=open(file,O_RDWR);
    assert(fd>=0 && pread(fd,&x,1,pos)==1);
    x ^= 4;
    assert(pwrite(fd,&x,1,pos)==1 && !close(fd));
}

static void verify(unsigned color, bool hit)
{
    memset(pixels,0x11,sizeof(pixels));
    assert(cover_render(&src,pixels,96,(uint16_t)color));
    assert(art_last_error==(hit?400:300));
    assert(art_decode(&src,expected,96,(uint16_t)color));
    assert(!memcmp(pixels,expected,sizeof(pixels)));
}

int main(void)
{
    config_set_root("sd:/");
    assert(length()==-1);
    loading=true;
    verify(0xffff,false);
    loading=false;
    playing=true;
    verify(0xffff,false);
    playing=false;
    assert(length()==-1);
    for (unsigned n=1;n<=4;n++)
    {
        fail_at=n;
        verify(0xffff,false);
        assert(!fail_at && length()==-1);
    }
    verify(0xffff,false);
    assert(length()==2048+19456);
    verify(0xffff,true);
    for (unsigned n=1;n<=3;n++)
    {
        fail_at=n;
        verify(0x8000,false);
        assert(!fail_at);
        verify(0xffff,true);
    }
    flip(2048+1024+121);
    playing=true;
    verify(0xffff,false);
    verify(0xffff,false);
    playing=false;
    verify(0xffff,false);
    verify(0xffff,true);
    verify(0x8000,false);
    verify(0x8000,true);
    assert(length()==2048+2*19456);
    flip(1024+4); // last index, fall back to the other generation
    verify(0xffff,true);
    verify(0x8000,false);
    strcpy(src.path,"alias.png");
    assert(!link("edges-61.png",src.path));
    verify(0x8000,false);
    verify(0x8000,true);
    assert(!unlink(src.path));
    assert(!cover_render(&src,pixels,96,0x8000));
    strcpy(src.path,"cover.png");
    for (int i=0;i<160;i++) verify(0x8300+i,false);
    verify(0x839f,true);
    verify(0x8300,false);
    assert(length()==2048+128*19456);
    flip(0); flip(1024);
    verify(0x839f,false);
    verify(0x839f,false);
    assert(length()==2048+128*19456);
    assert(!unlink(file));
    int f=open(file,O_WRONLY|O_CREAT|O_EXCL,0644);
    assert(f>=0 && write(f,"user",4)==4 && !close(f));
    verify(0x8000,false);
    char old[4];
    f=open(file,O_RDONLY);
    assert(length()==4 && read(f,old,4)==4 && !memcmp(old,"user",4) && !close(f));
    assert(!unlink(file));
    assert(access("fat:/_dsimusic/covers.bin",F_OK)<0);
    puts("Cache PASS: 128 slots, 2492416 bytes, idle-only writes, rotated indexes, file identity, CRC");
}
