#include "ebook.h"
#include "archive.h"
#include "browser.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define TEXT_MAX (2u<<20)
#define ENTRY_MAX 4096u
#define INDEX_SIZE (ENTRY_MAX*2)
enum { PLAIN, MARKUP, FB2, DOCX, ODT, RTF, POCKET, PICTURES, PALM };
typedef bool (*link_fn)(void *, unsigned,const uint8_t *,size_t,const uint8_t *,size_t);
typedef bool (*pump_fn)(void);
extern bool music_ebook_links(const uint8_t *,size_t,unsigned,void *,link_fn,pump_fn);
extern int music_ebook_text(const uint8_t *,size_t,uint8_t *,size_t,unsigned,const uint16_t *,pump_fn);
extern size_t music_palm_read(void *,bool (*)(void *,uint32_t,uint8_t *,size_t),uint32_t,
                              uint8_t *,uint8_t *,size_t,unsigned *,pump_fn);
extern size_t music_pocket_text(const uint8_t *,size_t,uint8_t *,size_t,uint32_t *,unsigned *,pump_fn);
extern int music_document(const uint8_t *,size_t,char *,size_t,const uint16_t *,void (*)(void));
extern const uint16_t cp949_table[];

typedef struct {
    const uint8_t *key;
    uint16_t len;
    int16_t index;
} manifest_t;

struct ebook {
    view_stream_t *file;
    archive_t ar;
    uint16_t *order;
    manifest_t *manifest;
    unsigned kind, count, items;
    int found, base, nav;
    uint16_t *chapters;
    char *titles;
    char url[512];
};

static void (*service)(void);
static bool pump(void)
{
    if (service) service();
    return !view_cancelled();
}

static bool extension(const char *path, const char *suffix)
{
    size_t n=strlen(path), k=strlen(suffix);
    return n>k && !strcasecmp(path+n-k,suffix);
}

static int hex(unsigned b)
{
    if (b>='0' && b<='9') return b-'0';
    b|=32;
    return b>='a' && b<='f' ? (int)(b-'a'+10) : -1;
}

// OCF references are relative to the package or content document. Resolve
// components inside this archive only. Absolute paths and schemes are invalid.
static int resolve(ebook_t *b, const uint8_t *s, size_t len)
{
    if (!len || s[0]=='/' || s[0]=='\\') return -1;
    char *url=b->url;
    size_t k=0;
    if (b->base>=0)
    {
        const char *name=b->ar.files[b->base].path, *last=strrchr(name,'/');
        if (last) {k=(size_t)(last+1-name); memcpy(url,name,k);}
    }
    size_t start=k;
    for (size_t i=0;i<=len;i++)
    {
        bool end=i==len || s[i]=='#' || s[i]=='?';
        unsigned c=end ? '/' : s[i];
        if (c=='%')
        {
            if (i+2>=len) return -1;
            int a=hex(s[i+1]), v=hex(s[i+2]);
            if (a<0 || v<0) return -1;
            c=16*a+v;
            i+=2;
        }
        else if (c=='&' && len-i>=5 && !memcmp(s+i,"&amp;",5)) i+=4;
        if (c<32 || c==':' || c=='\\' || k>=sizeof(b->url)-1) return -1;
        if (c!='/') {url[k++]=c;continue;}
        if (k==start+2 && url[start]=='.' && url[start+1]=='.')
        {
            if (!start) return -1;
            k=start-1;
            while (k && url[k-1]!='/') k--;
        }
        else if (k==start+1 && url[start]=='.') k=start;
        else if (k>start && !end) url[k++]='/';
        start=k;
        if (end) break;
    }
    url[k]=0;
    return archive_find(&b->ar,url);
}

static bool book_link(void *ctx, unsigned pass, const uint8_t *key, size_t n,
                      const uint8_t *path, size_t len)
{
    ebook_t *b=ctx;
    if (pass==0 || pass==3) {b->found=resolve(b,path,len); return true;}
    if (pass==4)
    {
        if (n || b->nav<0) b->nav=resolve(b,path,len);
        return true;
    }
    if (pass==5)
    {
        int id=resolve(b,path,len);
        if (id>=0 && b->chapters[id])
        {
            char *dst=b->titles+(b->chapters[id]-1)*64;
            if (!*dst)
            {
                if (n>63) {n=63;while (n && (key[n]&0xc0)==0x80) n--;}
                memcpy(dst,key,n);
            }
        }
        return true;
    }
    unsigned slot=0;
    if (!n) return false;
    for (size_t i=0;i<n;i++) slot=(slot*31+key[i])&(INDEX_SIZE-1);
    while (b->manifest[slot].key)
    {
        const manifest_t *m=&b->manifest[slot];
        if (n==m->len && !memcmp(key,m->key,n))
        {
            if (pass!=2 || m->index<0 || b->count==ENTRY_MAX) return false;
            b->order[b->count++]=m->index;
            return true;
        }
        slot=(slot+1)&(INDEX_SIZE-1);
    }
    if (pass!=1 || ++b->items>ENTRY_MAX) return false;
    b->manifest[slot]=(manifest_t){key,n,resolve(b,path,len)};
    return true;
}

static bool epub(ebook_t *b)
{
    size_t n;
    int root=archive_find(&b->ar,"META-INF/container.xml");
    if (root<0) return false;
    uint8_t *xml=archive_read(&b->ar,root,65536,&n);
    b->nav=b->base=b->found=-1;
    bool ok=xml && music_ebook_links(xml,n,0,b,book_link,pump) && b->found>=0;
    free(xml);
    if (!ok) return false;
    b->base=b->found;
    xml=archive_read(&b->ar,b->base,1024*1024,&n);
    b->order=calloc(ENTRY_MAX,sizeof(*b->order));
    b->manifest=calloc(INDEX_SIZE,sizeof(manifest_t));
    ok=xml && b->order && b->manifest && music_ebook_links(xml,n,1,b,book_link,pump) &&
       music_ebook_links(xml,n,2,b,book_link,pump) && b->count;
    free(b->manifest);
    b->manifest=NULL;
    free(xml);
    if (ok && b->nav>=0)
    {
        b->titles=calloc(b->count,64);
        b->chapters=calloc(b->ar.count,sizeof(uint16_t));
        if (b->titles && b->chapters)
        {
            for (unsigned i=0;i<b->count;i++) b->chapters[b->order[i]]=i+1;
            b->base=b->nav;
            xml=archive_read(&b->ar,b->nav,256*1024,&n);
            if (xml) music_ebook_links(xml,n,5,b,book_link,pump);
            free(xml);
        }
        free(b->chapters);
        b->chapters=NULL;
    }
    return ok;
}

// Compare numeric runs without converting to a fixed-size integer.
static int natural(const char *a,const char *b)
{
    while (*a && *b)
    {
        if (*a>='0' && *a<='9' && *b>='0' && *b<='9')
        {
            while (*a=='0') a++;
            while (*b=='0') b++;
            unsigned i=0,j=0;
            while (a[i]>='0' && a[i]<='9') i++;
            while (b[j]>='0' && b[j]<='9') j++;
            if (i!=j) return i<j ? -1 : 1;
            int d=memcmp(a,b,i);
            if (d) return d;
            a+=i;b+=j;
        }
        else
        {
            unsigned ca=(uint8_t)*a++, cb=(uint8_t)*b++;
            if (ca>='A' && ca<='Z') ca+=32;
            if (cb>='A' && cb<='Z') cb+=32;
            if (ca!=cb) return ca<cb ? -1 : 1;
        }
    }
    return (int)(uint8_t)*a-(int)(uint8_t)*b;
}

static bool hwpx_section(const char *name)
{
    static const char prefix[]="Contents/section";
    if (strncasecmp(name,prefix,sizeof(prefix)-1)) return false;
    const char *p=name+sizeof(prefix)-1;
    if (*p<'0' || *p>'9') return false;
    while (*p>='0' && *p<='9') ++p;
    return !strcasecmp(p,".xml");
}

// Both page archives and HWPX section filenames use natural numeric order.
static bool numbered(ebook_t *b, bool comic)
{
    b->kind=comic ? PICTURES : MARKUP;
    b->order=malloc(b->ar.count*sizeof(uint16_t));
    if (!b->order) return false;
    zip_file_t *f=b->ar.files;
    for (unsigned i=0;i<b->ar.count;i++)
    {
        const char *name=f[i].path;
        if (!f[i].size || *name=='.' || *name=='/' || strstr(name,"/.") ||
            strstr(name,"__MACOSX/") ||
            (comic ? music_view_kind(name)!=FILE_PICTURE : !hwpx_section(name))) continue;
        b->order[b->count++]=i;
    }
    if (!b->count) return false;
    uint16_t *tmp=malloc(b->count*sizeof(uint16_t));
    if (!tmp) return false;
    for (unsigned run=1;run<b->count;run*=2)
    {
        for (unsigned lo=0;lo<b->count;lo+=run*2)
        {
            unsigned mid=lo+run, end=mid+run;
            if (mid>b->count) mid=b->count;
            if (end>b->count) end=b->count;
            unsigned a=lo,d=mid;
            for (unsigned j=lo;j<end;j++)
            {
                if (!(j&255) && !pump()) {free(tmp);return false;}
                bool take=a<mid && (d==end || natural(f[b->order[a]].path,f[b->order[d]].path)<=0);
                tmp[j]=b->order[take?a++:d++];
            }
        }
        uint16_t *swap=b->order;
        b->order=tmp;
        tmp=swap;
    }
    free(tmp);
    return true;
}

static bool init(ebook_t *b, const char *path, bool comic)
{
    b->kind=MARKUP;
    bool fbz=extension(path,".fb2.zip") || extension(path,".fbz");
    bool doc=extension(path,".docx"), odt=extension(path,".odt");
    bool hwpx=extension(path,".hwpx");
    if (comic || fbz || doc || odt || hwpx || extension(path,".epub") || extension(path,".kepub"))
    {
        if (comic && (extension(path,".cbt") || extension(path,".tar")))
            return archive_tar(&b->ar,b->file) && numbered(b,true);
        if (!archive_open(&b->ar,b->file)) return false;
        if (comic || hwpx) return numbered(b,comic);
        if (!fbz && !doc && !odt) return epub(b);
        int i;
        if (fbz)
        {
            i=-1;
            for (unsigned k=0;k<b->ar.count;k++)
                if (extension(b->ar.files[k].path,".fb2")) {i=k;break;}
        }
        else i=archive_find(&b->ar,doc ? "word/document.xml" : "content.xml");
        if (i<0 || !(b->order=malloc(sizeof(*b->order)))) return false;
        b->order[0]=i;
        b->kind=fbz ? FB2 : doc ? DOCX : ODT;
    }
    else if (extension(path,".fodt")) b->kind=ODT;
    else if (extension(path,".fb2")) b->kind=FB2;
    else if (extension(path,".rtf")) b->kind=RTF;
    else if (extension(path,".mobi") || extension(path,".azw") || extension(path,".pdb") ||
             extension(path,".prc") || extension(path,".azw3") || extension(path,".kf8")) b->kind=PALM;
    else if (extension(path,".tcr")) b->kind=POCKET;
    b->count=1;
    return true;
}

ebook_t *ebook_open(view_stream_t *s, const char *path, bool comic)
{
    ebook_t *b=calloc(1,sizeof(*b));
    if (!b) return NULL;
    b->file=s;
    service=s->pump;
    if (init(b,path,comic) && !view_cancelled()) return b;
    ebook_close(b);
    return NULL;
}

void ebook_close(ebook_t *b)
{
    if (!b) return;
    archive_dispose(&b->ar);
    free(b->order);
    free(b->titles);
    free(b);
    service=NULL;
}

unsigned ebook_count(const ebook_t *b) { return b ? b->count : 0; }

const char *ebook_label(const ebook_t *b, unsigned chapter)
{
    if (!b || !b->order || chapter>=b->count) return "";
    if (b->titles && b->titles[64*chapter]) return b->titles+64*chapter;
    const char *path=b->ar.files[b->order[chapter]].path;
    const char *name=strrchr(path,'/');
    return name ? name+1 : path;
}

static bool page_image(ebook_t *b, unsigned id, picture_t *pic)
{
    size_t size;
    uint8_t *data=archive_read(&b->ar,id,4u<<20,&size);
    if (!data) return false;
    view_stream_t src={.fd=-1,.memory=data,.size=size,.pump=service};
    bool ok=picture_load(pic,&src,b->ar.files[id].path,false);
    free(data);
    return ok;
}

static bool decode_text(uint8_t **raw, size_t *size)
{
    int cap=music_document(*raw,*size,NULL,0,cp949_table,service);
    if (cap<0 || view_cancelled()) return false;
    if (!cap) return true;
    char *data=calloc(1,cap);
    if (!data) return false;
    int n=music_document(*raw,*size,data,cap,cp949_table,service);
    free(*raw);
    *raw=(uint8_t *)data;
    if (n<=0 || n>TEXT_MAX || view_cancelled()) return false;
    *size=n;
    return true;
}

static bool read_page(void *ctx, uint32_t at, uint8_t *out, size_t n)
{
    return view_read(ctx,at,out,n);
}

static int pocket(uint8_t **raw, size_t *size, view_stream_t *file)
{
    unsigned mode=0;
    size_t cap=TEXT_MAX+1;
    // A PDB has the decompressed size in the first PalmDOC record. The
    // shared 2 MiB cap also bounds TCR dictionary expansion.
    if (file)
    {
        // The optional cover and other resources need no text allocation.
        uint8_t bytes[4];
        if (!view_read(file,78,bytes,4)) return -1;
        uint32_t first=__builtin_bswap32(view_u32(bytes));
        if (first>=file->size || !view_read(file,first+4,bytes,4)) return -1;
        uint32_t size_hint=__builtin_bswap32(view_u32(bytes));
        if (!size_hint || size_hint>TEXT_MAX) return -1;
        if (size_hint<TEXT_MAX-64) cap=size_hint+65;
    }
    uint8_t *data=calloc(1,cap);
    void *work=calloc(1,file ? 131072 : 256*sizeof(uint32_t));
    size_t n=0;
    if (data && work)
        n=file ? music_palm_read(file,read_page,file->size,work,data,cap,&mode,pump) :
                 music_pocket_text(*raw,*size,data,cap,work,&mode,pump);
    free(work);
    free(*raw);
    *raw=data;
    if (!n || view_cancelled()) return -1;
    uint8_t *small=realloc(data,n+1);
    if (small) *raw=small;
    *size=n;
    return mode==1 ? PLAIN : mode==3 ? POCKET : MARKUP;
}

bool ebook_chapter(ebook_t *b, unsigned chapter, char **text, uint32_t *n, picture_t *image)
{
    if (!b || chapter>=b->count) return false;
    *text=NULL; *n=0;
    service=b->file->pump;
    int kind=b->kind;
    size_t size;
    uint8_t *raw;
    if (b->order)
    {
        b->base=b->order[chapter];
        if (kind==PICTURES || music_view_kind(b->ar.files[b->base].path)==FILE_PICTURE)
            return page_image(b,b->base,image);
        raw=archive_read(&b->ar,b->base,TEXT_MAX,&size);
        if (!raw) return false;
    }
    else if (kind==PALM)
    {
        raw=NULL;
        if ((kind=pocket(&raw,&size,b->file))<0) {free(raw);return false;}
    }
    else
    {
        size=b->file->size;
        if (!size || size>TEXT_MAX || !(raw=malloc(size+1))) return false;
        if (!view_read(b->file,0,raw,size)) {free(raw);return false;}
        raw[size]=0;
        if (kind==POCKET && (kind=pocket(&raw,&size,NULL))<0) {free(raw);return false;}
    }
    if (kind!=RTF && kind!=POCKET && !decode_text(&raw,&size)) {free(raw);return false;}
    if (kind==PLAIN)
    {
        unsigned out=0;
        for (size_t i=0;i<size;i++)
        {
            if (!(i&8191) && !pump()) {free(raw);return false;}
            unsigned c=raw[i];
            if (c=='\r') {if (i+1<size && raw[i+1]=='\n') i++; c='\n';}
            raw[out++]=c<32 && c!='\n' ? ' ' : c;
        }
        raw[out]=0;
        *text=(char *)raw;
        *n=out;
        return true;
    }
    size_t cap=kind==POCKET ? size*3+1 : size+32;
    if (cap>TEXT_MAX+1) cap=TEXT_MAX+1;
    uint8_t *data=calloc(1,cap);
    if (!data) {free(raw);return false;}
    int bytes=music_ebook_text(raw,size,data,cap,kind,cp949_table,pump);
    if (kind==POCKET && bytes>0)
    {
        free(raw);
        raw=data;
        data=calloc(1,cap);
        if (!data) {free(raw);return false;}
        bytes=music_ebook_text(raw,bytes,data,cap,MARKUP,cp949_table,pump);
    }
    if (bytes==0 && b->order && kind==MARKUP)
    {
        b->found=-1;
        bool ok=music_ebook_links(raw,size,3,b,book_link,pump) && b->found>=0;
        free(raw);
        free(data);
        return ok && page_image(b,b->found,image);
    }
    free(raw);
    if (bytes<=0 || view_cancelled()) {free(data);return false;}
    *n=bytes;
    uint8_t *trimmed=realloc(data,(size_t)bytes+1);
    *text=(char *)(trimmed ? trimmed : data);
    return true;
}
