// Host regression test for the DSi Music Link file service (files.twl.c).
// Runs only inside a private mkdtemp() folder under /tmp that stands in for
// the SD root. No socket, no TLS: link_client.fd starts at -1 and every
// player callback is a fixture. Failures are counted, not hidden.
#define _GNU_SOURCE
#include "link.h"
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static link_client c;
static char base[64];          // mkdtemp folder, no trailing slash
static unsigned failures, checks;
static unsigned starts, ends;
static enum link_result last_end;
static size_t info_size;
static unsigned last_control;
static bool control_ok=true;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; \
    fprintf(stderr,"FAIL %s:%d: %s -- ",__FILE__,__LINE__,#cond); \
    fprintf(stderr,__VA_ARGS__); fputc('\n',stderr); } } while (0)

// Every open of this program, including those of files.twl.c, comes here.
// libnds 1.23 (fat_open) opens an existing file for O_CREAT|O_EXCL unless
// O_TRUNC is also given. NO_EXCL is a libc that never applies the flag.
static enum { POSIX, LIBNDS, NO_EXCL } excl_model;
static unsigned exclusive_opens;
int open(const char *path, int flags, ...)
{
    va_list args;
    va_start(args,flags);
    int mode=flags&O_CREAT?va_arg(args,int):0;
    va_end(args);
    if ((flags&(O_CREAT|O_EXCL))==(O_CREAT|O_EXCL)) exclusive_opens++;
    if (excl_model==NO_EXCL || (excl_model==LIBNDS && !(flags&O_TRUNC))) flags&=~O_EXCL;
    return (int)syscall(SYS_openat,AT_FDCWD,path,flags,mode);
}

// The power goes at a change of the card: `cut` counts down, then the test
// goes on as if the console had been started again.
static int cut=-1, changes;
static jmp_buf power;
static void change(void)
{
    changes++;
    if (cut>=0 && !cut--) longjmp(power,1);
}
int rename(const char *from, const char *to)
{
    change();
    return (int)syscall(SYS_renameat,AT_FDCWD,from,AT_FDCWD,to);
}
int unlink(const char *path)
{
    change();
    return (int)syscall(SYS_unlinkat,AT_FDCWD,path,0);
}
int mkdir(const char *path, mode_t mode)
{
    change();
    return (int)syscall(SYS_mkdirat,AT_FDCWD,path,mode);
}
ssize_t write(int fd, const void *p, size_t n)
{
    // Half of a block may still arrive.
    if (cut==0 && fd>2) syscall(SYS_write,fd,p,n/2);
    if (fd>2) change();
    return syscall(SYS_write,fd,p,n);
}

// ---- Player fixtures -------------------------------------------------------
static int no_send(void *ctx, const unsigned char *p, size_t len)
{ (void)ctx;(void)p;(void)len; failures++; fprintf(stderr,"FAIL send called\n"); return -1; }
static int no_recv(void *ctx, unsigned char *p, size_t len)
{ (void)ctx;(void)p;(void)len; failures++; fprintf(stderr,"FAIL recv called\n"); return -1; }
static bool fx_wait(link_client *cl, bool w) { (void)cl;(void)w; return false; }
static void fx_phase(link_client *cl, enum link_phase p) { (void)cl;(void)p; }
static void fx_activity(link_client *cl) { (void)cl; }
static size_t fx_info(link_client *cl) { memset(cl->data,'i',info_size<=LINK_CHUNK?info_size:0); return info_size; }
static bool fx_control(link_client *cl, unsigned cmd) { (void)cl; last_control=cmd; return control_ok; }
static void fx_transfer(link_client *cl, bool start, enum link_result r)
{
    (void)cl;
    if (start) { starts++; CHECK(r==LINK_OK,"start result %d",r); }
    else { ends++; last_end=r; }
}

// ---- Filesystem helpers (all below base) ------------------------------------
static const char *at(const char *rel)
{
    static char buf[4][1200];
    static unsigned k;
    char *p=buf[k++&3];
    snprintf(p,sizeof(buf[0]),"%s/%s",base,rel);
    return p;
}
static bool present(const char *rel) { struct stat st; return !lstat(at(rel),&st); }
static void put_file(const char *rel, const void *p, size_t n)
{
    int fd=open(at(rel),O_WRONLY|O_CREAT|O_TRUNC,0644);
    if (fd<0 || write(fd,p,n)!=(ssize_t)n) { perror(rel); exit(2); }
    close(fd);
}
static void make_dir(const char *rel)
{
    if (mkdir(at(rel),0755) && errno!=EEXIST) { perror(rel); exit(2); }
}
static unsigned char *get_file(const char *rel, size_t *n)
{
    int fd=open(at(rel),O_RDONLY);
    if (fd<0) return NULL;
    struct stat st; fstat(fd,&st);
    unsigned char *p=malloc(st.st_size+1);
    *n=(size_t)st.st_size;
    if (read(fd,p,*n)!=(ssize_t)*n) { free(p); p=NULL; }
    close(fd);
    return p;
}
static bool same_file(const char *rel, const void *p, size_t n)
{
    size_t m; unsigned char *q=get_file(rel,&m);
    bool ok=q && m==n && !memcmp(p,q,n);
    free(q);
    return ok;
}
// Number of entries in the wifi scratch folder whose name ends in .part
static unsigned parts(void)
{
    DIR *d=opendir(at("_dsimusic/wifi"));
    unsigned k=0;
    if (!d) return 999;
    for (struct dirent *e; (e=readdir(d));)
        if (strstr(e->d_name,".part")) k++;
    closedir(d);
    return k;
}
static unsigned count_dir(const char *rel)
{
    DIR *d=opendir(at(rel));
    unsigned k=0;
    if (!d) return 999;
    for (struct dirent *e; (e=readdir(d));)
        if (strcmp(e->d_name,".") && strcmp(e->d_name,"..")) k++;
    closedir(d);
    return k;
}
static void sha(const void *p, size_t n, uint8_t out[32])
{
    if (mbedtls_sha256(p,n,out,0)) { fprintf(stderr,"sha256 failed\n"); exit(2); }
}

// ---- Protocol helpers -------------------------------------------------------
static enum link_result req(unsigned op, const void *p, size_t n, size_t *out)
{
    size_t dummy;
    if (!out) out=&dummy;
    if (p && n) memmove(c.data,p,n);
    return link_request(&c,op,n,out);
}
static enum link_result put(const char *rel, size_t rlen, uint32_t total)
{
    link_put32(c.data,total);
    memcpy(c.data+4,rel,rlen);
    size_t out=123;
    enum link_result r=link_request(&c,LINK_PUT,4+rlen,&out);
    CHECK(out==0,"PUT out %zu",out);
    return r;
}
// Full upload. digest==NULL means the right digest.
static enum link_result upload_n(const char *rel, size_t rlen, const void *buf, uint32_t len,
                                 const uint8_t *digest)
{
    enum link_result r=put(rel,rlen,len);
    if (r!=LINK_OK) return r;
    for (uint32_t done=0; done<len;)
    {
        uint32_t k=len-done>LINK_CHUNK?LINK_CHUNK:len-done;
        size_t out=1;
        r=req(LINK_SEND,(const uint8_t *)buf+done,k,&out);
        CHECK(out==0,"SEND out %zu",out);
        if (r!=LINK_OK) return r;
        done+=k;
    }
    uint8_t sum[32];
    if (digest) memcpy(sum,digest,32); else sha(buf,len,sum);
    return req(LINK_FINISH,sum,32,NULL);
}
static enum link_result upload(const char *rel, const void *buf, uint32_t len)
{
    return upload_n(rel,strlen(rel),buf,len,NULL);
}
// Full download into a malloc buffer; checks the digest reply.
static enum link_result download(const char *rel, unsigned char **buf, uint32_t *len)
{
    size_t out;
    *buf=NULL; *len=0;
    enum link_result r=req(LINK_GET,rel,strlen(rel),&out);
    if (r!=LINK_OK) return r;
    CHECK(out==4,"GET out %zu",out);
    uint32_t total=link_u32(c.data);
    unsigned char *p=malloc(total+1);
    uint32_t done=0;
    while (done<total)
    {
        r=req(LINK_READ,NULL,0,&out);
        if (r!=LINK_OK) { free(p); return r; }
        size_t want=total-done>LINK_CHUNK?LINK_CHUNK:total-done;
        CHECK(out==want,"READ out %zu want %zu",out,want);
        memcpy(p+done,c.data,out);
        done+=out;
    }
    r=req(LINK_DIGEST,NULL,0,&out);
    if (r!=LINK_OK) { free(p); return r; }
    CHECK(out==32,"DIGEST out %zu",out);
    uint8_t sum[32]; sha(p,total,sum);
    CHECK(!memcmp(sum,c.data,32),"download digest for %s",rel);
    *buf=p; *len=total;
    return LINK_OK;
}

// Listing collector
typedef struct { char name[LINK_NAME+1]; bool dir; uint32_t size; } entry;
static entry ents[1024];
static unsigned nents, pages;
static bool parse_page(size_t used)
{
    size_t i=0;
    while (i<used)
    {
        if (used-i<7) return false;
        const uint8_t *p=c.data+i;
        size_t len=p[5];
        if (p[0]>1 || p[6] || !len || used-i-7<len || nents>=1024) return false;
        entry *e=&ents[nents++];
        memcpy(e->name,p+7,len); e->name[len]=0;
        e->dir=p[0]; e->size=link_u32(p+1);
        i+=7+len;
    }
    return true;
}
static enum link_result list_all(const char *rel, size_t rlen)
{
    size_t out;
    nents=pages=0;
    enum link_result r=req(LINK_LIST,rel,rlen,&out);
    for (;;)
    {
        if (r!=LINK_OK && r!=LINK_AGAIN) return r;
        pages++;
        CHECK(out<=LINK_CHUNK,"page %zu bytes",out);
        CHECK(parse_page(out),"malformed page %u",pages);
        if (r==LINK_OK) return r;
        r=req(LINK_MORE,NULL,0,&out);
    }
}
static const entry *find(const char *name)
{
    for (unsigned i=0;i<nents;i++) if (!strcmp(ents[i].name,name)) return &ents[i];
    return NULL;
}

static int rm_cb(const char *p, const struct stat *s, int f, struct FTW *w)
{ (void)s;(void)f;(void)w; return remove(p); }

static void fill(unsigned char *p, size_t n, unsigned seed)
{
    for (size_t i=0;i<n;i++) p[i]=(unsigned char)(seed*131u + i*7u + (i>>9));
}

static void idle_ok(const char *where)
{
    CHECK(c.fd==-1,"fd open after %s",where);
    CHECK(!c.writing && !c.cancel,"flags after %s",where);
    CHECK(c.dir==NULL,"dir open after %s",where);
}

// ---- Tests ------------------------------------------------------------------
static void test_roundtrip(void)
{
    size_t out;
    // Root listing before any media folder: _dsimusic is never shown.
    CHECK(list_all("",0)==LINK_OK,"empty root list");
    CHECK(nents==0,"root entries %u",nents);

    static unsigned char song[3*LINK_CHUNK+777];
    fill(song,sizeof song,1);
    const char *name="music/노래 01.mp3";
    unsigned s0=starts,e0=ends;
    c.dirty=false;
    CHECK(upload(name,song,sizeof song)==LINK_OK,"upload");
    CHECK(starts==s0+1 && ends==e0+1 && last_end==LINK_OK,"transfer callbacks %u %u %d",starts-s0,ends-e0,last_end);
    CHECK(c.dirty,"dirty after upload");
    CHECK(same_file(name,song,sizeof song),"uploaded bytes");
    CHECK(parts()==0,"temp left %u",parts());
    idle_ok("upload");

    CHECK(list_all("",0)==LINK_OK && nents==1,"root list %u",nents);
    const entry *e=find("music");
    CHECK(e && e->dir && e->size==0,"music dir entry");

    CHECK(list_all("music",5)==LINK_OK,"list music");
    e=find("노래 01.mp3");
    CHECK(nents==1 && e && !e->dir && e->size==sizeof song,"music entry");

    unsigned char *got; uint32_t len;
    s0=starts; e0=ends;
    CHECK(download(name,&got,&len)==LINK_OK,"download");
    CHECK(got && len==sizeof song && !memcmp(got,song,len),"downloaded bytes");
    CHECK(starts==s0+1 && ends==e0+1 && last_end==LINK_OK,"download callbacks");
    free(got);
    CHECK(same_file(name,song,sizeof song),"source kept after download");
    idle_ok("download");

    // Exact multiple of a chunk.
    static unsigned char two[2*LINK_CHUNK];
    fill(two,sizeof two,2);
    CHECK(upload("music/two.flac",two,sizeof two)==LINK_OK,"exact chunks upload");
    CHECK(download("music/two.flac",&got,&len)==LINK_OK && len==sizeof two && !memcmp(got,two,len),"exact chunks dl");
    free(got);

    // Several smaller SENDs are fine as long as the sum matches.
    unsigned char small[1000]; fill(small,sizeof small,3);
    CHECK(put("inbox/a.txt",11,sizeof small)==LINK_OK,"put small");
    CHECK(req(LINK_SEND,small,1,&out)==LINK_OK,"send 1");
    CHECK(req(LINK_SEND,small+1,499,&out)==LINK_OK,"send 499");
    CHECK(req(LINK_SEND,small+500,500,&out)==LINK_OK,"send 500");
    uint8_t sum[32]; sha(small,sizeof small,sum);
    CHECK(req(LINK_FINISH,sum,32,&out)==LINK_OK,"finish small");
    CHECK(same_file("inbox/a.txt",small,sizeof small),"inbox bytes");
}

static void test_empty(void)
{
    size_t out;
    unsigned s0=starts,e0=ends;
    CHECK(upload("documents/empty.txt","",0)==LINK_OK,"empty upload");
    CHECK(starts==s0+1 && ends==e0+1 && last_end==LINK_OK,"empty callbacks");
    struct stat st;
    CHECK(!stat(at("documents/empty.txt"),&st) && S_ISREG(st.st_mode) && st.st_size==0,"empty file");
    CHECK(parts()==0,"empty temp");

    unsigned char *got; uint32_t len;
    CHECK(download("documents/empty.txt",&got,&len)==LINK_OK && len==0,"empty download");
    free(got);

    // An empty upload has nothing to SEND.
    CHECK(put("documents/empty2.txt",20,0)==LINK_OK,"empty put");
    CHECK(req(LINK_SEND,"x",1,&out)==LINK_INVALID,"send into empty");
    CHECK(last_end==LINK_INVALID && !present("documents/empty2.txt") && parts()==0,"empty abort cleanup");
    idle_ok("empty abort");

    // READ on an empty download is out of order; the source stays.
    CHECK(req(LINK_GET,"documents/empty.txt",19,&out)==LINK_OK && link_u32(c.data)==0,"get empty");
    CHECK(req(LINK_READ,NULL,0,&out)==LINK_INVALID && out==0,"read empty");
    CHECK(last_end==LINK_INVALID && present("documents/empty.txt"),"empty read abort");
    idle_ok("empty read");

    // Wrong digest for an empty file.
    uint8_t bad[32]={0};
    CHECK(upload_n("documents/empty3.txt",20,"",0,bad)==LINK_MISMATCH,"empty bad digest");
    CHECK(!present("documents/empty3.txt") && parts()==0,"empty bad digest cleanup");
}

static void test_digest_and_order(void)
{
    size_t out;
    unsigned char buf[5000]; fill(buf,sizeof buf,4);
    uint8_t sum[32]; sha(buf,sizeof buf,sum);

    // Wrong digest: no final file, no temp, session closed, next request works.
    uint8_t bad[32]; memcpy(bad,sum,32); bad[31]^=1;
    unsigned e0=ends;
    CHECK(upload_n("music/bad.mp3",13,buf,sizeof buf,bad)==LINK_MISMATCH,"bad digest");
    CHECK(ends==e0+1 && last_end==LINK_MISMATCH,"bad digest callback");
    CHECK(!present("music/bad.mp3") && parts()==0,"bad digest cleanup");
    idle_ok("bad digest");
    CHECK(req(LINK_INFO,NULL,0,&out)==LINK_OK,"request after mismatch");

    // FINISH before all bytes arrived.
    CHECK(put("music/short.mp3",15,sizeof buf)==LINK_OK,"put short");
    CHECK(req(LINK_SEND,buf,100,&out)==LINK_OK,"send part");
    CHECK(req(LINK_FINISH,sum,32,&out)==LINK_MISMATCH,"early finish");
    CHECK(!present("music/short.mp3") && parts()==0 && last_end==LINK_MISMATCH,"early finish cleanup");

    // More data than announced.
    CHECK(put("music/over.mp3",14,10)==LINK_OK,"put over");
    CHECK(req(LINK_SEND,buf,11,&out)==LINK_INVALID,"oversend");
    CHECK(!present("music/over.mp3") && parts()==0 && last_end==LINK_INVALID,"oversend cleanup");
    CHECK(put("music/over.mp3",14,10)==LINK_OK,"put over2");
    CHECK(req(LINK_SEND,buf,10,&out)==LINK_OK,"send all");
    CHECK(req(LINK_SEND,buf,1,&out)==LINK_INVALID,"send past end");
    CHECK(!present("music/over.mp3") && parts()==0,"past end cleanup");

    // Zero-length SEND and wrong FINISH size.
    CHECK(put("music/z.mp3",11,10)==LINK_OK,"put z");
    CHECK(req(LINK_SEND,NULL,0,&out)==LINK_INVALID,"send 0");
    CHECK(parts()==0,"send0 cleanup");
    CHECK(put("music/z.mp3",11,0)==LINK_OK,"put z0");
    uint8_t esum[33]={0}; sha("",0,esum);
    CHECK(req(LINK_FINISH,esum,31,&out)==LINK_INVALID,"finish 31");
    CHECK(put("music/z.mp3",11,0)==LINK_OK,"put z0 b");
    CHECK(req(LINK_FINISH,esum,33,&out)==LINK_INVALID,"finish 33");
    CHECK(!present("music/z.mp3") && parts()==0,"finish size cleanup");

    // Transfer opcodes with no transfer open.
    static const unsigned stray[]={LINK_SEND,LINK_FINISH,LINK_READ,LINK_DIGEST,LINK_MORE,0,LINK_THEME+1,99};
    for (unsigned i=0;i<sizeof stray/sizeof stray[0];i++)
    {
        unsigned s0=starts,e0b=ends;
        size_t n=stray[i]==LINK_FINISH?32:stray[i]==LINK_SEND?4:0;
        CHECK(req(stray[i],sum,n,&out)==LINK_INVALID && out==0,"stray op %u",stray[i]);
        CHECK(starts==s0 && ends==e0b,"stray op %u callbacks",stray[i]);
    }

    // Upload session: download/list/put opcodes abort it.
    static const unsigned during_put[]={LINK_READ,LINK_DIGEST,LINK_GET,LINK_PUT,LINK_LIST,LINK_MORE,LINK_INFO,LINK_CONTROL,LINK_PLAY,LINK_ENQUEUE,LINK_THEME};
    for (unsigned i=0;i<sizeof during_put/sizeof during_put[0];i++)
    {
        CHECK(put("music/mid.mp3",13,sizeof buf)==LINK_OK,"put mid");
        CHECK(req(LINK_SEND,buf,10,&out)==LINK_OK,"send mid");
        size_t n=during_put[i]==LINK_CONTROL?1:during_put[i]==LINK_GET||during_put[i]==LINK_LIST?5:0;
        if (during_put[i]==LINK_CONTROL) c.data[0]=1; else memcpy(c.data,"music",5);
        CHECK(link_request(&c,during_put[i],n,&out)==LINK_INVALID,"op %u during put",during_put[i]);
        CHECK(!present("music/mid.mp3") && parts()==0 && last_end==LINK_INVALID,"op %u cleanup",during_put[i]);
        idle_ok("op during put");
    }

    // Download session: upload opcodes abort it; source stays.
    static const unsigned during_get[]={LINK_SEND,LINK_FINISH,LINK_GET,LINK_PUT,LINK_LIST,LINK_INFO};
    put_file("music/src.mp3",buf,sizeof buf);
    for (unsigned i=0;i<sizeof during_get/sizeof during_get[0];i++)
    {
        CHECK(req(LINK_GET,"music/src.mp3",13,&out)==LINK_OK,"get src");
        CHECK(req(LINK_READ,NULL,0,&out)==LINK_OK && out==sizeof buf,"read src");
        size_t n=during_get[i]==LINK_FINISH?32:during_get[i]==LINK_SEND?4:during_get[i]==LINK_INFO?0:5;
        memcpy(c.data,"music",5);
        CHECK(link_request(&c,during_get[i],n,&out)==LINK_INVALID,"op %u during get",during_get[i]);
        CHECK(same_file("music/src.mp3",buf,sizeof buf) && last_end==LINK_INVALID,"op %u get cleanup",during_get[i]);
        idle_ok("op during get");
    }
    // READ with a payload, DIGEST early, READ past end.
    CHECK(req(LINK_GET,"music/src.mp3",13,&out)==LINK_OK,"get src2");
    CHECK(req(LINK_READ,"x",1,&out)==LINK_INVALID,"read with payload");
    CHECK(req(LINK_GET,"music/src.mp3",13,&out)==LINK_OK,"get src3");
    CHECK(req(LINK_DIGEST,NULL,0,&out)==LINK_MISMATCH && out==0,"early digest");
    CHECK(last_end==LINK_MISMATCH,"early digest end");
    CHECK(req(LINK_GET,"music/src.mp3",13,&out)==LINK_OK,"get src4");
    CHECK(req(LINK_READ,NULL,0,&out)==LINK_OK,"read src4");
    CHECK(req(LINK_DIGEST,"x",1,&out)==LINK_INVALID,"digest with payload");
    CHECK(req(LINK_GET,"music/src.mp3",13,&out)==LINK_OK,"get src5");
    CHECK(req(LINK_READ,NULL,0,&out)==LINK_OK,"read src5");
    CHECK(req(LINK_READ,NULL,0,&out)==LINK_INVALID,"read past end");
    CHECK(same_file("music/src.mp3",buf,sizeof buf),"src intact");
    idle_ok("download order");

    // Oversized request payload.
    CHECK(link_request(&c,LINK_INFO,LINK_CHUNK+1,&out)==LINK_INVALID && out==0,"n > chunk");
    CHECK(put("music/big.mp3",13,10)==LINK_OK,"put before oversize");
    CHECK(link_request(&c,LINK_SEND,LINK_CHUNK+1,&out)==LINK_INVALID,"send > chunk");
    CHECK(parts()==0 && last_end==LINK_INVALID,"oversize cleanup");
    // SEND of exactly LINK_CHUNK bytes is valid.
    static unsigned char full[LINK_CHUNK]; fill(full,sizeof full,9);
    CHECK(upload("music/full.mp3",full,sizeof full)==LINK_OK,"chunk-size upload");
    CHECK(same_file("music/full.mp3",full,sizeof full),"chunk-size bytes");
}

static void test_cancel(void)
{
    size_t out;
    unsigned char buf[3000]; fill(buf,sizeof buf,5);
    // CANCEL while idle is a no-op success; with a payload it is invalid.
    unsigned e0=ends;
    CHECK(req(LINK_CANCEL,NULL,0,&out)==LINK_OK && ends==e0,"idle cancel");
    CHECK(req(LINK_CANCEL,"x",1,&out)==LINK_INVALID && ends==e0,"cancel with payload");

    // Peer cancel during upload.
    CHECK(put("music/c.mp3",11,sizeof buf)==LINK_OK,"put cancel");
    CHECK(req(LINK_SEND,buf,1000,&out)==LINK_OK,"send cancel");
    CHECK(parts()==1,"temp exists mid upload");
    CHECK(req(LINK_CANCEL,NULL,0,&out)==LINK_OK,"cancel upload");
    CHECK(ends==e0+1 && last_end==LINK_STOP,"cancel end %d",last_end);
    CHECK(!present("music/c.mp3") && parts()==0,"cancel cleanup");
    idle_ok("cancel");
    // Cancelled name is free again.
    CHECK(upload("music/c.mp3",buf,sizeof buf)==LINK_OK && same_file("music/c.mp3",buf,sizeof buf),"reupload after cancel");

    // Peer cancel during download keeps the source.
    CHECK(req(LINK_GET,"music/c.mp3",11,&out)==LINK_OK,"get cancel");
    CHECK(req(LINK_CANCEL,NULL,0,&out)==LINK_OK && last_end==LINK_STOP,"cancel download");
    CHECK(same_file("music/c.mp3",buf,sizeof buf),"source after cancel");

    // CANCEL with a payload during upload is an error that still aborts.
    CHECK(put("music/c2.mp3",12,sizeof buf)==LINK_OK,"put c2");
    CHECK(req(LINK_CANCEL,"x",1,&out)==LINK_INVALID && last_end==LINK_INVALID,"cancel payload mid");
    CHECK(!present("music/c2.mp3") && parts()==0,"cancel payload cleanup");

    // Local (player side) cancel flag.
    CHECK(put("music/c3.mp3",12,sizeof buf)==LINK_OK,"put c3");
    CHECK(req(LINK_SEND,buf,10,&out)==LINK_OK,"send c3");
    c.cancel=true;
    CHECK(req(LINK_SEND,buf+10,10,&out)==LINK_STOP,"local cancel");
    CHECK(last_end==LINK_STOP && !present("music/c3.mp3") && parts()==0,"local cancel cleanup");
    idle_ok("local cancel");
    CHECK(req(LINK_GET,"music/c.mp3",11,&out)==LINK_OK,"get c local");
    c.cancel=true;
    CHECK(req(LINK_READ,NULL,0,&out)==LINK_STOP && out==0,"local cancel read");
    CHECK(same_file("music/c.mp3",buf,sizeof buf),"source after local cancel");
    // Local cancel then FINISH with the right digest still stops.
    CHECK(put("music/c4.mp3",12,10)==LINK_OK,"put c4");
    CHECK(req(LINK_SEND,buf,10,&out)==LINK_OK,"send c4");
    c.cancel=true;
    uint8_t sum[32]; sha(buf,10,sum);
    CHECK(req(LINK_FINISH,sum,32,&out)==LINK_STOP,"finish after local cancel");
    CHECK(!present("music/c4.mp3") && parts()==0,"c4 cleanup");

    // link_clear from the player (connection lost) mid upload.
    CHECK(put("music/c5.mp3",12,sizeof buf)==LINK_OK,"put c5");
    CHECK(req(LINK_SEND,buf,10,&out)==LINK_OK,"send c5");
    link_clear(&c,LINK_STOP);
    CHECK(!present("music/c5.mp3") && parts()==0 && last_end==LINK_STOP,"clear cleanup");
    idle_ok("clear");
    unsigned e1=ends;
    link_clear(&c,LINK_STOP);
    CHECK(ends==e1,"second clear is silent");
}

static void test_existing(void)
{
    size_t out;
    unsigned char mine[777]; fill(mine,sizeof mine,6);
    unsigned char theirs[999]; fill(theirs,sizeof theirs,7);
    make_dir("music");
    put_file("music/keep.mp3",mine,sizeof mine);

    unsigned s0=starts;
    CHECK(upload("music/keep.mp3",theirs,sizeof theirs)==LINK_EXISTS,"existing final");
    CHECK(starts==s0,"no transfer for existing");
    CHECK(same_file("music/keep.mp3",mine,sizeof mine) && parts()==0,"existing preserved");
    // Case variant on a case-sensitive host is a different name; on FAT it
    // would collide. Only record what the host does.
    // Existing directory with the target name.
    make_dir("music/adir.mp3");
    CHECK(upload("music/adir.mp3",theirs,sizeof theirs)==LINK_EXISTS,"existing dir");
    // Dangling symlink at the final name counts as existing? (host only)
    if (!symlink("nowhere",at("music/dangle.mp3")))
    {
        enum link_result r=upload("music/dangle.mp3",theirs,sizeof theirs);
        struct stat st;
        bool still_link=!lstat(at("music/dangle.mp3"),&st) && S_ISLNK(st.st_mode);
        CHECK(r==LINK_EXISTS && still_link,"do not overwrite symlink");
        unlink(at("music/dangle.mp3"));
        unlink(at("music/nowhere"));
    }

    // Target appears while the upload is in flight: FINISH must not replace it.
    CHECK(put("music/race.mp3",14,sizeof theirs)==LINK_OK,"put race");
    CHECK(req(LINK_SEND,theirs,sizeof theirs,&out)==LINK_OK,"send race");
    put_file("music/race.mp3",mine,sizeof mine);
    uint8_t sum[32]; sha(theirs,sizeof theirs,sum);
    CHECK(req(LINK_FINISH,sum,32,&out)==LINK_EXISTS,"race finish");
    CHECK(last_end==LINK_EXISTS,"race end %d",last_end);
    CHECK(same_file("music/race.mp3",mine,sizeof mine) && parts()==0,"race preserved");
    idle_ok("race");

    // Old partial and foreign files in the scratch folder are never touched.
    unsigned char old0[100], old1[50];
    fill(old0,sizeof old0,8); fill(old1,sizeof old1,9);
    put_file("_dsimusic/wifi/rx00.part",old0,sizeof old0);
    put_file("_dsimusic/wifi/rx01.part",old1,sizeof old1);
    put_file("_dsimusic/wifi/notes.txt","hello",5);
    CHECK(put("music/fresh.mp3",15,sizeof theirs)==LINK_OK,"put fresh");
    const char *t=strrchr(c.temp,'/');
    CHECK(t && !strcmp(t,"/rx02.part"),"temp slot %s",t?t:"(none)");
    CHECK(req(LINK_SEND,theirs,sizeof theirs,&out)==LINK_OK,"send fresh");
    CHECK(req(LINK_FINISH,sum,32,&out)==LINK_OK,"finish fresh");
    CHECK(same_file("music/fresh.mp3",theirs,sizeof theirs),"fresh bytes");
    CHECK(same_file("_dsimusic/wifi/rx00.part",old0,sizeof old0),"rx00 kept");
    CHECK(same_file("_dsimusic/wifi/rx01.part",old1,sizeof old1),"rx01 kept");
    CHECK(same_file("_dsimusic/wifi/notes.txt","hello",5),"notes kept");
    CHECK(!present("_dsimusic/wifi/rx02.part"),"rx02 gone");
    // Aborts also leave them alone.
    CHECK(upload_n("music/f2.mp3",12,theirs,sizeof theirs,(const uint8_t *)theirs)==LINK_MISMATCH,"f2 mismatch");
    CHECK(same_file("_dsimusic/wifi/rx00.part",old0,sizeof old0) &&
          same_file("_dsimusic/wifi/rx01.part",old1,sizeof old1) && parts()==2,"old parts after abort");

    // The same when the libc opens an existing file despite O_EXCL. A taken
    // slot, longer or shorter than the upload, is looked up and never opened.
    unsigned char big[2000];
    fill(big,sizeof big,10);
    put_file("_dsimusic/wifi/rx00.part",big,sizeof big);
    for (excl_model=POSIX; excl_model<=NO_EXCL; excl_model++)
    {
        char name[24];
        int m=(int)excl_model;
        snprintf(name,sizeof name,"music/model%d.mp3",m);
        exclusive_opens=0;
        CHECK(upload(name,theirs,sizeof theirs)==LINK_OK,"model %d upload",m);
        CHECK(exclusive_opens==1,"model %d exclusive opens %u",m,exclusive_opens);
        CHECK(same_file(name,theirs,sizeof theirs),"model %d bytes",m);
        CHECK(same_file("_dsimusic/wifi/rx00.part",big,sizeof big) &&
              same_file("_dsimusic/wifi/rx01.part",old1,sizeof old1) && parts()==2,"model %d old parts",m);
        unlink(at(name));
    }
    excl_model=POSIX;
    put_file("_dsimusic/wifi/rx00.part",old0,sizeof old0);

    // All 64 slots taken: refuse without touching any of them.
    char rel[64];
    for (unsigned i=2;i<64;i++)
    {
        snprintf(rel,sizeof rel,"_dsimusic/wifi/rx%02u.part",i);
        put_file(rel,&i,1);
    }
    s0=starts;
    unsigned e0=ends;
    CHECK(upload("music/nospace.mp3",theirs,sizeof theirs)==LINK_DISK,"slots full");
    CHECK(starts==s0 && ends==e0,"no transfer when slots full");
    CHECK(!present("music/nospace.mp3") && parts()==64,"slots full state");
    CHECK(same_file("_dsimusic/wifi/rx00.part",old0,sizeof old0),"rx00 after full");
    for (unsigned i=2;i<64;i++)
    {
        snprintf(rel,sizeof rel,"_dsimusic/wifi/rx%02u.part",i);
        unsigned char b=(unsigned char)i;
        CHECK(same_file(rel,&b,1),"slot %u kept",i);
        unlink(at(rel));
    }
    unlink(at("_dsimusic/wifi/rx00.part"));
    unlink(at("_dsimusic/wifi/rx01.part"));
    unlink(at("_dsimusic/wifi/notes.txt"));
    CHECK(parts()==0,"slots cleared");
    idle_ok("existing");
}

// Accepted and rejected names. PUT validates first; nothing must be created.
static void test_paths(void)
{
    size_t out;
    static const struct { const char *p; size_t n; } bad[]={
        {"",0},{"music",5},{"music/",6},{"/music/a.mp3",12},{"music//a.mp3",12},
        {"../a.mp3",8},{"music/../a.mp3",14},{"music/./a.mp3",13},{"music/..",8},
        {"music/a/../../b",15},{"./music/a.mp3",13},{"music\\a.mp3",11},{"music/a\\b.mp3",13},
        {"secret/a.mp3",12},{"_dsimusic/wifi/x.part",21},{"_dsimusic/a",11},{"musicx/a.mp3",12},
        {"musi/a.mp3",10},{"music /a.mp3",12},
        {"music/.hidden",13},{"music/.mp3",10},{"music/a.",8},{"music/a ",8},{"music/ a",8},
        {"music/a.mp3 ",12},{"music/a.mp3.",12},
        {"music/con",9},{"music/CON",9},{"music/con.mp3",13},{"music/con .mp3",14},{"music/nul.txt",13},
        {"music/aux",9},{"music/prn.x",11},{"music/com1.mp3",14},{"music/COM9",10},{"music/lpt0.txt",14},
        {"music/lpt\xc2\xb9.txt",15},{"music/com\xc2\xb2",11},{"music/com\xc2\xb3.a",13},
        {"music/conin$",12},{"music/CLOCK$.x",14},{"music/conout$.txt",17},
        {"music/a:b",9},{"music/a*b",9},{"music/a?b",9},{"music/a<b",9},{"music/a>b",9},
        {"music/a|b",9},{"music/a\"b",9},{"music/a\x01""b",9},{"music/a\x1f""b",9},{"music/a\x7f""b",9},
        {"music/a\0b",9},{"music/a.mp3\0",12},{"music/a\tb",9},{"music/a\nb",9},
        {"music/\xe2\x80\xae""3pm.exe",15},{"music/\xe2\x80\xaa""a",10},{"music/\xe2\x81\xa6""a",10},
        {"music/\xe2\x81\xa9""a",10},{"music/\xc0\xaf",8},{"music/\xc1\xbf",8},{"music/\xe0\x80\xaf",9},
        {"music/\xf0\x80\x80\xaf",10},{"music/\xed\xa0\x80",9},{"music/\xed\xbf\xbf",9},
        {"music/\xc2\x80",8},{"music/\xc2\x9f",8},{"music/\xc3\x28",8},{"music/\xea\xb0",8},
        {"music/a\xea",8},{"music/\xf4\x90\x80\x80",10},{"music/\xf5\x80\x80\x80",10},
        {"music/\xff",7},{"music/\x80",7},{"music/\xe2\x82",8},
        {"music\xef\xbc\x8f""a.mp3",13}, // fullwidth slash keeps it one segment
    };
    unsigned before=count_dir("");
    for (unsigned i=0;i<sizeof bad/sizeof bad[0];i++)
    {
        unsigned s0=starts;
        CHECK(put(bad[i].p,bad[i].n,1)==LINK_REJECTED,"PUT accepted bad path #%u",i);
        size_t m=bad[i].n;
        enum link_result g=req(LINK_GET,bad[i].p,m,&out);
        CHECK(g==LINK_REJECTED,"GET bad path #%u -> %d",i,g);
        CHECK(starts==s0,"transfer started for bad path #%u",i);
        idle_ok("bad path");
    }
    CHECK(count_dir("")==before,"root changed by rejected paths");
    CHECK(parts()==0,"temp from rejected paths");

    // LIST rejections.
    static const char *const badlist[]={"music/","/","/music",".","..","music/..","secret","_dsimusic",
                                        "_dsimusic/wifi","music//x","music/.hidden","music/con"};
    for (unsigned i=0;i<sizeof badlist/sizeof badlist[0];i++)
        CHECK(req(LINK_LIST,badlist[i],strlen(badlist[i]),&out)==LINK_REJECTED,"LIST %s",badlist[i]);

    // Accepted names (round trip each).
    static const char *const good[]={
        "music/노래.mp3","music/한글 제목 - 가수.flac","photo/사진.jpg","video/영상.mp4","books/책.txt",
        "documents/문서.pdf","inbox/받은 파일.bin","music/música.flac","music/日本語.mp3",
        "music/\xf0\x9f\x8e\xb5.mp3","music/\xc2\xa0nbsp.mp3","music/a.b.c.mp3","music/con1.mp3",
        "music/comx.mp3","music/nula.mp3","music/console.mp3","music/lpt.txt","music/com10.mp3",
        "music/a b.mp3","music/a$.mp3","music/[x] (y) {z} #1 & 'q'.mp3","MUSIC/upper.mp3",
        "Photo/mixed.jpg","music/-dash","music/a..b","music/\xef\xbf\xbd.mp3",
    };
    for (unsigned i=0;i<sizeof good/sizeof good[0];i++)
    {
        unsigned char b[3]={(unsigned char)i,1,2};
        CHECK(link_name(strchr(good[i],'/')+1),"link_name %s",good[i]);
        CHECK(upload(good[i],b,sizeof b)==LINK_OK,"upload %s",good[i]);
        CHECK(same_file(good[i],b,sizeof b),"bytes %s",good[i]);
        unsigned char *got; uint32_t len;
        CHECK(download(good[i],&got,&len)==LINK_OK && len==3 && got && !memcmp(got,b,3),"download %s",good[i]);
        free(got);
    }
    // link_name on bare names.
    CHECK(!link_name("") && !link_name(".") && !link_name("..") && !link_name("a/b"),"link_name basic");
    CHECK(link_name("노래") && !link_name("con") && !link_name("\xe2\x80\xae"),"link_name misc");

    // Upload into a nested folder is refused; download from one is allowed.
    CHECK(put("music/sub/a.mp3",15,1)==LINK_REJECTED,"nested put");
    make_dir("music/sub");
    put_file("music/sub/deep.mp3","deep",4);
    unsigned char *got; uint32_t len;
    CHECK(download("music/sub/deep.mp3",&got,&len)==LINK_OK && len==4 && !memcmp(got,"deep",4),"nested get");
    free(got);
    // Directory and missing file.
    CHECK(req(LINK_GET,"music/sub",9,&out)==LINK_DISK && out==0,"get dir");
    CHECK(req(LINK_GET,"music/missing.mp3",17,&out)==LINK_DISK && out==0,"get missing");
    idle_ok("get dir");
    // FIFO in a media folder must not block or be read.
    if (!mkfifo(at("music/pipe.mp3"),0644))
    {
        // open(O_RDONLY) on a FIFO without a writer blocks; run it in a child.
        pid_t pid=fork();
        if (!pid)
        {
            alarm(1);
            size_t o; memcpy(c.data,"music/pipe.mp3",14);
            enum link_result r=link_request(&c,LINK_GET,14,&o);
            _exit(r==LINK_DISK?0:10+r);
        }
        int st=0; waitpid(pid,&st,0);
        CHECK(WIFEXITED(st) && WEXITSTATUS(st)==0,"GET pipe blocked or succeeded");
    }
    put_file("_dsimusic/secret.bin","private",7);
    if (!symlink("../_dsimusic/secret.bin",at("music/escape.bin")))
    {
        enum link_result r=req(LINK_GET,"music/escape.bin",16,&out);
        if (r==LINK_OK) req(LINK_CANCEL,NULL,0,&out);
        CHECK(r==LINK_DISK,"refuse symlink");
        unlink(at("music/escape.bin"));
    }
    unlink(at("_dsimusic/secret.bin"));
}

// The drawer: new files only where the console itself keeps such files.
static void test_drawer(void)
{
    size_t out;
    unsigned char *got; uint32_t len;
    static const char *const bad[]={
        "drawer/a.txt","Drawer/2026-12","Drawer/Trash","Drawer/month.ini","Drawer/Todo.txt/a","Drawer/todo","Drawer/Days.txt2",
        "Drawer/Trash/1223-2114.txt","drawer/TRASH/a.txt","Drawer/Trash /a.txt","Drawer/Other/a.txt","Drawer/2026-1/a.txt",
        "Drawer/2026_12/a.txt","Drawer/2026-1a/a.txt","Drawer/202612-/a.txt","Drawer/2026-123/a.txt","Drawer/2026-12/sub/a.txt",
        "Drawer/undated/Trash/a.txt","Drawer/2026-12/../Trash/a.txt","Drawer/2026-12/..","Drawer/../music/a.mp3","Drawer/./Todo.txt",
        "Drawer/2026-12/","Drawer/2026-12//a.txt","Drawer//a.txt","Drawer/","Drawer","Drawer/2026-12/month.ini.dsnew",
        "Drawer/2026-12/a.DSOLD","Drawer/Todo.txt.dsnew","Drawer/2026-12/con.txt","Drawer/2026-12/.a","Drawer/2026-12/a\\b",
        "Drawerx/2026-12/a.txt","Drawe/2026-12/a.txt","music/2026-12/a.txt","music/Mixtapes/a.m3u8","photo/GIF/a.gif",
        "Drawer/\xef\xbc\x92""026-12/a.txt","Drawer/Mixtapes2/a.m3u8","Drawer/GI/a.gif","Drawer/GIFF/a.gif","_dsimusic/drawer.dat",
    };
    unsigned before=count_dir("");
    for (unsigned i=0;i<sizeof bad/sizeof bad[0];i++)
    {
        unsigned s0=starts;
        CHECK(put(bad[i],strlen(bad[i]),1)==LINK_REJECTED,"PUT accepted %s",bad[i]);
        CHECK(starts==s0,"transfer started for %s",bad[i]);
    }
    CHECK(count_dir("")==before && !present("Drawer") && parts()==0,"nothing made for refused names");
    // Every prefix of a good name is refused or stays in place.
    static const char whole[]="Drawer/2026-12/1223-2114.txt";
    for (size_t n=0;n<=14;n++) CHECK(put(whole,n,1)==LINK_REJECTED,"prefix %u",(unsigned)n);
    CHECK(!present("Drawer"),"prefixes made a folder");

    // The first file makes both folders.
    static const char *const good[]={
        "Drawer/2026-12/1223-2114.txt","Drawer/2026-12/month.ini","drawer/2026-11/그림.png","Drawer/undated/메모.txt","Drawer/UNDATED/b.txt",
        "Drawer/Stickers/stamp-001.png","Drawer/Mixtapes/민지에게.m3u8","Drawer/GIF/20261223-211455.gif","Drawer/Todo.txt","Drawer/days.TXT",
    };
    for (unsigned i=0;i<sizeof good/sizeof good[0];i++)
    {
        // This host is case-sensitive, FAT is not.
        char path[64];
        snprintf(path,sizeof path,"%s",good[i]);
        unsigned char b[3]={(unsigned char)i,7,9};
        CHECK(upload(path,b,sizeof b)==LINK_OK,"upload %s",path);
        CHECK(same_file(path,b,sizeof b),"bytes %s",path);
        CHECK(download(path,&got,&len)==LINK_OK && len==3 && got && !memcmp(got,b,3),"download %s",path);
        free(got);
        CHECK(put(path,strlen(path),3)==LINK_EXISTS && same_file(path,b,sizeof b),"never over %s",path);
    }
    CHECK(parts()==0,"slots cleared");
    // The bin is read like any other folder and never written.
    make_dir("Drawer/Trash");
    put_file("Drawer/Trash/old.txt","gone",4);
    CHECK(download("Drawer/Trash/old.txt",&got,&len)==LINK_OK && len==4 && !memcmp(got,"gone",4),"bin is readable");
    free(got);
    CHECK(put("Drawer/Trash/new.txt",20,1)==LINK_REJECTED && !present("Drawer/Trash/new.txt"),"bin is closed");
    CHECK(list_all("",0)==LINK_OK && find("Drawer"),"drawer in the root listing");
    CHECK(list_all("Drawer",6)==LINK_OK && find("2026-12") && find("Trash") && find("Todo.txt"),"drawer listing");
    CHECK(list_all("Drawer/2026-12",14)==LINK_OK && find("1223-2114.txt") && find("month.ini"),"month listing");
    // A month that is a file or leads elsewhere.
    put_file("Drawer/2025-01","x",1);
    CHECK(put("Drawer/2025-01/a.txt",20,1)==LINK_DISK,"file in place of a month");
    if (!symlink("../_dsimusic",at("Drawer/2025-02")))
    {
        CHECK(put("Drawer/2025-02/a.txt",20,1)==LINK_DISK && !present("_dsimusic/a.txt"),"month that is a link");
        CHECK(req(LINK_LIST,"Drawer/2025-02",14,&out)==LINK_DISK,"list a link");
        unlink(at("Drawer/2025-02"));
    }
    CHECK(parts()==0,"no scratch left");
    idle_ok("drawer");
}

static void test_lengths(void)
{
    size_t out;
    char rel[LINK_FULL+64], name[LINK_NAME+8];
    // ASCII segment: 240 accepted, 241 rejected.
    memset(name,'a',LINK_NAME); name[LINK_NAME]=0;
    memcpy(name+LINK_NAME-4,".mp3",4);
    snprintf(rel,sizeof rel,"music/%s",name);
    CHECK(upload(rel,"x",1)==LINK_OK,"240-byte name");
    CHECK(same_file(rel,"x",1),"240-byte bytes");
    char name2[LINK_NAME+8];
    memset(name2,'b',LINK_NAME+1); name2[LINK_NAME+1]=0;
    snprintf(rel,sizeof rel,"music/%s",name2);
    CHECK(put(rel,strlen(rel),1)==LINK_REJECTED,"241-byte name");
    CHECK(!link_name(name2),"link_name 241");
    name2[LINK_NAME]=0;
    CHECK(link_name(name2),"link_name 240");

    // Hangul: 80 syllables = 240 bytes accepted, 81 = 243 rejected.
    char h[LINK_NAME+8]; size_t k=0;
    for (unsigned i=0;i<80;i++) { memcpy(h+k,"\xea\xb0\x80",3); k+=3; } h[k]=0;
    snprintf(rel,sizeof rel,"music/%s",h);
    CHECK(upload(rel,"h",1)==LINK_OK,"80 hangul");
    CHECK(list_all("music",5)==LINK_OK && find(h) && find(h)->size==1,"80 hangul listed");
    char h81[LINK_NAME+8]; memcpy(h81,h,k); memcpy(h81+k,"\xea\xb0\x80",4);
    snprintf(rel,sizeof rel,"music/%s",h81);
    CHECK(put(rel,strlen(rel),1)==LINK_REJECTED,"81 hangul");
    // Multibyte char crossing the 240 limit: 238 ASCII + one 3-byte char = 241.
    memset(name,'c',238); memcpy(name+238,"\xea\xb0\x80",4);
    snprintf(rel,sizeof rel,"music/%s",name);
    CHECK(put(rel,strlen(rel),1)==LINK_REJECTED,"241 with split char");

    // Path total: 460 accepted for GET/LIST, 461 rejected.
    char dir[LINK_NAME+1]; memset(dir,'d',LINK_NAME); dir[LINK_NAME]=0;
    snprintf(rel,sizeof rel,"music/%s",dir);
    make_dir(rel);
    size_t pre=strlen(rel)+1;                // "music/<240>/"
    size_t fl=LINK_PATH-pre;                 // 213
    memset(name,'f',fl); name[fl]=0;
    snprintf(rel,sizeof rel,"music/%s/%s",dir,name);
    CHECK(strlen(rel)==LINK_PATH,"len %zu",strlen(rel));
    put_file(rel,"460",3);
    unsigned char *got; uint32_t len;
    CHECK(download(rel,&got,&len)==LINK_OK && len==3 && !memcmp(got,"460",3),"460-byte path");
    free(got);
    char name461[LINK_NAME+1]; memset(name461,'g',fl+1); name461[fl+1]=0;
    char rel461[LINK_FULL+64]; snprintf(rel461,sizeof rel461,"music/%s/%s",dir,name461);
    put_file(rel461,"461",3);
    CHECK(req(LINK_GET,rel461,strlen(rel461),&out)==LINK_REJECTED,"461-byte path");
    // Listing that folder shows the 460 entry, hides the 461 one.
    snprintf(rel,sizeof rel,"music/%s",dir);
    CHECK(list_all(rel,strlen(rel))==LINK_OK,"list long dir");
    CHECK(nents==1 && find(name) && !find(name461),"long dir entries %u",nents);
    // A LIST path of exactly 460 and of 461.
    char ldir[LINK_NAME+1]; memset(ldir,'e',fl); ldir[fl]=0;
    snprintf(rel,sizeof rel,"music/%s/%s",dir,ldir);
    make_dir(rel);
    CHECK(list_all(rel,strlen(rel))==LINK_OK && nents==0,"list 460");
    snprintf(rel,sizeof rel,"music/%s/%sX",dir,ldir);
    CHECK(req(LINK_LIST,rel,strlen(rel),&out)==LINK_REJECTED,"list 461");
}

static unsigned slices;
static bool stop_list(void) { ++slices; return false; }

static void test_pages(void)
{
    size_t out;
    // 300 short names: page cut by the 160-entry scan limit.
    make_dir("photo");
    char rel[600];
    for (unsigned i=0;i<300;i++) { snprintf(rel,sizeof rel,"photo/p%03u.jpg",i); put_file(rel,&i,i%5); }
    make_dir("photo/album");
    make_dir("photo/.hidden");
    put_file("photo/.dot.jpg","x",1);
    put_file("photo/bad:name.jpg","x",1);
    put_file("photo/trail.","x",1);
    put_file("photo/con.jpg","x",1);
    put_file("photo/\xff.jpg","x",1);
    mkfifo(at("photo/fifo.jpg"),0644);
    bool made_link=!symlink("p000.jpg",at("photo/link.jpg"));
    c.listing_slice=stop_list;
    CHECK(req(LINK_LIST,"photo",5,&out)==LINK_STOP && out==0 && !c.dir && slices==1,"stop long directory");
    c.listing_slice=NULL;
    CHECK(list_all("photo",5)==LINK_OK,"list photo");
    CHECK(pages>=2,"photo pages %u",pages);
    unsigned files=0, dirs=0;
    for (unsigned i=0;i<nents;i++)
    {
        for (unsigned j=0;j<i;j++) CHECK(strcmp(ents[i].name,ents[j].name),"duplicate %s",ents[i].name);
        if (ents[i].dir) dirs++; else files++;
    }
    CHECK(find("album") && find("album")->dir && find("album")->size==0,"album entry");
    CHECK(!find(".hidden") && !find(".dot.jpg") && !find("bad:name.jpg") && !find("trail.") &&
          !find("con.jpg") && !find("\xff.jpg") && !find("fifo.jpg") && !find(".") && !find(".."),"filtered names");
    const entry *p7=find("p007.jpg");
    CHECK(p7 && p7->size==2,"p007 size");
    // The POSIX backend must omit symbolic links.
    bool link=find("link.jpg")!=NULL;
    CHECK(!made_link || !link,"hide symlinks");
    // photo/사진.jpg came from test_paths.
    CHECK(find("사진.jpg") && files==301u+(unsigned)link && dirs==1,"photo counts files %u dirs %u",files,dirs);
    fprintf(stderr,"NOTE photo: %u pages, symlink made=%d listed=%d\n",pages,made_link,link);

    // 100 names of 240 bytes: page cut by size.
    make_dir("books");
    char name[LINK_NAME+1];
    for (unsigned i=0;i<100;i++)
    {
        memset(name,'n',LINK_NAME); name[LINK_NAME]=0;
        snprintf(name,LINK_NAME+1,"%03u",i); name[3]='n';
        snprintf(rel,sizeof rel,"books/%s",name);
        put_file(rel,"b",1);
    }
    CHECK(list_all("books",5)==LINK_OK,"list books");
    // books/책.txt came from test_paths.
    CHECK(nents==101 && find("책.txt") && pages>=2,"books entries %u pages %u",nents,pages);
    unsigned longs=0;
    for (unsigned i=0;i<nents;i++)
        if (strlen(ents[i].name)==LINK_NAME) { longs++; CHECK(ents[i].size==1,"book %u",i); }
    CHECK(longs==100,"long books %u",longs);

    // video/영상.mp4 came from test_paths; an empty folder lists as one empty page.
    CHECK(list_all("video",5)==LINK_OK && nents==1 && find("영상.mp4") && pages==1,"video list");
    make_dir("video/empty");
    CHECK(list_all("video/empty",11)==LINK_OK && nents==0 && pages==1,"empty folder");

    // Listing state: MORE after the end, interleaved request, payload on MORE.
    CHECK(req(LINK_MORE,NULL,0,&out)==LINK_INVALID,"MORE after end");
    CHECK(req(LINK_LIST,"photo",5,&out)==LINK_AGAIN,"photo page 1");
    CHECK(req(LINK_INFO,NULL,0,&out)==LINK_OK,"info between pages");
    CHECK(c.dir==NULL,"dir closed by other op");
    CHECK(req(LINK_MORE,NULL,0,&out)==LINK_INVALID,"MORE after other op");
    CHECK(req(LINK_LIST,"photo",5,&out)==LINK_AGAIN,"photo page 1b");
    CHECK(req(LINK_MORE,"x",1,&out)==LINK_INVALID && c.dir==NULL,"MORE with payload");
    CHECK(req(LINK_LIST,"photo",5,&out)==LINK_AGAIN,"photo page 1c");
    CHECK(req(LINK_LIST,"books",5,&out)==LINK_AGAIN,"restart list books");
    CHECK(req(LINK_CANCEL,NULL,0,&out)==LINK_OK && c.dir==NULL,"cancel closes listing");
    // Upload while a listing is open closes the listing and works.
    CHECK(req(LINK_LIST,"photo",5,&out)==LINK_AGAIN,"photo page 1d");
    CHECK(upload("photo/new.jpg","n",1)==LINK_OK && c.dir==NULL,"put during listing");
    CHECK(req(LINK_LIST,"documents/missing",17,&out)==LINK_DISK,"list missing dir");
    CHECK(req(LINK_LIST,"music/노래.mp3",strlen("music/노래.mp3"),&out)==LINK_DISK,"list a file");
    idle_ok("pages");

    // Root listing: only media folders; files and other folders hidden.
    put_file("root.mp3","r",1);
    make_dir("Music2");
    make_dir("inbox");
    CHECK(list_all("",0)==LINK_OK,"root list");
    static const char *const want[]={"music","photo","video","books","documents","inbox"};
    unsigned seen=0;
    for (unsigned i=0;i<6;i++) if (find(want[i]) && find(want[i])->dir) seen++;
    // MUSIC and Photo were created by case-variant uploads above.
    CHECK(seen==6,"root media seen %u",seen);
    CHECK(!find("_dsimusic") && !find("root.mp3") && !find("Music2"),"root filtered");
    bool upper=find("MUSIC")!=NULL;
    fprintf(stderr,"NOTE root: %u entries, case-variant MUSIC listed=%d\n",nents,upper);
}

static unsigned track_count;
static bool fx_track(link_client *cl, bool play)
{
    const char *name=play?"music/한글.Mp3":"music/album/sideB.FlAc";
    CHECK(strcmp(cl->final,at(name))==0,"resolved media path");
    ++track_count;
    return control_ok;
}

static void test_tracks(void)
{
    size_t out;
    const char *song="music/한글.Mp3", *next="music/album/sideB.FlAc";
    make_dir("music/album");
    put_file(song,"a",1);
    put_file(next,"b",1);
    put_file("music/file.txt","c",1);
    CHECK(req(LINK_PLAY,song,strlen(song),&out)==LINK_REJECTED,"no player");
    c.track=fx_track;
    CHECK(req(LINK_PLAY,song,strlen(song),&out)==LINK_OK && out==0,"play");
    CHECK(req(LINK_ENQUEUE,next,strlen(next),&out)==LINK_OK && out==0,"queue");
    control_ok=false;
    CHECK(req(LINK_ENQUEUE,next,strlen(next),&out)==LINK_EMPTY,"full queue");
    control_ok=true;
    static const char *bad[]={"", "root.mp3", "/music/abc.mp3", "music/../x.mp3",
        "_dsimusic/test.flac", "music/.hidden.mp3", "music/file.txt", "music/file.txt.mp3.exe"};
    for (unsigned i=0;i<sizeof bad/sizeof *bad;i++)
        CHECK(req(LINK_PLAY,bad[i],strlen(bad[i]),&out)==LINK_REJECTED && !out,"bad track");
    CHECK(req(LINK_ENQUEUE,"music/a\0b.mp3",13,&out)==LINK_REJECTED,"track with NUL");
    CHECK(req(LINK_PLAY,"music/miss.mp3",14,&out)==LINK_DISK,"missing track");
    make_dir("music/dir.flac");
    CHECK(req(LINK_ENQUEUE,"music/dir.flac",14,&out)==LINK_DISK,"queue directory");
    CHECK(track_count==3,"unexpected player callback");
    idle_ok("tracks");
}

static size_t fx_theme(link_client *client)
{
    if (!client->data[0]) memcpy(client->data,"crystal",8);
    return !strcmp((char *)client->data,"absent") ? SIZE_MAX : strlen((char *)client->data);
}

static void test_misc(void)
{
    size_t out;
    CHECK(req(LINK_THEME,NULL,0,&out)==LINK_INVALID && !out,"no theme support");
    c.theme=fx_theme;
    CHECK(req(LINK_THEME,NULL,0,&out)==LINK_OK && out==7 && !memcmp(c.data,"crystal",7),"current theme");
    CHECK(req(LINK_THEME,"pop_1",5,&out)==LINK_OK && out==5,"theme");
    CHECK(req(LINK_THEME,"absent",6,&out)==LINK_REJECTED && !out,"theme missing");
    CHECK(req(LINK_THEME,"a\0b",3,&out)==LINK_REJECTED,"NUL in theme");
    CHECK(req(LINK_THEME,"a/b",3,&out)==LINK_REJECTED,"path in theme");
    CHECK(req(LINK_THEME,"_a",2,&out)==LINK_REJECTED,"private theme");
    CHECK(req(LINK_THEME,"abcdefghijklmnopqrstuvwxyzabcdef",32,&out)==LINK_INVALID,"theme too long");
    info_size=10;
    CHECK(req(LINK_INFO,NULL,0,&out)==LINK_OK && out==10,"info");
    info_size=LINK_CHUNK;
    CHECK(req(LINK_INFO,NULL,0,&out)==LINK_OK && out==LINK_CHUNK,"info max");
    info_size=LINK_CHUNK+1;
    CHECK(req(LINK_INFO,NULL,0,&out)==LINK_INVALID && out==0,"info too big");
    info_size=0;
    CHECK(req(LINK_INFO,"x",1,&out)==LINK_INVALID,"info payload");
    uint8_t cmd=1;
    CHECK(req(LINK_CONTROL,&cmd,1,&out)==LINK_OK && last_control==1,"control 1");
    cmd=10; CHECK(req(LINK_CONTROL,&cmd,1,&out)==LINK_OK && last_control==10,"control 10");
    cmd=0;  CHECK(req(LINK_CONTROL,&cmd,1,&out)==LINK_INVALID,"control 0");
    cmd=11; CHECK(req(LINK_CONTROL,&cmd,1,&out)==LINK_INVALID,"control 11");
    CHECK(req(LINK_CONTROL,"\1\1",2,&out)==LINK_INVALID,"control 2 bytes");
    control_ok=false; cmd=3;
    CHECK(req(LINK_CONTROL,&cmd,1,&out)==LINK_EMPTY,"control empty");
    control_ok=true;
    // Absolute seek and volume: 1 command byte and a little-endian value.
    uint8_t abs_cmd[6]={LINK_SEEK_TO,0x10,0x27,0,0,0};
    CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_OK && last_control==LINK_SEEK_TO && !out,"seek to 10 s");
    link_put32(abs_cmd+1,LINK_SEEK_MAX);
    CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_OK,"seek max");
    link_put32(abs_cmd+1,LINK_SEEK_MAX+1);
    CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_INVALID,"seek beyond a day");
    CHECK(req(LINK_CONTROL,abs_cmd,1,&out)==LINK_INVALID,"seek without value");
    CHECK(req(LINK_CONTROL,abs_cmd,6,&out)==LINK_INVALID,"seek long payload");
    abs_cmd[0]=LINK_VOLUME_TO;
    for (int db=LINK_VOLUME_MUTE;db<=0;db++)
    {
        link_put32(abs_cmd+1,(uint32_t)db);
        CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_OK && last_control==LINK_VOLUME_TO,"volume range");
    }
    link_put32(abs_cmd+1,1);
    CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_INVALID,"volume above 0 dB");
    link_put32(abs_cmd+1,(uint32_t)(LINK_VOLUME_MUTE-1));
    CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_INVALID,"volume below mute");
    abs_cmd[0]=1;
    CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_INVALID,"relative command with value");
    abs_cmd[0]=13;
    CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_INVALID,"unknown absolute command");
    control_ok=false; abs_cmd[0]=LINK_SEEK_TO; link_put32(abs_cmd+1,0);
    CHECK(req(LINK_CONTROL,abs_cmd,5,&out)==LINK_EMPTY,"seek without a song");
    control_ok=true;

    // Sizes beyond INT32_MAX.
    unsigned s0=starts;
    CHECK(put("music/huge.mp3",14,0x80000000u)==LINK_REJECTED,"put 2GiB");
    CHECK(put("music/huge.mp3",14,0xffffffffu)==LINK_REJECTED,"put 4GiB-1");
    CHECK(starts==s0 && !present("music/huge.mp3") && parts()==0,"huge put state");
    // Short PUT payloads.
    CHECK(req(LINK_PUT,"\1\0\0",3,&out)==LINK_INVALID,"put n<4");
    CHECK(req(LINK_PUT,"\1\0\0\0",4,&out)==LINK_REJECTED,"put no path");
    // Sparse file over 2 GiB: not listed, not readable.
    int fd=open(at("music/sparse.bin"),O_WRONLY|O_CREAT|O_TRUNC,0644);
    if (fd>=0 && !ftruncate(fd,(off_t)0x80000000u))
    {
        close(fd);
        CHECK(req(LINK_GET,"music/sparse.bin",16,&out)==LINK_DISK,"get >2GiB");
        CHECK(list_all("music",5)==LINK_OK && !find("sparse.bin"),"sparse hidden");
        unlink(at("music/sparse.bin"));
    }
    else { if (fd>=0) close(fd); fprintf(stderr,"NOTE sparse file skipped\n"); }
    // Free-space refusal cannot be forced on host tmpfs without a mount; skipped.
    idle_ok("misc");
}

// ---- Matching with the PC (match.twl.c) --------------------------------------
static bool in_player;
static bool fx_playing(link_client *cl) { (void)cl; return in_player; }
static unsigned record_op;
static size_t record_n;
static enum link_result fx_record(link_client *cl, unsigned op, size_t n, size_t *out)
{
    record_op=op;
    record_n=n;
    if (op==LINK_HELLO) { memset(cl->data,0,LINK_HELLO_SIZE); cl->data[0]=LINK_VERSION; *out=LINK_HELLO_SIZE; }
    if (op==LINK_TRASH && link_exists(cl->final))
    {
        if (!(cl->flags&LINK_REPLACE)) return LINK_EXISTS;
        char to[LINK_FULL+20];
        snprintf(to,sizeof to,"%sDrawer/Trash%s",cl->root,strrchr(cl->final,'/'));
        return rename(cl->final,to)?LINK_DISK:LINK_OK;
    }
    return LINK_OK;
}
static enum link_result begin(const char *rel, const void *buf, uint32_t len, unsigned flags, uint32_t *have)
{
    uint8_t body[37+LINK_PATH+40];
    size_t out, n=strlen(rel);
    if (n>LINK_PATH+40) n=LINK_PATH+40;
    link_put32(body,len);
    body[4]=(uint8_t)flags;
    sha(buf,len,body+5);
    memcpy(body+37,rel,n);
    enum link_result r=req(LINK_OPEN,body,37+n,&out);
    while (r==LINK_AGAIN)
    {
        CHECK(out==4 && link_u32(c.data)<len,"progress %zu",out);
        r=req(LINK_MORE,NULL,0,&out);
    }
    if (r!=LINK_OK) return r;
    CHECK(out==4,"OPEN out %zu",out);
    *have=link_u32(c.data);
    return LINK_OK;
}
static unsigned sent_bytes;
// Sends what is missing, at most `blocks` of it, then ends the session.
static enum link_result match(const char *rel, const void *buf, uint32_t len, unsigned flags, int blocks)
{
    uint32_t have;
    size_t out;
    enum link_result r=begin(rel,buf,len,flags,&have);
    if (r!=LINK_OK) return r;
    CHECK(have<=len,"have %u of %u",have,len);
    while (have<len)
    {
        if (!blocks--) { link_clear(&c,LINK_STOP); return LINK_STOP; }
        uint32_t k=len-have>LINK_CHUNK?LINK_CHUNK:len-have;
        r=req(LINK_SEND,(const uint8_t *)buf+have,k,&out);
        if (r!=LINK_OK) return r;
        have+=k;
        sent_bytes+=k;
    }
    r=req(LINK_FINISH,NULL,0,&out);
    CHECK(r!=LINK_OK || out==4,"FINISH out %zu",out);
    return r;
}

static void test_match_resume(void)
{
    static unsigned char song[40*LINK_CHUNK+777], other[2*LINK_CHUNK+5];
    fill(song,sizeof song,21);
    fill(other,sizeof other,22);
    const char *name="music/가수/앨범/01 곡.mp3";
    // Cut after every block, each time a little further. Nothing is sent twice.
    unsigned tries=0;
    sent_bytes=0;
    enum link_result r;
    while ((r=match(name,song,sizeof song,0,3))==LINK_STOP)
    {
        CHECK(!present(name) && parts()==1,"half a song has a name");
        idle_ok("cut");
        if (++tries>40) break;
    }
    CHECK(r==LINK_OK && same_file(name,song,sizeof song) && parts()==0,"resumed %d after %u",r,tries);
    CHECK(tries==13 && sent_bytes==sizeof song,"%u tries, %u bytes",tries,sent_bytes);
    CHECK(match(name,song,sizeof song,0,99)==LINK_EXISTS && parts()==0,"not without leave");

    // The card kept less than was written, or something else.
    CHECK(match("music/b.mp3",song,sizeof song,0,30)==LINK_STOP,"cut");
    char part[LINK_FULL];
    strcpy(part,c.temp);
    CHECK(!truncate(part,5*LINK_CHUNK+100),"truncate");
    sent_bytes=0;
    CHECK(match("music/b.mp3",song,sizeof song,0,99)==LINK_OK && same_file("music/b.mp3",song,sizeof song),"shorter part");
    CHECK(sent_bytes==sizeof song-5*LINK_CHUNK-100,"sent %u",sent_bytes);
    CHECK(match("music/damaged.mp3",song,sizeof song,0,30)==LINK_STOP,"cut");
    int fd=open(part,O_WRONLY);
    CHECK(fd>=0 && pwrite(fd,"x",1,100)==1 && !close(fd),"damage");
    CHECK(match("music/damaged.mp3",song,sizeof song,0,99)==LINK_MISMATCH,"damaged part");
    CHECK(!present("music/damaged.mp3") && parts()==0,"damaged part left");
    idle_ok("damaged part");
    CHECK(match("music/damaged.mp3",song,sizeof song,0,99)==LINK_OK,"again from the start");
    // A part longer than the file is not one of it.
    CHECK(match("music/d.mp3",song,sizeof song,0,1)==LINK_STOP && !truncate(part,sizeof song+1),"longer");
    CHECK(match("music/d.mp3",song,sizeof song,0,99)==LINK_OK && same_file("music/d.mp3",song,sizeof song),"longer part");
    CHECK(match("documents/none.txt","",0,0,0)==LINK_OK && present("documents/none.txt"),"empty file");

    // Replacing. The old file is kept only where the PC asks for it.
    CHECK(match("music/b.mp3",other,sizeof other,LINK_REPLACE,99)==LINK_OK && same_file("music/b.mp3",other,sizeof other),"replace");
    CHECK(count_dir("_dsimusic/trash/music")==0,"nothing kept");
    CHECK(match("music/b.mp3",song,sizeof song,LINK_REPLACE|LINK_KEEP,99)==LINK_OK,"replace and keep");
    CHECK(same_file("_dsimusic/trash/music/b.mp3",other,sizeof other),"kept");
    CHECK(match("music/b.mp3",other,sizeof other,LINK_REPLACE|LINK_KEEP,99)==LINK_OK,"replace and keep");
    CHECK(same_file("_dsimusic/trash/music/b (2).mp3",song,sizeof song),"kept beside it");
    in_player=true;
    CHECK(match("music/b.mp3",song,sizeof song,LINK_REPLACE,99)==LINK_OK && same_file("_dsimusic/trash/music/b (3).mp3",other,sizeof other),"the song in the player stays readable");
    in_player=false;
    make_dir("music/folder.mp3");
    CHECK(match("music/folder.mp3",other,sizeof other,LINK_REPLACE,99)==LINK_EXISTS,"a folder stays");

    // Out of order
    size_t out;
    uint32_t have;
    CHECK(begin("music/e.mp3",other,sizeof other,0,&have)==LINK_OK && !have,"open");
    CHECK(req(LINK_FINISH,NULL,0,&out)==LINK_INVALID && parts()==1,"too early");
    CHECK(begin("music/e.mp3",other,sizeof other,0,&have)==LINK_OK,"open");
    CHECK(req(LINK_MORE,NULL,0,&out)==LINK_INVALID,"nothing to read again");
    CHECK(begin("music/e.mp3",other,sizeof other,0,&have)==LINK_OK,"open");
    uint8_t digest[32]; sha(other,sizeof other,digest);
    CHECK(req(LINK_FINISH,digest,32,&out)==LINK_INVALID,"the older FINISH");
    CHECK(begin("music/e.mp3",other,sizeof other,0,&have)==LINK_OK && req(LINK_CANCEL,NULL,0,&out)==LINK_OK && parts()==1,"cancel keeps the part");
    CHECK(match("music/e.mp3",other,sizeof other,0,99)==LINK_OK && parts()==0,"after a cancel");
    CHECK(begin("music/e.mp3",other,sizeof other,8,&have)==LINK_REJECTED,"unknown flag");

    // Unfinished uploads do not pile up.
    for (int i=0;i<20;i++)
    {
        unsigned char block[600];
        fill(block,sizeof block,100+i);
        snprintf(part,sizeof part,"music/part %02d.mp3",i);
        CHECK(begin(part,block,sizeof block,0,&have)==LINK_OK,"part %d",i);
        link_clear(&c,LINK_STOP);
    }
    CHECK(parts()==8,"parts %u",parts());
    DIR *d=opendir(at("_dsimusic/wifi"));
    for (struct dirent *e;(e=readdir(d));)
        if (strstr(e->d_name,".part")) { snprintf(part,sizeof part,"_dsimusic/wifi/%s",e->d_name); unlink(at(part)); }
    closedir(d);
}

static void test_match_power(void)
{
    static unsigned char was[LINK_CHUNK+9], now[70*LINK_CHUNK+3];
    fill(was,sizeof was,31);
    fill(now,sizeof now,32);
    const char *name="music/x/power.mp3", *old="_dsimusic/trash/music/x/power.mp3";
    volatile int steps=0;
    for (volatile int flags=0;flags<=3;flags++)
        for (volatile int k=0;;k++)
        {
            unlink(at(name));
            unlink(at(old));
            make_dir("music/x");
            if (flags) put_file(name,was,sizeof was);
            if (flags==LINK_KEEP) unlink(at(name));
            cut=k;
            volatile bool done=false;
            if (!setjmp(power)) { CHECK(match(name,now,sizeof now,flags,999)==LINK_OK,"upload"); done=true; }
            cut=-1;
            if (!done)
            {
                // Never half a song under its name, and the old one is somewhere.
                bool fresh=same_file(name,now,sizeof now), before=same_file(name,was,sizeof was);
                CHECK(!present(name) || fresh || before,"cut %d: mixed",k);
                if (flags&LINK_REPLACE)
                {
                    CHECK(fresh || before || same_file(old,was,sizeof was),"cut %d: lost",k);
                    if (flags&LINK_KEEP) CHECK(before || same_file(old,was,sizeof was),"cut %d: not kept",k);
                }
                if (c.fd>=0) close(c.fd);
                mbedtls_sha256_free(&c.sha);
                c.fd=-1;
                c.dir=NULL;
                c.keep=c.writing=c.cancel=false;
                ends=starts;
                if (!fresh)
                    CHECK(match(name,now,sizeof now,flags,999)==LINK_OK,"cut %d: next try",k);
                CHECK(same_file(name,now,sizeof now) && parts()==0,"cut %d: after the next try",k);
                if (flags==(LINK_REPLACE|LINK_KEEP)) CHECK(same_file(old,was,sizeof was),"cut %d: old one kept",k);
            }
            else { steps+=k; CHECK(k>70,"flags %d: %d steps",flags,k); break; }
        }
    unlink(at(name));
    unlink(at(old));
    printf("test_files: power cut at %d steps of an upload\n",steps);
}

static void test_match_cards(void)
{
    size_t out;
    CHECK(req(LINK_HELLO,"\1",1,&out)==LINK_OK && out==LINK_HELLO_SIZE && c.data[0]==LINK_VERSION,"hello");
    CHECK(req(LINK_HELLO,"\0",1,&out)==LINK_INVALID && req(LINK_HELLO,NULL,0,&out)==LINK_INVALID,"hello without a version");
    CHECK(req(LINK_RESUME,NULL,0,&out)==LINK_OK && record_op==LINK_RESUME && !record_n,"resume");
    CHECK(req(LINK_HEARD,NULL,0,&out)==LINK_INVALID && req(LINK_NOTE,NULL,0,&out)==LINK_INVALID,"empty records");
    CHECK(req(LINK_HEARD,"#",1,&out)==LINK_OK && record_op==LINK_HEARD && record_n==1,"heard");
    c.record=NULL;
    CHECK(req(LINK_HELLO,"\1",1,&out)==LINK_INVALID,"no records");
    c.record=fx_record;
    CHECK(req(LINK_BOOK,NULL,0,&out)==LINK_OK && record_op==LINK_BOOK && !record_n,"book");
    CHECK(req(LINK_BOOK+1,NULL,0,&out)==LINK_INVALID && req(LINK_SONG,NULL,0,&out)==LINK_INVALID,"later request");

    // Listing with dates
    make_dir("music/dated");
    char name[64];
    for (int i=0;i<300;i++)
    {
        snprintf(name,sizeof name,"music/dated/%03d.mp3",i);
        put_file(name,name,(size_t)(i%50));
        struct timespec t[2]={{1700000000+i*2,0},{1700000000+i*2,0}};
        CHECK(!utimensat(AT_FDCWD,at(name),t,0),"date");
    }
    unsigned seen=0;
    int rounds=0;
    for (enum link_result r=req(LINK_FOLDER,"music/dated",11,&out);;r=req(LINK_MORE,NULL,0,&out),rounds++)
    {
        CHECK(r==LINK_OK || r==LINK_AGAIN,"folder %d",r);
        for (size_t i=0;i<out;)
        {
            const uint8_t *p=c.data+i;
            size_t len=p[9]|p[10]<<8;
            char want[16];
            int k=atoi((const char *)p+11);
            snprintf(want,sizeof want,"%03d.mp3",k);
            CHECK(!p[0] && len==7 && !memcmp(p+11,want,7) && link_u32(p+1)==(uint32_t)k%50 && link_u32(p+5)==1700000000u+(uint32_t)k*2,"entry %d",k);
            i+=11+len;
            seen++;
        }
        if (r!=LINK_AGAIN) break;
    }
    CHECK(seen==300 && rounds>=1,"%u entries in %d",seen,rounds);

    // The trash
    CHECK(req(LINK_TRASH,"music/dated/007.mp3",19,&out)==LINK_OK && !present("music/dated/007.mp3") && present("_dsimusic/trash/music/dated/007.mp3"),"trash");
    put_file("music/dated/007.mp3","again",5);
    CHECK(req(LINK_TRASH,"music/dated/007.mp3",19,&out)==LINK_OK && same_file("_dsimusic/trash/music/dated/007 (2).mp3","again",5),"trash twice");
    CHECK(req(LINK_TRASH,"music/dated/007.mp3",19,&out)==LINK_DISK,"gone already");
    CHECK(req(LINK_TRASH,"music/dated",11,&out)==LINK_DISK && present("music/dated"),"folders stay");
    // The drawer has its own, and a list that knows about its files: both are
    // the record's business, never _dsimusic/trash.
    uint32_t there;
    make_dir("Drawer/2026-12");
    make_dir("Drawer/Trash");
    put_file("Drawer/2026-12/page.txt","before",6);
    CHECK(match("Drawer/2026-12/page.txt","after!!",7,LINK_REPLACE,999)==LINK_OK && record_op==LINK_TRASH && !record_n,"page replaced");
    CHECK(same_file("Drawer/2026-12/page.txt","after!!",7) && same_file("Drawer/Trash/page.txt","before",6) && !present("_dsimusic/trash/Drawer"),"old page");
    CHECK(begin("Drawer/2026-12/late.txt","mine",4,0,&there)==LINK_OK && req(LINK_SEND,"mine",4,&out)==LINK_OK,"late page");
    put_file("Drawer/2026-12/late.txt","theirs",6);
    CHECK(req(LINK_FINISH,NULL,0,&out)==LINK_EXISTS && same_file("Drawer/2026-12/late.txt","theirs",6),"written meanwhile");
    CHECK(req(LINK_TRASH,"Drawer/2026-12/late.txt",23,&out)==LINK_OK && same_file("Drawer/Trash/late.txt","theirs",6),"into the drawer's trash");
    CHECK(req(LINK_TRASH,"Drawer/2026-12/late.txt",23,&out)==LINK_DISK,"page gone already");
    record_op=0;
    CHECK(req(LINK_FOLDER,"music/dated",11,&out)==LINK_AGAIN && !record_op && req(LINK_CANCEL,NULL,0,&out)==LINK_OK,"no record for music");
    CHECK(req(LINK_FOLDER,"Drawer/2026-12",14,&out)==LINK_OK && record_op==LINK_FOLDER && record_n==14 && out>=11+8,"cut saves first %zu",out);
    static const char *const closed[]={"_dsimusic/wifi/random.dat","_dsimusic/heard/2026-12.dat","music","../music/a.mp3","music/../a.mp3",
        "Drawer/2026-12/month.ini","drawer/undated/MONTH.INI","Drawer/Trash/late.txt","Drawer/2026-12/page.txt.dsnew","system/a.mp3","music/a/b/c/d/e/f/g/h.mp3","music//a.mp3",""};
    for (unsigned i=0;i<sizeof(closed)/sizeof(*closed);i++)
    {
        uint32_t have;
        CHECK(req(LINK_TRASH,closed[i],strlen(closed[i]),&out)==LINK_REJECTED,"trash %s",closed[i]);
        if (*closed[i]) CHECK(begin(closed[i],"x",1,3,&have)==LINK_REJECTED,"open %s",closed[i]);
    }

    // Fingerprints
    static unsigned char big[600001];
    fill(big,sizeof big,41);
    static const uint32_t sizes[]={0,1,LINK_CHUNK,196608,196609,500000,600001};
    for (unsigned i=0;i<sizeof(sizes)/sizeof(*sizes);i++)
    {
        uint32_t n=sizes[i];
        put_file("music/sum.mp3",big,n);
        static unsigned char all[4+196608];
        size_t k=4;
        link_put32(all,n);
        if (n<=196608) { memcpy(all+4,big,n); k+=n; }
        else
        {
            memcpy(all+k,big,65536); k+=65536;
            memcpy(all+k,big+((n/2-32768)&~511u),65536); k+=65536;
            memcpy(all+k,big+n-65536,65536); k+=65536;
        }
        uint8_t want[32];
        sha(all,k,want);
        CHECK(req(LINK_SUM,"music/sum.mp3",13,&out)==LINK_OK && out==36 && link_u32(c.data)==n && !memcmp(c.data+4,want,32),"sum of %u",n);
    }
    CHECK(req(LINK_SUM,"music/none.mp3",14,&out)==LINK_DISK && req(LINK_SUM,"_dsimusic/wifi/random.dat",25,&out)==LINK_REJECTED,"no sum");

    // What was heard can be read, nothing else beside it.
    make_dir("_dsimusic/heard");
    put_file("_dsimusic/heard/2026-12.dat","heard",5);
    put_file("_dsimusic/heard/2026-12.dat.bak","older",5);
    unsigned char *got; uint32_t len;
    CHECK(download("_dsimusic/heard/2026-12.dat",&got,&len)==LINK_OK && len==5 && !memcmp(got,"heard",5),"heard");
    free(got);
    CHECK(download("_dsimusic/heard/2026-12.dat.bak",&got,&len)==LINK_OK && len==5,"the one before");
    free(got);
    CHECK(req(LINK_FOLDER,"_dsimusic/heard",15,&out)==LINK_OK && out==2*11+11+15,"months %zu",out);
    static const char *const hidden[]={"_dsimusic/heard/2026-12.txt","_dsimusic/heard/2026-1x.dat","_dsimusic/heard/2026-12.dat.old","_dsimusic/heardx2026-12.dat",
        "_dsimusic/heard.dat","_dsimusic/wifi/pairing.dat","_dsimusic/heard/","_dsimusic/heard/../wifi/x"};
    for (unsigned i=0;i<sizeof(hidden)/sizeof(*hidden);i++)
        CHECK(req(LINK_GET,hidden[i],strlen(hidden[i]),&out)==LINK_REJECTED,"get %s",hidden[i]);
    CHECK(req(LINK_FOLDER,"_dsimusic",9,&out)==LINK_REJECTED && req(LINK_LIST,"_dsimusic/wifi",14,&out)==LINK_REJECTED,"folders");
    CHECK(upload("_dsimusic/heard/2026-11.dat","x",1)==LINK_REJECTED,"no upload there");
    idle_ok("match");
}

int main(void)
{
    strcpy(base,"/tmp/dsim-files-XXXXXX");
    if (!mkdtemp(base)) { perror("mkdtemp"); return 2; }
    memset(&c,0,sizeof c);
    c.fd=-1;
    int n=snprintf(c.root,sizeof c.root,"%s/",base);
    if (n<0 || n>=(int)sizeof c.root) return 2;
    c.send=no_send; c.recv=no_recv; c.io=NULL;
    c.wait=fx_wait; c.phase=fx_phase; c.activity=fx_activity;
    c.info=fx_info; c.control=fx_control; c.transfer=fx_transfer;
    c.record=fx_record; c.playing=fx_playing;
    // Registered by the PC side: only the scratch folder exists.
    make_dir("_dsimusic");
    make_dir("_dsimusic/wifi");
    CHECK(((uintptr_t)c.packet&31)==0,"packet alignment");
    CHECK(((uintptr_t)c.data&31)==0 && ((uintptr_t)c.pairing&31)==0,"DLDI read alignment");

    test_roundtrip();
    test_empty();
    test_digest_and_order();
    test_cancel();
    test_existing();
    test_paths();
    test_drawer();
    test_lengths();
    test_pages();
    test_tracks();
    test_misc();
    test_match_resume();
    test_match_power();
    test_match_cards();

    link_clear(&c,LINK_STOP);
    CHECK(starts==ends,"unbalanced transfers %u/%u",starts,ends);
    nftw(base,rm_cb,16,FTW_DEPTH|FTW_PHYS);
    printf("test_files: %u checks, %u failures\n",checks,failures);
    return failures?1:0;
}
