// Run in a disposable directory. Corrupt the device's reports independently
// of the generator, including a successful write with the wrong contents.
#include "storage.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static enum { OK, SHORT_WRITE, WRONG_DATA, WRONG_LENGTH, SHORT_READ } fault;
static size_t reads, writes;
// libnds 1.23 (fat_open) opens an existing file for O_CREAT|O_EXCL unless
// O_TRUNC is also given. NO_EXCL is a libc that never applies the flag.
static enum { POSIX, LIBNDS, NO_EXCL } libc;
static int lookup_error;
static unsigned creates;
int __real_open(const char *path, int flags, ...);
int __real_stat(const char *path, struct stat *st);
int __wrap_open(const char *path, int flags, ...)
{
    va_list args;
    va_start(args, flags);
    int mode = flags & O_CREAT ? va_arg(args, int) : 0;
    va_end(args);
    if (flags & O_CREAT) creates++;
    if (libc == NO_EXCL || (libc == LIBNDS && !(flags & O_TRUNC))) flags &= ~O_EXCL;
    return __real_open(path, flags, mode);
}
int __wrap_stat(const char *path, struct stat *st)
{
    if (lookup_error) { errno = lookup_error; return -1; }
    return __real_stat(path, st);
}
ssize_t __real_read(int fd, void *data, size_t n);
ssize_t __real_write(int fd, const void *data, size_t n);
ssize_t __wrap_read(int fd, void *data, size_t n)
{
    assert(n == 8192 && !((uintptr_t)data & 31) && !(lseek(fd,0,SEEK_CUR) & 511));
    if (++reads == 2 && fault == SHORT_READ) return __real_read(fd,data,13);
    return __real_read(fd,data,n);
}
ssize_t __wrap_write(int fd, const void *data, size_t n)
{
    assert(n && n <= 8192 && !((uintptr_t)data & 31) && !(lseek(fd,0,SEEK_CUR) & 511));
    if (++writes == 2)
    {
        if (fault == SHORT_WRITE) return __real_write(fd,data,512);
        if (fault == WRONG_DATA)
        {
            unsigned char c=*(const unsigned char *)data ^ 1;
            ssize_t r=__real_write(fd,data,n);
            assert(pwrite(fd,&c,1,8192)==1);
            return r;
        }
        if (fault == WRONG_LENGTH)
        {
            assert(__real_write(fd,data,n-1)==(ssize_t)n-1);
            return n;
        }
    }
    return __real_write(fd,data,n);
}

static uint8_t data[16384], result[16384];
static unsigned pass;
static bool generate(store_stream_t *s, const void *context)
{
    ++pass;
    size_t len=*(const size_t*)context;
    for (size_t i=0; i<len;)
    {
        size_t chunk=(i*97+3)%sizeof(data)+1;
        if (chunk>len-i) chunk=len-i;
        if (!store_append(s,data,chunk)) return false;
        i+=chunk;
    }
    return true;
}
static bool change(store_stream_t *s, const void *context)
{
    uint8_t version=++pass;
    return store_append(s,&version,1);
}
static bool cancel(store_stream_t *s, const void *context)
{
    assert(store_append(s,data,sizeof(data)));
    return false;
}
static bool bad(store_stream_t *s, const void *context)
{
    assert(store_append(s,data,sizeof(data)));
    assert(!store_append(s,NULL,1));
    return true; // Even if the generator ignores a write error, fail closed.
}

static void put(const char *name, const void *p, size_t n)
{
    FILE *f=fopen(name,"wb");
    assert(f && fwrite(p,1,n,f)==n && !fclose(f));
}
static bool same(const char *name, const void *p, size_t n)
{
    static uint8_t got[4096];
    FILE *f=fopen(name,"rb");
    assert(f);
    size_t k=fread(got,1,sizeof(got),f);
    assert(!fclose(f));
    return k==n && !memcmp(got,p,n);
}

// A taken name is never opened for writing, whatever the libc does with
// O_EXCL. The user's file may be longer, equal or shorter than the new one:
// writing over a longer one used to fail verification and then unlink it.
static void keeps_existing(void)
{
    static const char theirs[]="#EXTM3U\n#Original user playlist\nkeep.mp3\n";
    const char *name="Mix 1.m3u8", *other="Mix 2.m3u8", *folder="Mix 3.m3u8";
    const size_t mine[]={1,sizeof(theirs)-1,8193}, len=sizeof(theirs)-1;
    struct stat st;
    unsigned opened=0;
    unlink(name);
    unlink(other);
    rmdir(folder);
    for (libc=POSIX; libc<=NO_EXCL; libc++)
    {
        for (size_t i=0;i<sizeof(mine)/sizeof(*mine);i++)
        {
            put(name,theirs,len);
            pass=reads=writes=creates=0;
            errno=0;
            assert(!store_create_generated(name,generate,&mine[i]) && errno==EEXIST);
            assert(same(name,theirs,len));
            errno=0;
            assert(!store_create(name,data,mine[i]) && errno==EEXIST);
            assert(same(name,theirs,len));
            // Not generated, not written or read back.
            assert(!pass && !reads && !writes);
            opened+=creates;
        }
        assert(!mkdir(folder,0755));
        creates=0;
        errno=0;
        assert(!store_create(folder,data,1) && errno==EEXIST);
        assert(!__real_stat(folder,&st) && S_ISDIR(st.st_mode) && !rmdir(folder));
        opened+=creates;
        // A free name is created once, then it is protected like any other.
        pass=creates=0;
        assert(store_create_generated(other,generate,&mine[2]) && pass==1 && creates==1);
        assert(!__real_stat(other,&st) && st.st_size==(off_t)mine[2]);
        assert(!store_create_generated(other,generate,&mine[0]) && errno==EEXIST && pass==1);
        assert(!__real_stat(other,&st) && st.st_size==(off_t)mine[2] && !unlink(other));
        // The transactional internal save still commits through its own .tmp.
        assert(store_save("keep.dat",data,100+libc));
        assert(store_load("keep.dat",result,sizeof(result),false)==100+libc && !memcmp(result,data,100+libc));
    }
    assert(!unlink("keep.dat") && !unlink("keep.dat.bak"));
    // The lookup answers first: a taken name never reaches a creating open.
    assert(!opened);
    // Only ENOENT means the name is free. Any other lookup error fails
    // closed before a create, with or without a file of that name.
    lookup_error=EIO;
    pass=writes=creates=0;
    errno=0;
    assert(!store_create_generated(name,generate,&mine[0]) && errno==EIO && same(name,theirs,len));
    assert(!unlink(name));
    errno=0;
    assert(!store_create_generated(name,generate,&mine[0]) && errno==EIO);
    assert(!pass && !writes && !creates && access(name,F_OK) && errno==ENOENT);
    lookup_error=0;
    libc=POSIX;
}

int main(void)
{
    const char *out="playlist.m3u8", *state="recent.dat";
    for (size_t i=0;i<sizeof(data);i++) data[i]=(i*35) ^ (i>>8);
    unlink(out);
    unlink(state);
    unlink("recent.dat.bak");
    unlink("recent.dat.tmp");
    for (int i=SHORT_WRITE; i<=SHORT_READ; ++i)
    {
        fault=i; reads=writes=0;
        assert(!store_create(out,data,sizeof(data)) && errno!=EEXIST);
        assert(access(out,F_OK) && errno==ENOENT);
        if (i==SHORT_WRITE) assert(!reads && writes==2);
        if (i==SHORT_READ) assert(reads==2 && writes==2);
    }
    fault=OK;
    const size_t sizes[]={1,2,511,512,513,8168,8191,8192,8193,16384,4*1024*1024};
    for (size_t i=0;i<sizeof(sizes)/sizeof(*sizes);i++)
    {
        pass=reads=writes=0;
        assert(store_create_generated(out,generate,&sizes[i]) && pass==1);
        assert(reads==writes && writes==(sizes[i]+8191)/8192);
        assert(!store_create_generated(out,generate,&sizes[i]) && errno==EEXIST && pass==1);
        assert(!unlink(out));
    }
    size_t big=4*1024*1024+1;
    assert(!store_create_generated(out,generate,&big) && access(out,F_OK));
    assert(!store_create_generated(out,cancel,NULL) && access(out,F_OK));
    assert(!store_create_generated(out,bad,NULL) && access(out,F_OK));
    keeps_existing();
    assert(store_save(state,data,sizeof(data)));
    pass=0;
    assert(!store_save_generated(state,change,NULL) && pass==2);
    assert(store_load(state,result,sizeof(result),false)==sizeof(data) && !memcmp(result,data,sizeof(data)));
    assert(!store_save_generated(state,cancel,NULL));
    for (int i=SHORT_WRITE;i<=SHORT_READ;++i)
    {
        fault=i; reads=writes=0;
        assert(!store_save(state,data,sizeof(data)-24));
        fault=OK;
        assert(store_load(state,result,sizeof(result),false)==sizeof(data) && !memcmp(result,data,sizeof(data)));
    }
    size_t len=sizeof(result);
    pass=0;
    assert(store_save_generated(state,generate,&len) && pass==2);
    assert(store_load(state,result,sizeof(result),false)==len);
    assert(store_load("recent.dat.bak",result,sizeof(result),false)==sizeof(data) && !memcmp(data,result,sizeof(data)));
    assert(!store_first_number("not-a-dir", "DSi-", ".m3u8"));
    for (int i=0;i<=700;i++)
    {
        char name[48];
        snprintf(name,sizeof(name),"dSI-%04d.M3u8",i);
        if (i==396) continue;
        FILE *f=fopen(name,"wb");
        assert(f && !fclose(f));
    }
    assert(store_first_number(".","DSi-",".m3u8")==396);
    assert(store_first_number(".","DSi-",".txt")==1);
    for (int i=0;i<=700;i++)
    {
        char name[48];
        snprintf(name,sizeof(name),"dSI-%04d.M3u8",i);
        if (i!=396) assert(!unlink(name));
    }
    puts("Streaming PASS: 11 sizes, alignment, CRC, short I/O, unstable source, backup and no overwrite\n"
         "Exclusive create PASS: existing file and folder kept under POSIX, libnds and no-O_EXCL opens, lookup errors fail closed");
    return 0;
}
