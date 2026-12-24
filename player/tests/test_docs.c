// Documents through the real reader: opening, line layout and paging.
//   test_docs FILE...           compares with FILE.want (written by make_docs.py)
//   test_docs dump FILE...      prints every page
//   test_docs fuzz SEED N FILE  opens N damaged copies of a file
// A line of a .want file must occur in the pages, in this order. "! text"
// means that the file is refused with this message.
#include "../arm9/source/reader.c"
#include <assert.h>
#include <fcntl.h>
#include <unistd.h>

bool language_en;
extern uint32_t music_view_kind(const char *);
static unsigned pumps;
static void count_pump(void) { ++pumps; }

bool shelf_open(shelf_entry_t *item, const char *path, view_stream_t *file)
{
    (void)path; (void)file;
    memset(item,0,sizeof(*item));
    return true;
}
bool shelf_save(const shelf_entry_t *item) { (void)item; return true; }

static void show_line(const read_line_t *l, char *out, size_t cap)
{
    size_t n=0;
    out[0]=0;
    if (l->quote) n+=snprintf(out+n,cap-n,"> ");
    if (l->heading) n+=snprintf(out+n,cap-n,"# ");
    if (l->rule) n+=snprintf(out+n,cap-n,"----");
    if (l->code) n+=snprintf(out+n,cap-n,"` ");
    if (l->head) n+=snprintf(out+n,cap-n,"= ");
    if (l->indent>4) n+=snprintf(out+n,cap-n,"%*s",l->indent/6,"");
    if (!l->cells) snprintf(out+n,cap-n,"%s",l->text);
    for (unsigned i=0;i<l->cells;i++)
        n+=snprintf(out+n,cap-n,"%s%s",i ? " | " : "",l->text+l->at[i]);
}

static void valid_line(const read_line_t *l)
{
    int font=book.ui.zoom ? FONT_16 : FONT_12, width=page_width();
    assert(l->cells<=READ_CELLS && memchr(l->text,0,sizeof(l->text)));
    if (!l->cells)
    {
        assert(l->indent+utext_width_font(font,l->text)+(l->quote ? 12 : 0)<=width);
        for (const char *p=l->text;*p;p++) assert((unsigned char)*p>=32);
    }
    int right=0;
    for (unsigned i=0;i<l->cells;i++)
    {
        const char *s=l->text+l->at[i];
        if (!*s) continue;
        assert(l->x[i]>=right);
        right=l->x[i]+utext_width_font(font,s);
        assert(right<=width);
        for (const char *p=s;*p;p++) assert((unsigned char)*p>=32);
    }
}

// Goes through the whole file and calls back for every line of a page.
static unsigned walk(void (*call)(const char *))
{
    const reader_t *r=reader_state();
    unsigned pages=0;
    for (;;)
    {
        ++pages;
        uint32_t sheet=r->sheet, start=book.text && book.starts ? book.starts[r->page] : 0;
        if (book.text && !r->error)
        {
            unsigned rows=0;
            for (unsigned i=0;i<r->lines;i++)
            {
                char s[600];
                valid_line(&r->rows[i]);
                show_line(&r->rows[i],s,sizeof(s));
                rows+=s[0]!=0;
                if (call && *s) call(s);
            }
            (void)rows;
            assert(book.next>start || !book.size);
        }
        else if (call) call(r->error ? "(error)" : "(picture)");
        if (pages>20000) return pages;
        uint32_t next=book.text ? book.next : 0;
        reader_move(book.text ? READ_NEXT : READ_SHEET_NEXT);
        uint32_t now=book.text && book.starts ? book.starts[r->page] : 0;
        if (r->sheet==sheet)
        {
            if (r->error || !book.text || now==start) return pages;
            assert(now==next);      // nothing is left out between two pages
        }
    }
}

// Back to the start: every page must end where the one after it began.
static void walk_back(void)
{
    const reader_t *r=reader_state();
    for (unsigned n=0;n<20000;n++)
    {
        if (!book.text || !book.starts) return;
        uint32_t sheet=r->sheet, start=book.starts[r->page];
        reader_move(READ_PREV);
        if (!book.text || !book.starts || r->error) return;
        if (r->sheet!=sheet) {assert(book.next>=book.size);continue;}
        if (book.starts[r->page]==start) {assert(!start);return;}
        assert(book.starts[r->page]<start && book.next==start);
    }
}

static void print_line(const char *s) { puts(s); }

static char *want;
static unsigned lines_seen;
static void compare(const char *s)
{
    ++lines_seen;
    if (!want || !*want) return;
    char *end=strchr(want,'\n');
    size_t n=end ? (size_t)(end-want) : strlen(want);
    size_t len=strlen(s);
    while (len && s[len-1]==' ') --len;
    if (len==n && !memcmp(s,want,n)) want+=n+(end!=NULL);
}

static char *slurp(const char *path)
{
    FILE *f=fopen(path,"rb");
    if (!f) return NULL;
    fseek(f,0,SEEK_END);
    long n=ftell(f);
    rewind(f);
    char *s=malloc(n+1);
    s[fread(s,1,n,f)]=0;
    fclose(f);
    return s;
}

static bool check(const char *path)
{
    char name[512];
    snprintf(name,sizeof(name),"%s.want",path);
    char *text=slurp(name);
    want=text;
    int kind=music_view_kind(path);
    assert(kind);
    const char *err=reader_open(path,kind,count_pump);
    bool ok;
    if (want && want[0]=='!')
    {
        want+=2;
        want[strcspn(want,"\n")]=0;
        ok=err && strstr(err,want);
        if (!ok) printf("FAIL %s: \"%s\", expected \"%s\"\n",path,err ? err : "opened",want);
    }
    else if (err) {ok=false;printf("FAIL %s: %s\n",path,err);}
    else
    {
        lines_seen=0;
        unsigned pages=walk(compare);
        ok=!want || !*want;
        if (!ok) printf("FAIL %s: line missing: %.*s\n",path,(int)strcspn(want,"\n"),want);
        else printf("OK   %-28s %3u pages %4u lines\n",strrchr(path,'/') ? strrchr(path,'/')+1 : path,pages,lines_seen);
        walk_back();
        // The same with the large font, wide lines and both directions
        for (int mode=1;mode<4 && book.text;mode++)
        {
            book.ui.zoom=mode&1;
            book.ui.turn=mode>>1;
            book.ui.wide=mode==3;
            position_text(0);
            walk(NULL);
            walk_back();
        }
        if (book.ui.kind==FILE_MD) {reader_move(READ_STYLE);walk(NULL);walk_back();reader_move(READ_STYLE);}
        for (int i=0;i<=100;i+=7) jump_to(i);
        reader_move(READ_MENU);
        for (unsigned i=0;i<READER_ITEMS;i++) reader_label(i,name,sizeof(name));
        menu(READ_CONTENTS,0);
        for (unsigned i=0;i<book.ui.choices && i<200;i++) reader_label(i,name,sizeof(name));
    }
    reader_close();
    free(text);
    return ok;
}

static uint32_t seed;
static uint32_t dice(uint32_t n)
{
    seed=seed*1664525u+1013904223u;
    return n ? (seed>>8)%n : 0;
}

static void fuzz(unsigned rounds, const char *path)
{
    FILE *f=fopen(path,"rb");
    assert(f);
    fseek(f,0,SEEK_END);
    size_t size=ftell(f);
    rewind(f);
    uint8_t *data=malloc(size+1), *copy=malloc(size+1);
    assert(fread(data,1,size,f)==size && size);
    fclose(f);
    const char *dot=strrchr(path,'.');
    char name[64];
    snprintf(name,sizeof(name),"fuzz-%d%s",(int)getpid(),dot);
    unsigned opened=0;
    // A text must stay valid UTF-8 to get further than the first check.
    bool text=music_view_kind(name)<FILE_PAGES;
    for (unsigned i=0;i<rounds;i++)
    {
        size_t n=size;
        memcpy(copy,data,size);
        if (!dice(4)) n=dice(size)+1;
        while (text && n<size && (data[n]&0xc0)==0x80) n++;
        for (unsigned k=1+dice(12);k;k--)
        {
            // Rather at the ends, where most formats keep their tables
            size_t at=dice(3) ? dice(n) : dice(2) ? dice(n<512 ? n : 512) : n-1-dice(n<1024 ? n : 1024);
            unsigned len=1+dice(8);
            static const uint8_t odd[]={0,1,0x7f,0x80,0xff,'0','9','<','>','/','(',' ','\n'};
            static const char marks[]="\n\n\n|,;\"\"\t #>-*_`~[]()!<&=x19 ";
            for (unsigned j=0;j<len && at+j<n;j++)
            {
                if (!text) copy[at+j]=dice(3) ? odd[dice(sizeof(odd))] : dice(256);
                else if (copy[at+j]<128) copy[at+j]=marks[dice(sizeof(marks)-1)];
            }
        }
        f=fopen(name,"wb");
        fwrite(copy,1,n,f);
        fclose(f);
        if (reader_open(name,music_view_kind(name),count_pump)) continue;
        ++opened;
        for (unsigned k=0;k<12;k++)
        {
            for (unsigned j=0;j<book.ui.lines && book.text;j++) valid_line(&book.ui.rows[j]);
            static const int moves[]={READ_NEXT,READ_NEXT,READ_PREV,READ_ZOOM,READ_SHEET_NEXT,READ_DOWN,READ_STYLE,READ_SHEET_BACK};
            reader_move(moves[dice(8)]);
        }
        reader_close();
    }
    remove(name);
    free(data);
    free(copy);
    printf("fuzz %-28s %u of %u opened\n",strrchr(path,'/') ? strrchr(path,'/')+1 : path,opened,rounds);
}

int main(int argc, char **argv)
{
    bool ok=true;
    assert(utext_set_font(FONT_12,NULL) && utext_set_font(FONT_16,NULL));
    assert(utext_width_font(FONT_12,"가")==12);
    if (argc>4 && !strcmp(argv[1],"fuzz"))
    {
        seed=atoi(argv[2]);
        fuzz(atoi(argv[3]),argv[4]);
        return 0;
    }
    bool dump=argc>2 && !strcmp(argv[1],"dump");
    for (int i=1+dump;i<argc;i++)
    {
        if (!dump) {ok&=check(argv[i]);continue;}
        const char *err=reader_open(argv[i],music_view_kind(argv[i]),count_pump);
        printf("== %s: %s\n",argv[i],err ? err : "open");
        if (!err) walk(print_line);
        reader_close();
    }
    return !ok;
}
