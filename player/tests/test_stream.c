// Run in a disposable directory. Corrupt the device's reports independently
// of the generator, including a successful write with the wrong contents.
#include "storage.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static enum { OK, SHORT_WRITE, WRONG_DATA, WRONG_LENGTH, SHORT_READ } fault;
static size_t reads, writes;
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
    puts("Streaming PASS: 11 sizes, alignment, CRC, short I/O, unstable source, backup and no overwrite");
    return 0;
}
