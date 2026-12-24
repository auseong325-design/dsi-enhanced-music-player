#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include "cover_cache.h"
#include "config.h"
#include "player.h"
#include "storage.h"

static bool playing, loading, full;
static unsigned fail_at;
ssize_t __real_write(int fd, const void *data, size_t n);
ssize_t __wrap_write(int fd, const void *data, size_t n)
{
    if (fail_at && !--fail_at) return __real_write(fd,data,n/2);
    return __real_write(fd,data,n);
}
bool player_playing(void) { return playing; }
bool player_loading(void) { return loading; }
bool player_background_ready(void) { return full; }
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

// ---------------------------------------------------------------------------
// Pieces: enough() stops at every question from the one numbered from on.
static unsigned asked, from;
static bool stop_now(void) { return ++asked>=from; }
static unsigned turns;
static cover_result_t look(const char *song, const track_info_t *info, unsigned step)
{
    cover_result_t got;
    memset(pixels,0x11,sizeof(pixels));
    turns=0;
    do
    {
        asked=0;
        from=step;
        got=cover_fetch(song,info,pixels,96,0x8000,stop_now);
        assert(++turns<200000);
    } while (got==COVER_LATER);
    return got;
}

static void want(const char *from_file, const track_info_t *info)
{
    art_src_t s={0};
    strcpy(s.path,from_file);
    if (info) { s.offset=info->art_offset; s.size=info->art_size; }
    assert(art_decode(&s,expected,96,0x8000) && !memcmp(pixels,expected,sizeof(pixels)));
}

static unsigned descriptors(void)
{
    unsigned n=0;
    DIR *d=opendir("/proc/self/fd");
    while (readdir(d)) n++;
    closedir(d);
    return n;
}

// Two songs of an album: other words in front, the same picture
static track_info_t song(const char *path, const char *picture, unsigned words, unsigned after)
{
    struct stat st;
    assert(!stat(picture,&st));
    put(picture,path);
    int fd=open(path,O_RDWR);
    char *all=malloc(st.st_size);
    assert(fd>=0 && all && read(fd,all,st.st_size)==st.st_size);
    for (unsigned i=0;i<words;i++) assert(pwrite(fd,path+i%8,1,i)==1);
    assert(pwrite(fd,all,st.st_size,words)==st.st_size);
    for (unsigned i=0;i<after;i++) assert(pwrite(fd,path+i%8,1,words+st.st_size+i)==1);
    free(all);
    assert(!close(fd));
    return (track_info_t){.art_offset=words,.art_size=(uint32_t)st.st_size};
}

static bool drawn_for(const char *path, const track_info_t *info, char *out, size_t size)
{
    (void)info;
    if (!strstr(path,"02.mp3")) return false;
    snprintf(out,size,"edges-61.png");
    return true;
}

static void in_pieces(void)
{
    static const char *dir="sd:/Album";
    wipe(dir);
    unlink(file);
    assert(!mkdir(dir,0755));
    const char *picture="scene-0.jpg";
    const track_info_t one=song("sd:/Album/01.mp3",picture,700,3000), two=song("sd:/Album/02.mp3",picture,1333,10);
    const unsigned open_files=descriptors();

    // Cut anywhere, the picture is the same; the copy is written by the call after it.
    for (unsigned step=1;step<=9;step++)
    {
        assert(look("sd:/Album/01.mp3",&one,step)==COVER_READY && art_last_error==200 && turns>1);
        want("sd:/Album/01.mp3",&one);
        assert(length()==-1);
        if (step<9) { playing=true; cover_settle(); cover_drop(); playing=false; assert(length()==-1); }
    }
    cover_settle();
    assert(length()==2048+19456);
    // The other song of the album finds it, without a second copy.
    assert(look("sd:/Album/02.mp3",&two,1)==COVER_READY && art_last_error==400 && turns==1);
    want("sd:/Album/01.mp3",&one);
    cover_settle();
    assert(length()==2048+19456);
    // A picture that differs only near its end is another one.
    track_info_t end=song("sd:/Album/03.mp3",picture,700,0);
    flip(0);                        // of the cache: both headers must hold
    assert(look("sd:/Album/01.mp3",&one,1)==COVER_READY);
    cover_settle();
    int fd=open("sd:/Album/03.mp3",O_RDWR);
    assert(fd>=0 && pwrite(fd,"\1\2\3\4",4,700+end.art_size-40)==4 && !close(fd));
    look("sd:/Album/03.mp3",&end,1);
    assert(art_last_error!=400);
    cover_drop();

    // While a song plays the copy waits for a full buffer, but nobody waits for the copy.
    unlink(file);
    playing=true;
    assert(look("sd:/Album/01.mp3",&one,3)==COVER_READY);
    for (int i=0;i<5;i++) cover_settle();
    assert(length()==-1);
    full=true;
    cover_settle();
    assert(length()==2048+19456);
    unlink(file);
    full=false;
    assert(look("sd:/Album/01.mp3",&one,3)==COVER_READY && look("sd:/Album/none.mp3",NULL,1)==COVER_NONE);
    full=true;
    cover_settle();
    assert(length()==-1);
    assert(look("sd:/Album/01.mp3",&one,3)==COVER_READY);
    cover_settle();
    assert(length()==2048+19456);
    assert(look("sd:/Album/02.mp3",&two,3)==COVER_READY && art_last_error==400);
    playing=full=false;

    // Dropped or left for another song at any point: nothing stays open.
    unlink(file);
    const unsigned all=(look("sd:/Album/01.mp3",&one,1),turns);
    cover_drop();
    unlink(file);
    for (unsigned n=1;n<all;n+=all/40+1)
    {
        for (unsigned i=0;i<n;i++)
        {
            asked=0; from=1;
            assert(cover_fetch("sd:/Album/01.mp3",&one,pixels,96,0x8000,stop_now)==COVER_LATER);
        }
        if (n&1) cover_drop();
        assert(cover_fetch("sd:/Album/none.mp3",NULL,pixels,96,0x8000,NULL)==COVER_NONE);
        assert(descriptors()==open_files && length()==-1);
    }

    // The search through a folder goes on where it stopped.
    char name[64];
    for (int i=10;i<400;i++) { snprintf(name,sizeof(name),"sd:/Album/%03d.mp3",i); put(NULL,name); }
    put("edges-61.png","sd:/Album/front.png");
    cover_forget();
    assert(look("sd:/Album/010.mp3",NULL,1)==COVER_READY && turns>390/16);
    want("edges-61.png",NULL);
    // Damaged inside: the file of the folder. None there either: none.
    track_info_t bad={.art_offset=0,.art_size=3000};
    assert(look("sd:/Album/02.mp3",&bad,1)==COVER_READY);
    want("edges-61.png",NULL);
    cover_drop();
    assert(!unlink("sd:/Album/front.png"));
    cover_forget();
    assert(look("sd:/Album/02.mp3",&bad,1)==COVER_NONE);
    // A cover drawn by hand comes first.
    cover_drawn=drawn_for;
    assert(look("sd:/Album/02.mp3",&two,1)==COVER_READY);
    want("edges-61.png",NULL);
    assert(look("sd:/Album/01.mp3",&one,1)==COVER_READY);
    want("sd:/Album/01.mp3",&one);
    cover_drawn=NULL;
    cover_drop();
    assert(descriptors()==open_files);
    unlink(file);
    wipe(dir);
    printf("Pieces PASS: cut at every question, one copy for an album, written behind a full buffer, "
           "dropped at %u points, folder search goes on\n",all<40 ? all : 40);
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
    in_pieces();
}
