#include "ebook.h"
#include "archive.h"
#include "browser.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define TEXT_MAX (2u<<20)
#define ENTRY_MAX 4096u
#define INDEX_SIZE (ENTRY_MAX*2)
#define SHEET_MAX (3u<<20)
#define STYLES 4096u
enum { PLAIN, MARKUP, FB2, DOCX, ODT, RTF, POCKET, PICTURES, PALM, HWP, SLIDES, SHEETS };
typedef bool (*link_fn)(void *, unsigned,const uint8_t *,size_t,const uint8_t *,size_t);
typedef bool (*pump_fn)(void);
extern bool music_ebook_links(const uint8_t *,size_t,unsigned,void *,link_fn,pump_fn);
extern int music_ebook_text(const uint8_t *,size_t,uint8_t *,size_t,unsigned,const uint16_t *,pump_fn);
extern size_t music_palm_read(void *,bool (*)(void *,uint32_t,uint8_t *,size_t),uint32_t,
                              uint8_t *,uint8_t *,size_t,unsigned *,pump_fn);
extern size_t music_pocket_text(const uint8_t *,size_t,uint8_t *,size_t,uint32_t *,unsigned *,pump_fn);
extern int music_text(const uint8_t *,size_t,char *,size_t,const codepage_t *,void (*)(void));
typedef bool (*read_fn)(void *,uint32_t,uint8_t *,size_t);
// What the sheets of a workbook have in common, as music_sheet_text() reads it
typedef struct {
    uint8_t *strings;
    size_t size;
    uint32_t *index;
    size_t count;
    uint8_t *styles;
    size_t kinds;
    bool from_1904;
} sheets_t;
extern bool music_office_links(const uint8_t *,size_t,unsigned,void *,link_fn,pump_fn);
extern int music_slide_text(const uint8_t *,size_t,uint8_t *,size_t,pump_fn);
extern size_t music_sheet_styles(const uint8_t *,size_t,uint8_t *,size_t,pump_fn);
extern size_t music_sheet_strings(const uint8_t *,size_t,uint32_t *,size_t,pump_fn);
extern int music_sheet_text(const uint8_t *,size_t,const sheets_t *,uint8_t *,size_t,bool *,pump_fn);
extern size_t music_zip_work(void);
extern bool music_zip_start(void *,read_fn,void *,uint32_t,uint32_t,uint8_t *,size_t,bool);
extern size_t music_hwp_work(void);
extern int music_hwp_open(void *,read_fn,uint32_t,void *,pump_fn);
extern int music_hwp_text(void *,read_fn,void *,uint32_t,uint8_t *,size_t,uint8_t *,size_t,uint32_t *,pump_fn);
extern const uint16_t cp949_table[];
extern const uint8_t sjis_row[128] __attribute__((weak));
extern const uint16_t sjis_table[47][188] __attribute__((weak));

const codepage_t *ebook_codepage(void)
{
    static codepage_t tables;
    tables.korean=cp949_table;
    tables.rows=sjis_row;
    tables.japanese=sjis_row ? sjis_table[0] : NULL;
    return &tables;
}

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
    void *hwp;
    sheets_t sheets;
    char url[512];
};

static ebook_state_t state;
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

// Parts of a document with a number: Contents/section0.xml
static bool part_name(const char *name, const char *prefix)
{
    size_t n=strlen(prefix);
    if (strncasecmp(name,prefix,n)) return false;
    const char *p=name+n;
    if (*p<'0' || *p>'9') return false;
    while (*p>='0' && *p<='9') ++p;
    return !strcasecmp(p,".xml");
}

// Page archives and the parts of a document use natural numeric order.
static bool numbered(ebook_t *b, const char *prefix)
{
    bool comic=!prefix;
    if (comic) b->kind=PICTURES;
    b->order=malloc(b->ar.count*sizeof(uint16_t));
    if (!b->order) return false;
    zip_file_t *f=b->ar.files;
    for (unsigned i=0;i<b->ar.count;i++)
    {
        const char *name=f[i].path;
        if (!f[i].size || *name=='.' || *name=='/' || strstr(name,"/.") ||
            strstr(name,"__MACOSX/") ||
            (comic ? music_view_kind(name)!=FILE_PICTURE : !part_name(name,prefix))) continue;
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

static bool read_page(void *ctx, uint32_t at, uint8_t *out, size_t n)
{
    return view_read(ctx,at,out,n);
}

static bool wait_page(void *ctx, uint32_t at, uint8_t *out, size_t n)
{
    return pump() && (!n || view_read(ctx,at,out,n));
}

// Like archive_read(), but of a longer part only the start
static uint8_t *part_read(ebook_t *b, unsigned id, uint32_t cap, size_t *size, bool *whole)
{
    const zip_file_t *f=&b->ar.files[id];
    *whole=f->size<=cap;
    if (*whole) return archive_read(&b->ar,id,cap,size);
    uint8_t h[30];
    if (!f->packed || (f->method && f->method!=8) || (f->flags&0x2041) || !view_read(b->file,f->offset,h,30) ||
        view_u32(h)!=0x04034b50 || view_u16(h+8)!=f->method) return NULL;
    uint32_t start=f->offset+30+view_u16(h+26)+view_u16(h+28);
    if (start>b->ar.limit || f->packed>b->ar.limit-start) return NULL;
    uint8_t *data=calloc(1,cap+1);
    void *work=data ? calloc(1,music_zip_work()) : NULL;
    bool ok=work && music_zip_start(b->file,wait_page,work,start,f->packed,data,cap,f->method==8);
    free(work);
    if (!ok) {free(data);return NULL;}
    *size=cap;
    return data;
}

static bool office_link(void *ctx, unsigned pass, const uint8_t *key, size_t n, const uint8_t *text, size_t len)
{
    ebook_t *b=ctx;
    unsigned slot=0;
    for (size_t i=0;i<n;i++) slot=(slot*31+key[i])&(INDEX_SIZE-1);
    while (b->manifest[slot].key)
    {
        const manifest_t *m=&b->manifest[slot];
        if (n==m->len && !memcmp(key,m->key,n))
        {
            if (pass==1 || m->index<0 || b->count==ENTRY_MAX) return true;
            if (b->titles && len<64) memcpy(b->titles+64*b->count,text,len);
            b->order[b->count++]=m->index;
            return true;
        }
        slot=(slot+1)&(INDEX_SIZE-1);
    }
    if (pass==2) return true;
    if (++b->items>ENTRY_MAX) return false;
    int base=b->base;
    if (len && *text=='/') {b->base=-1;text++;len--;}
    b->manifest[slot]=(manifest_t){key,n,resolve(b,text,len)};
    b->base=base;
    return true;
}

// The slides or sheets in the order of the main part, or else by number
static bool office(ebook_t *b, unsigned kind, const char *part, const char *relations, const char *prefix)
{
    b->kind=kind;
    size_t n, k;
    int main=archive_find(&b->ar,part), list=archive_find(&b->ar,relations);
    b->base=main;
    uint8_t *rels=list<0 ? NULL : archive_read(&b->ar,list,1024*1024,&k);
    uint8_t *xml=!rels || main<0 ? NULL : archive_read(&b->ar,main,1024*1024,&n);
    b->order=xml ? calloc(ENTRY_MAX,sizeof(*b->order)) : NULL;
    b->manifest=b->order ? calloc(INDEX_SIZE,sizeof(manifest_t)) : NULL;
    if (b->manifest && music_office_links(rels,k,1,b,office_link,pump) &&
        music_office_links(xml,n,2,b,office_link,pump) && b->count && kind==SHEETS)
    {
        // Once more for the names of the sheets
        b->titles=calloc(b->count,64);
        b->count=0;
        music_office_links(xml,n,2,b,office_link,pump);
        for (size_t i=0;i+12<n && !b->sheets.from_1904;i++)
            b->sheets.from_1904=!memcmp(xml+i,"date1904=\"",10) && (xml[i+10]=='1' || xml[i+10]=='t');
    }
    free(b->manifest);
    b->manifest=NULL;
    free(rels);
    free(xml);
    if (b->count) return true;
    free(b->order);
    b->order=NULL;
    return numbered(b,prefix);
}

// Strings and number formats. Without them the sheets are still readable.
static bool workbook(ebook_t *b)
{
    sheets_t *s=&b->sheets;
    size_t n;
    bool whole;
    int id=archive_find(&b->ar,"xl/styles.xml");
    uint8_t *xml=id<0 ? NULL : archive_read(&b->ar,id,1024*1024,&n);
    if (xml && (s->styles=malloc(STYLES))) s->kinds=music_sheet_styles(xml,n,s->styles,STYLES,pump);
    free(xml);
    id=archive_find(&b->ar,"xl/sharedStrings.xml");
    if (id>=0 && (s->strings=part_read(b,id,TEXT_MAX,&s->size,&whole)))
    {
        n=music_sheet_strings(s->strings,s->size,NULL,0,pump);
        if (n && (s->index=malloc(n*sizeof(*s->index))))
            s->count=music_sheet_strings(s->strings,s->size,s->index,n,pump);
    }
    return true;
}

static bool hwp(ebook_t *b)
{
    b->kind=HWP;
    if (!(b->hwp=calloc(1,music_hwp_work()))) return false;
    int n=music_hwp_open(b->file,read_page,b->file->size,b->hwp,pump);
    if (n<=0)
    {
        state=n==-1 ? EBOOK_PASSWORD : n==-2 ? EBOOK_LOCKED : n==-3 ? EBOOK_OLD : EBOOK_FINE;
        return false;
    }
    b->count=n;
    return true;
}

static bool init(ebook_t *b, const char *path, bool comic)
{
    b->kind=MARKUP;
    bool fbz=extension(path,".fb2.zip") || extension(path,".fbz");
    bool doc=extension(path,".docx"), odt=extension(path,".odt");
    bool hwpx=extension(path,".hwpx");
    if (extension(path,".hwp") || extension(path,".hwt")) return hwp(b);
    bool slides=extension(path,".pptx") || extension(path,".pptm") || extension(path,".ppsx");
    bool sheets=extension(path,".xlsx") || extension(path,".xlsm");
    if (comic || fbz || doc || odt || hwpx || slides || sheets || extension(path,".epub") || extension(path,".kepub"))
    {
        if (comic && (extension(path,".cbt") || extension(path,".tar")))
            return archive_tar(&b->ar,b->file) && numbered(b,NULL);
        if (!archive_open(&b->ar,b->file))
        {
            // Office programs put a document with a password in another container.
            uint8_t h[4];
            if ((doc || slides || sheets) && view_read(b->file,0,h,4) && view_u32(h)==0xe011cfd0) state=EBOOK_PASSWORD;
            return false;
        }
        if (comic || hwpx) return numbered(b,comic ? NULL : "Contents/section");
        if (slides) return office(b,SLIDES,"ppt/presentation.xml","ppt/_rels/presentation.xml.rels","ppt/slides/slide");
        if (sheets) return office(b,SHEETS,"xl/workbook.xml","xl/_rels/workbook.xml.rels","xl/worksheets/sheet") && workbook(b);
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
    state=EBOOK_FINE;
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
    free(b->hwp);
    free(b->sheets.strings);
    free(b->sheets.index);
    free(b->sheets.styles);
    free(b);
    service=NULL;
}

ebook_state_t ebook_state(void) { return state; }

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
    int cap=music_text(*raw,*size,NULL,0,ebook_codepage(),service);
    if (cap<0 || view_cancelled()) return false;
    if (!cap) return true;
    char *data=calloc(1,cap);
    if (!data) return false;
    int n=music_text(*raw,*size,data,cap,ebook_codepage(),service);
    free(*raw);
    *raw=(uint8_t *)data;
    if (n<=0 || n>TEXT_MAX || view_cancelled()) return false;
    *size=n;
    return true;
}

// A slide or a sheet. The text needs less room than its part of the file
// except for dates and repeated strings.
static bool office_page(ebook_t *b, unsigned id, const char *name, char **text, uint32_t *n)
{
    size_t size, cap=TEXT_MAX, start=*name ? strlen(name)+3 : 0;
    bool whole=true, all=true;
    uint8_t *raw=b->kind==SLIDES ? archive_read(&b->ar,id,TEXT_MAX,&size) : part_read(b,id,SHEET_MAX,&size,&whole);
    if (!raw) return false;
    if (b->kind==SLIDES) cap=size+64;
    uint8_t *data=NULL;
    while (!(data=malloc(cap)) && cap>TEXT_MAX/16) cap/=2;
    int len=!data ? -1 : b->kind==SLIDES ? music_slide_text(raw,size,data,cap,pump) :
                                           music_sheet_text(raw,size,&b->sheets,data+start,cap-start,&all,pump);
    free(raw);
    if (len<0 || view_cancelled()) {free(data);return false;}
    state=!whole || !all ? EBOOK_CUT : len ? EBOOK_FINE : EBOOK_EMPTY;
    if (start)
    {
        memcpy(data,"# ",2);
        memcpy(data+2,name,start-3);
        data[start-1]='\n';
        len+=start;
    }
    data[len]=0;
    uint8_t *small=realloc(data,len+1);
    *text=(char *)(small ? small : data);
    *n=len;
    return true;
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

// Two buffers of the same size: the useful records and the text of a section
static bool hwp_section(ebook_t *b, unsigned section, char **text, uint32_t *n)
{
    size_t cap=TEXT_MAX;
    uint8_t *records=NULL, *data=NULL;
    for (;cap>=TEXT_MAX/16;cap/=2)
    {
        records=malloc(cap);
        data=records ? malloc(cap+1) : NULL;
        if (data) break;
        free(records);
        records=NULL;
    }
    if (!data) return false;
    uint32_t damage;
    int size=music_hwp_text(b->file,read_page,b->hwp,section,records,cap,data,cap+1,&damage,pump);
    free(records);
    if (size<0 || view_cancelled()) {free(data);return false;}
    state=damage==1 ? EBOOK_PREVIEW : damage==2 ? EBOOK_CUT : size ? EBOOK_FINE : EBOOK_EMPTY;
    uint8_t *small=realloc(data,size+1);
    *text=(char *)(small ? small : data);
    *n=size;
    return true;
}

bool ebook_chapter(ebook_t *b, unsigned chapter, char **text, uint32_t *n, picture_t *image)
{
    if (!b || chapter>=b->count) return false;
    state=EBOOK_FINE;
    *text=NULL; *n=0;
    service=b->file->pump;
    int kind=b->kind;
    if (kind==HWP) return hwp_section(b,chapter,text,n);
    size_t size;
    uint8_t *raw;
    if (b->order)
    {
        b->base=b->order[chapter];
        if (kind==PICTURES || music_view_kind(b->ar.files[b->base].path)==FILE_PICTURE)
            return page_image(b,b->base,image);
        if (kind==SLIDES || kind==SHEETS) return office_page(b,b->base,b->titles ? b->titles+64*chapter : "",text,n);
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
