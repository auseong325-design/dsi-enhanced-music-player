// 128 thumbnails share one file so a small thumbnail or a missing cover
// never costs a cluster per track. Appends grow it one record at a time.
// A broken cache or an unknown file is never required to display artwork.
#include "cover_cache.h"
#include "storage.h"
#include "player.h"
#include "config.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define COUNT 128
#define PIXELS (COVER_BOX * COVER_BOX * sizeof(uint16_t))
#define RECORD (1024 + PIXELS)
#define MAGIC 0x31435344u // DSC1
#define CACHE_ALIGNED __attribute__((aligned(32)))

typedef struct {
    uint32_t magic, generation, count, cursor, hashes[COUNT];
    uint32_t reserved[123], crc;
} index_block_t;
typedef struct {
    char path[512];
    uint32_t offset, length, size, mtime, sample, bg;
    uint32_t reserved[121], crc;
} key_block_t;
_Static_assert(sizeof(key_block_t)==1024 && sizeof(index_block_t)==1024, "cache layout");

static index_block_t indexes[2] CACHE_ALIGNED;
static key_block_t key CACHE_ALIGNED, disk CACHE_ALIGNED;
#define BASE sizeof(indexes)

static bool valid(const index_block_t *i, off_t length)
{
    return i->magic==MAGIC && i->count<=COUNT && i->cursor<COUNT
        && (i->count==COUNT || i->cursor==i->count)
        && (size_t)length>=BASE+i->count*RECORD
        && i->crc==store_crc(0,i,offsetof(index_block_t,crc));
}

// Of two independent sector-aligned indexes, pick the newest intact copy.
// A torn replacement is also checked against the original key and pixel CRC.
static int load_index(int fd)
{
    struct stat st;
    if (fstat(fd,&st) || st.st_size<(off_t)BASE || st.st_size>(off_t)(BASE+RECORD*COUNT) ||
        read(fd,indexes,BASE)!=(ssize_t)BASE) return -1;
    bool a=valid(&indexes[0],st.st_size), b=valid(&indexes[1],st.st_size);
    if (!a) return b?1:-1;
    return b && (int32_t)(indexes[1].generation-indexes[0].generation)>0 ? 1:0;
}

static bool identify(const art_src_t *src, uint16_t bg)
{
    struct stat st;
    int fd=open(src->path,O_RDONLY);
    if (fd<0) return false;
    off_t base=src->offset & ~511u;
    bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size>0 && st.st_size<=0x7fffffff
        && (uint32_t)st.st_size>src->offset && src->size<=(uint32_t)st.st_size-src->offset;
    // FAT timestamps can be coarse. Include up to the first 512 actual image
    // bytes from one aligned read, even if the picture starts inside a sector.
    if (ok && base && lseek(fd,base,SEEK_SET)!=base) ok=false;
    if (ok)
    {
        size_t need=(size_t)(st.st_size-base);
        if (need>sizeof(disk)) need=sizeof(disk);
        ok=read(fd,&disk,sizeof(disk))==(ssize_t)need;
    }
    if (close(fd) || !ok) return false;
    size_t n=src->size ? src->size : (uint32_t)st.st_size-src->offset;
    if (n>512) n=512;
    memset(&key,0,sizeof(key));
    strcpy(key.path,src->path);
    key.offset=src->offset;
    key.length=src->size;
    key.size=st.st_size;
    key.mtime=(uint32_t)st.st_mtime;
    key.sample=store_crc(0,(uint8_t *)&disk+(src->offset-base),n);
    key.bg=bg;
    return true;
}

static int find(const index_block_t *i, uint32_t hash)
{
    for (unsigned j=0;j<i->count;j++)
        if (i->hashes[j]==hash) return (int)j;
    return -1;
}

static bool fetch(int fd, const index_block_t *i, uint32_t hash, uint16_t *out)
{
    int j=find(i,hash);
    if (j<0) return false;
    off_t pos=BASE+RECORD*j;
    return lseek(fd,pos,SEEK_SET)==pos && read(fd,&disk,sizeof(disk))==sizeof(disk)
        && !memcmp(&disk,&key,offsetof(key_block_t,crc))
        && read(fd,out,PIXELS)==PIXELS && disk.crc==store_crc(hash,out,PIXELS);
}

static void save(const char *path, uint32_t hash, const uint16_t *pixels)
{
    int fd=open(path,O_RDWR);
    int selected=-1;
    bool created=false, committed=false;
    if (fd>=0)
        selected=load_index(fd);
    else if (errno==ENOENT)
    {
        // ENOENT above is the lookup. libnds applies O_EXCL only with O_TRUNC.
        fd=open(path,O_CREAT|O_EXCL|O_TRUNC|O_RDWR,0644);
        if (fd<0) return;
        created=true;
        memset(indexes,0,BASE);
        indexes[0].magic=MAGIC;
        indexes[0].crc=store_crc(0,indexes,offsetof(index_block_t,crc));
        indexes[1]=indexes[0];
        if (write(fd,indexes,BASE)==BASE) selected=0;
    }
    if (fd<0) return;
    if (selected<0) goto end;
    index_block_t *i=&indexes[selected];
    int j=find(i,hash);
    if (j<0)
    {
        j=i->cursor;
        if (i->count<COUNT) i->count++;
        i->cursor=(j+1)%COUNT;
    }
    key.crc=store_crc(hash,pixels,PIXELS);
    off_t pos=BASE+RECORD*j;
    if (lseek(fd,pos,SEEK_SET)!=pos || write(fd,&key,sizeof(key))!=sizeof(key)
        || write(fd,pixels,PIXELS)!=PIXELS) goto end;
    i->hashes[j]=hash;
    i->generation++;
    i->crc=store_crc(0,i,offsetof(index_block_t,crc));
    pos=(1-selected)*sizeof(*i);
    committed=lseek(fd,pos,SEEK_SET)==pos && write(fd,i,sizeof(*i))==sizeof(*i);
end:
    if (close(fd)) committed=false;
    // A partial initial header would prevent any later attempt to create
    // the cache. Only discard a file this call exclusively created.
    if (created && !committed) unlink(path);
}

bool cover_render(const art_src_t *src, uint16_t *out, int box, uint16_t bg)
{
    if (box!=COVER_BOX || !out || ((uintptr_t)out & 31) || !src ||
        !memchr(src->path,0,sizeof(src->path)) || !identify(src,bg))
        return art_decode(src,out,box,bg);
    char path[64];
    snprintf(path,sizeof(path),"%s_dsimusic/covers.bin",config_root());
    uint32_t hash=store_crc(0,&key,offsetof(key_block_t,crc));
    int fd=open(path,O_RDONLY);
    if (fd>=0)
    {
        int selected=load_index(fd);
        bool ok=selected>=0 && fetch(fd,&indexes[selected],hash,out);
        if (!close(fd) && ok) { art_last_error=400; return true; }
    }
    if (!art_decode(src,out,box,bg)) return false;
    if (!player_playing() && !player_loading()) save(path,hash,out);
    return true;
}

// art_find's cover names in its order. FAT compares names without case.
static const char *const names[]={"cover.jpg","folder.jpg","front.jpg","album.jpg","cover.png",
                                  "folder.png","front.png","album.png","cover.jpeg","folder.jpeg"};
#define NAMES (sizeof(names)/sizeof(names[0]))

// The last folder searched (path through its '/') and its cover ("" = none).
static struct { char dir[256], cover[12]; } seen;

void cover_forget(void)
{
    seen.dir[0]='\0';
}

// art_find for a cover file, in one pass over the folder: a lookup per name
// reads the whole folder for every missing name, without art_yield.
// 1 = found, 0 = none, -1 = interrupted by art_yield.
static int cover_find(const char *path, art_src_t *src)
{
    const char *slash=strrchr(path,'/');
    size_t n=slash ? (size_t)(slash-path+1) : 0;
    if (strlen(path)>=sizeof(src->path)) return 0;
    src->offset=src->size=0;
    memcpy(src->path,path,n);
    if (n && n<sizeof(seen.dir) && !strncmp(seen.dir,path,n) && !seen.dir[n])
    {
        strcpy(src->path+n,seen.cover);
        return *seen.cover ? 1:0;
    }
    // "fat:/" is a volume; other folders open without the final '/'.
    bool volume=n<2 || path[n-2]==':';
    src->path[volume ? n : n-1]='\0';
    DIR *d=opendir(n ? src->path : ".");
    src->path[n]='\0';
    if (n) src->path[n-1]='/';
    if (!d) return 0;
    char best[12]="";
    unsigned rank=NAMES, bytes=0, count=0;
    bool stopped=false;
    struct dirent *e;
    while (rank && bytes<COVER_DIR_BYTES && (e=readdir(d)))
    {
        bytes+=cover_dir_bytes(e->d_name);
        if ((++count&15)==0 && art_yield && art_yield()) { stopped=true; break; }
        size_t len=strlen(e->d_name);
        if (e->d_type==DT_DIR || len>=sizeof(best) || n+len>=sizeof(src->path)) continue;
        for (unsigned i=0;i<rank;i++)
        {
            if (strcasecmp(e->d_name,names[i])) continue;
            // The name was just read, so this lookup reads no further.
            struct stat st;
            strcpy(src->path+n,e->d_name);
            if (!stat(src->path,&st) && S_ISREG(st.st_mode) && st.st_size>0)
            {
                rank=i;
                strcpy(best,e->d_name);
            }
            break;
        }
    }
    closedir(d);
    if (stopped) { art_last_error=-1; return -1; }
    strcpy(src->path+n,best);
    if (n && n<sizeof(seen.dir))
    {
        memcpy(seen.dir,path,n);
        seen.dir[n]='\0';
        strcpy(seen.cover,best);
    }
    return *best ? 1:0;
}

bool cover_load(const char *path, const track_info_t *info, uint16_t *out, int box, uint16_t bg)
{
    static art_src_t src;
    art_last_error=0;
    if (info && info->art_size && art_find(path,info,&src))
    {
        if (cover_render(&src,out,box,bg)) return true;
        if (art_last_error==-1) return false;
    }
    return cover_find(path,&src)>0 && cover_render(&src,out,box,bg);
}
