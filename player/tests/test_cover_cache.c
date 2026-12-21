#include <assert.h>
#include <dirent.h>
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

static unsigned yields, stop_yield;
static bool count_yield(void) { return ++yields==stop_yield; }

static void put(const char *from, const char *to)
{
    FILE *out=fopen(to,"wb");
    assert(out);
    if (from)
    {
        FILE *in=fopen(from,"rb");
        char buf[4096];
        size_t n;
        assert(in);
        while ((n=fread(buf,1,sizeof(buf),in))) assert(fwrite(buf,1,n,out)==n);
        assert(!fclose(in));
    }
    assert(!fclose(out));
}

static void wipe(const char *dir)
{
    DIR *d=opendir(dir);
    if (!d) return;
    struct dirent *e;
    char path[512];
    while ((e=readdir(d)))
    {
        if (!strcmp(e->d_name,".") || !strcmp(e->d_name,"..")) continue;
        snprintf(path,sizeof(path),"%s/%s",dir,e->d_name);
        assert(!unlink(path) || !rmdir(path));
    }
    assert(!closedir(d) && !rmdir(dir));
}

// cover_load without embedded art: the art of 'want', or none.
static void lookup(const char *track, const track_info_t *info, const char *want)
{
    yields=0;
    memset(pixels,0x11,sizeof(pixels));
    bool ok=cover_load(track,info,pixels,96,0x8000);
    if (!want)
    {
        assert(!ok && art_last_error!=-1);
        return;
    }
    art_src_t s={0};
    strcpy(s.path,want);
    assert(ok && art_decode(&s,expected,96,0x8000) && !memcmp(pixels,expected,sizeof(pixels)));
}

// Cover files next to a track: art_find's names and order, one bounded
// pass per folder, kept until cover_forget.
static void folders(void)
{
    static const char *dirs[]={"sd:/Album","sd:/Years","sd:/Many"};
    for (int i=0;i<3;i++) wipe(dirs[i]);
    playing=true;               // Keep the thumbnail cache out of this
    art_yield=count_yield;
    assert(!mkdir("sd:/Album",0755) && !mkdir("sd:/Album/album.jpg",0755));
    put(NULL,"sd:/Album/01.mp3");
    put(NULL,"sd:/Album/cover.jpg");                    // Empty
    put("edges-61.png","sd:/Album/Folder.PNG");
    put("cover.png","sd:/Album/cover.png");
    put("photo-301-177.jpg","sd:/Album/front.jpg");
    lookup("sd:/Album/01.mp3",NULL,"sd:/Album/front.jpg");
    // The folder result is kept: a removed cover fails until forgotten.
    assert(!rename("sd:/Album/front.jpg","sd:/Album/front.bak"));
    lookup("sd:/Album/01.mp3",NULL,NULL);
    cover_forget();
    lookup("sd:/Album/01.mp3",NULL,"sd:/Album/cover.png");
    assert(!unlink("sd:/Album/cover.png"));
    cover_forget();
    lookup("sd:/Album/01.mp3",NULL,"sd:/Album/Folder.PNG");
    // Embedded art first, the folder's cover if it cannot be decoded.
    put("cover.png","sd:/Album/02.mp3");
    struct stat st;
    assert(!stat("sd:/Album/02.mp3",&st));
    track_info_t info={.art_size=(uint32_t)st.st_size};
    lookup("sd:/Album/02.mp3",&info,"cover.png");
    lookup("sd:/Album/01.mp3",&info,"sd:/Album/Folder.PNG");
    // A relative path searches the current folder, like art_find.
    art_src_t same;
    assert(art_find("fake.mp3",NULL,&same) && !strcmp(same.path,"cover.png"));
    lookup("fake.mp3",NULL,"cover.png");

    // 4137 names of 161 characters: about 1.8 MB of FAT directory. The
    // search gives up after COVER_DIR_BYTES and art_yield every 16 names.
    assert(!mkdir("sd:/Years",0755));
    char name[512], first[512];
    for (int i=1;i<=4137;i++)
    {
        snprintf(name,sizeof(name),"sd:/Years/%04d - Radio Archives - %s%s%s%s Archive %04d.mp3",i,
                 "Cloudy nights on the avenue - ","Cloudy nights on the avenue - ",
                 "Cloudy nights on the avenue - ","Cloudy nights on the avenue - ",i);
        if (i==1) strcpy(first,name);
        put(NULL,name);
    }
    unsigned names=COVER_DIR_BYTES/cover_dir_bytes(strrchr(first,'/')+1)+1;
    assert(names==293);
    cover_forget();
    lookup(first,NULL,NULL);
    assert(yields>=(names-2)/16 && yields<=(names+2)/16);
    unsigned full=yields;
    lookup(first,NULL,NULL);
    assert(!yields);
    cover_forget();
    stop_yield=1;
    yields=0;
    assert(!cover_load(first,NULL,pixels,96,0x8000) && art_last_error==-1 && yields==1);
    stop_yield=0;
    lookup(first,NULL,NULL);    // An interrupted search is not kept
    assert(yields==full);

    // 1200 short names stay within the limit, wherever the cover is.
    assert(!mkdir("sd:/Many",0755));
    for (int i=1;i<=1200;i++)
    {
        snprintf(name,sizeof(name),"sd:/Many/%04d.mp3",i);
        put(NULL,name);
    }
    put("edges-61.png","sd:/Many/cover.png");
    lookup("sd:/Many/0001.mp3",NULL,"sd:/Many/cover.png");
    assert(yields>=1200/16);
    for (int i=0;i<3;i++) wipe(dirs[i]);
    art_yield=NULL;
    playing=false;
    puts("Folder covers PASS: art_find order, case, empty and folder names, embedded first, "
         "kept per folder, 293 of 4137 long names then give up, interrupt, 1200 short names");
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
    folders();
}
