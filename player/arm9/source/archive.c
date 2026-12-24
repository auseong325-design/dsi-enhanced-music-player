#include "archive.h"
#include <stdlib.h>
#include <string.h>

#define MAX_DIRECTORY (1024u*1024)
#define ENTRIES 4096u
#define BINS (ENTRIES*2)
#define ENCRYPTED 0x2041u
extern size_t music_zip_work(void);
extern bool music_zip_read(void *, bool (*)(void *,uint32_t,uint8_t *,size_t), void *,
                           uint32_t, uint32_t, uint8_t *, size_t, uint32_t, bool);

void archive_dispose(archive_t *ar)
{
    free(ar->bins);
    free(ar->files);
    free(ar->names);
    *ar=(archive_t){0};
}

static unsigned bin(const char *name)
{
    uint32_t h=2166136261u;
    while (*name) h=(h^(uint8_t)*name++)*16777619u;
    return h&(BINS-1);
}

int archive_find(const archive_t *ar, const char *name)
{
    if (!ar->bins) return -1;
    for (unsigned b=bin(name);ar->bins[b];b=(b+1)&(BINS-1))
    {
        unsigned i=ar->bins[b]-1;
        if (!strcmp(ar->files[i].path,name)) return (int)i;
    }
    return -1;
}

static bool directory(archive_t *ar, uint32_t pos, uint32_t size, unsigned count)
{
    if (!count || count>ENTRIES || size>MAX_DIRECTORY || size<46*count) return false;
    ar->files=calloc(count,sizeof(zip_file_t));
    ar->names=malloc(size-45*count);
    ar->bins=calloc(BINS,sizeof(uint16_t));
    if (!ar->files || !ar->names || !ar->bins) return false;
    ar->limit=pos;
    char *name=ar->names;
    unsigned left=size-45*count;
    for (unsigned i=0;i<count;i++)
    {
        if (!(i&63) && ar->src->pump) ar->src->pump();
        uint8_t h[46];
        if (view_cancelled() || size<46 || !view_read(ar->src,pos,h,46) ||
            view_u32(h)!=0x02014b50 || view_u16(h+34)!=0) return false;
        unsigned n=view_u16(h+28), step=46+n+view_u16(h+30)+view_u16(h+32);
        if (!n || n>511 || step>size || n>=left || !view_read(ar->src,pos+46,name,n) ||
            memchr(name,0,n)) return false;
        name[n]=0;
        for (unsigned k=0;k<n;k++) if (name[k]=='\\') name[k]='/';
        zip_file_t *f=&ar->files[i];
        *f=(zip_file_t){name, view_u32(h+42), view_u32(h+20), view_u32(h+24),
                        view_u32(h+16), view_u16(h+10), view_u16(h+8)};
        if (f->offset>ar->limit || f->packed>ar->limit-f->offset) return false;
        unsigned b=bin(name);
        while (ar->bins[b])
        {
            if (!strcmp(name,ar->files[ar->bins[b]-1].path)) return false;
            b=(b+1)&(BINS-1);
        }
        ar->bins[b]=i+1;
        name+=n+1;
        left-=n+1;
        pos+=step;
        size-=step;
    }
    ar->count=count;
    return true;
}

bool archive_open(archive_t *ar, view_stream_t *s)
{
    if (s->size<22) return false;
    unsigned n=s->size<65557 ? s->size : 65557, pos=0, size=0, count=0;
    uint8_t *tail=malloc(n);
    if (!tail) return false;
    if (view_read(s,s->size-n,tail,n))
    {
        for (int i=(int)n-22;i>=0;i--)
        {
            const uint8_t *h=tail+i;
            // Some writers leave bytes behind the end. The directory must
            // still stop right here.
            if (view_u32(h)!=0x06054b50 || view_u16(h+20)>n-i-22 ||
                view_u32(h+4) || view_u16(h+8)!=view_u16(h+10)) continue;
            pos=view_u32(h+16);
            size=view_u32(h+12);
            unsigned end=s->size-n+i;
            if (pos<=end && size==end-pos) {count=view_u16(h+10); break;}
        }
    }
    free(tail);
    ar->src=s;
    if (directory(ar,pos,size,count)) return true;
    archive_dispose(ar);
    return false;
}

static bool read_block(void *ctx, uint32_t pos, uint8_t *out, size_t n)
{
    view_stream_t *s=ctx;
    if (s->pump) s->pump();
    return !view_cancelled() && (!n || view_read(s,pos,out,n));
}

uint8_t *archive_read(archive_t *ar, unsigned i, uint32_t cap, size_t *length)
{
    if (i>=ar->count || view_cancelled()) return NULL;
    const zip_file_t *f=&ar->files[i];
    if (ar->tar)
    {
        if (!f->size || f->size>cap) return NULL;
        uint8_t *dst=malloc(f->size+1);
        if (!dst || !view_read(ar->src,f->offset,dst,f->size)) {free(dst);return NULL;}
        dst[f->size]=0;
        *length=f->size;
        return dst;
    }
    uint8_t header[30];
    if (!f->size || !f->packed || f->size>cap || f->packed>cap+65536 ||
        (f->method && f->method!=8) || (f->flags&ENCRYPTED) ||
        !view_read(ar->src,f->offset,header,30) || view_u32(header)!=0x04034b50 ||
        (view_u16(header+6)&ENCRYPTED) || view_u16(header+8)!=f->method) return NULL;
    unsigned start=f->offset+30+view_u16(header+26)+view_u16(header+28);
    if (start>ar->limit || f->packed>ar->limit-start) return NULL;
    uint8_t *dst=calloc(1,f->size+1);
    if (!dst) return NULL;
    void *work=f->method ? calloc(1,music_zip_work()) : NULL;
    bool ok=music_zip_read(ar->src,read_block,work,start,f->packed,dst,f->size,f->crc,f->method==8);
    free(work);
    if (!ok) { free(dst);return NULL; }
    *length=f->size;
    return dst;
}

extern int music_tar_header(const uint8_t *,char *,uint32_t *);
extern int music_tar_path(const uint8_t *,size_t,bool,char *);

// Grow only the directory. Do not read picture bodies to build the page list.
bool archive_tar(archive_t *ar, view_stream_t *s)
{
    typedef struct {uint8_t head[512];char name[512],extra[512];} buffers_t;
    if (s->size<1536 || (s->size&511)) return false;
    buffers_t *buf=calloc(1,sizeof(*buf));
    if (!buf) return false;
    ar->src=s;
    ar->tar=true;
    unsigned pos=0,used=0,cap=0,items=0;
    bool end=false;
    for (unsigned h=0;h<=ENTRIES*2 && s->size-pos>=512;h++)
    {
        if (!(h&31) && s->pump) s->pump();
        if (view_cancelled() || !view_read(s,pos,buf->head,512)) break;
        uint32_t size;
        int result=music_tar_header(buf->head,buf->name,&size);
        if (result==-1) break;
        pos+=512;
        if (result==-2)
        {
            // A valid archive ends with at least two zero blocks.
            end=ar->count && !buf->extra[0] && view_read(s,pos,buf->head,512) &&
                 music_tar_header(buf->head,buf->name,&size)==-2;
            break;
        }
        if (size>s->size-pos) break;
        unsigned off=pos;
        pos+=(size+511)&~511u;
        if (result<0)
        {
            if (!size || size>16384 || buf->extra[0]) break;
            uint8_t *p=malloc(size);
            bool ok=p && view_read(s,off,p,size) && music_tar_path(p,size,result==-3,buf->extra)>=0;
            free(p);
            if (!ok) break;
            continue;
        }
        char *name=buf->extra[0] ? buf->extra : buf->name;
        while (name[0]=='.' && name[1]=='/') name+=2;
        if (result>0 && size && *name)
        {
            if (ar->count>=ENTRIES) break;
            if (ar->count==items)
            {
                items=items ? items*2 : 32;
                zip_file_t *p=realloc(ar->files,items*sizeof(*ar->files));
                if (!p) break;
                ar->files=p;
            }
            unsigned n=strlen(name)+1;
            if (n>MAX_DIRECTORY-used) break;
            if (used+n>cap)
            {
                cap=cap ? cap*2 : 4096;
                char *p=realloc(ar->names,cap);
                if (!p) break;
                ar->names=p;
            }
            for (unsigned i=0;i<n;i++) ar->names[used++]=name[i]=='\\' ? '/' : name[i];
            ar->files[ar->count++]=(zip_file_t){.offset=off,.size=size,.packed=size};
        }
        buf->extra[0]=0;
    }
    free(buf);
    if (!end) {archive_dispose(ar);return false;}
    char *name=ar->names;
    for (unsigned i=0;i<ar->count;i++)
    {
        ar->files[i].path=name;
        name+=strlen(name)+1;
    }
    return true;
}
