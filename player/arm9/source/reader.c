// Pages are computed only as the user advances. Offsets refer to the
// normalized, private copy; the original document is always opened read-only.
#include "reader.h"
#include "ebook.h"
#include "shelf.h"
#include <stdio.h>
#include "browser.h"
#include "preferences.h"
#include "utext.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_TEXT (2u*1024*1024)
extern int music_layout(const uint8_t *, size_t, uint8_t *, size_t, unsigned, bool (*)(void));
extern int music_text(const uint8_t *, size_t, char *, size_t, const codepage_t *, void (*)(void));

// A PDF is read all over the place: keep some more parts of the file than
// the one of the stream.
enum { PDF_WINDOWS=3, PDF_WINDOW=32768 };
typedef struct {
    uint8_t *cache;
    uint32_t base, fill, used;
} pdf_window_t;

// Codes at the start of a line, written by rust/queue/src/table.rs. Control
// bytes of a file itself never get into the text.
enum {
    LINE_TABLE=2, LINE_ROW, LINE_RULE, LINE_CODE, LINE_ITEM, CELL=0x1f,
    SHAPE=1+READ_CELLS*3, CELL_LINES=8, TABLES=8192, NO_TABLE=~0u
};

// Columns of the table shown last, for one font and direction
typedef struct {
    uint32_t table;
    unsigned font, width;
    bool records;           // too wide for columns: one line for each cell
    uint8_t cols, x[READ_CELLS], w[READ_CELLS], side[READ_CELLS];
} grid_t;

static struct {
    reader_t ui;
    view_stream_t file;
    view_image_t tiles[6];
    uint32_t cached[6];
    void *pdf;
    pdf_window_t windows[PDF_WINDOWS];
    bool markup;
    char *text, *other;     // Markdown keeps its source text next to it
    uint32_t other_size, *tables, table_count, table_end;
    struct { uint32_t start, pos; bool valid; } line;
    grid_t grid;
    uint32_t size, *starts, known, next, elapsed, timer, checkpoint;
    ebook_t *ebook;
    shelf_entry_t record, saved;
    bool history;
    uint32_t *toc, headings;
    char *titles;
    void (*pump)(void);
} book = {.file.fd = -1};

const reader_t *reader_state(void) { return &book.ui; }

static void remember(bool save);

void reader_close(void)
{
    if (book.history) remember(true);
    ebook_close(book.ebook);
    free(book.toc);
    free(book.titles);
    view_close(&book.file);
    picture_dispose(&book.ui.gallery.pic);
    free(book.pdf);
    for (int i=0;i<PDF_WINDOWS;i++) free(book.windows[i].cache);
    free(book.text);
    free(book.other);
    free(book.tables);
    free(book.starts);
    view_dispose(&book.ui.image);
    for (int i=0; i<6; i++) view_dispose(&book.tiles[i]);
    memset(&book, 0, sizeof(book));
    book.file.fd = -1;
}

// A sliding window of page starts is enough for normal reading. A jump,
// a font change or a resume uses a UTF-8 byte anchor, not a replay from page 1.
enum { WINDOW=256, OUTLINE=512 };
static bool init_text(void)
{
    if (!book.starts) book.starts=malloc(WINDOW*sizeof(uint32_t));
    if (!book.starts) return false;
    book.starts[0]=0;
    book.known=1;
    book.ui.page=book.ui.total=0;
    book.ui.anchored=false;
    book.line.valid=false;
    book.grid.table=NO_TABLE;
    free(book.tables);
    book.tables=NULL;
    book.table_count=0;
    // Where the tables start: a row finds its heading there.
    const char *p=book.text;
    while (book.markup && (p=memchr(p,LINE_TABLE,book.text+book.size-p)))
    {
        if (!(book.table_count&(book.table_count-1)))
        {
            unsigned n=book.table_count ? book.table_count*2 : 1;
            uint32_t *more=n<=TABLES ? realloc(book.tables,n*sizeof(*more)) : NULL;
            if (!more) break;
            book.tables=more;
            if (book.pump) book.pump();
        }
        book.tables[book.table_count++]=(uint32_t)(p++-book.text);
    }
    book.table_end=p ? (uint32_t)(p-book.text) : book.size;
    return true;
}

static void layout(void)
{
    reader_t *r=&book.ui;
    r->step=(r->zoom ? 20 : 15)+(r->wide ? 3 : 0);
    if (r->turn)
    {
        r->split=230/r->step;
        r->lines=r->split*2;
    }
    else
    {
        r->split=170/r->step;
        r->lines=r->split+150/r->step;
    }
}

static bool pump(void)
{
    if (book.pump) book.pump();
    return !view_cancelled();
}

// Markdown and separated values become laid out text.
static void lay_text(unsigned kind)
{
    const uint8_t *raw=(const uint8_t *)book.text;
    int cap=music_layout(raw,book.size,NULL,0,kind,pump);
    uint8_t *out=cap>0 ? malloc(cap) : NULL;
    int len=out ? music_layout(raw,book.size,out,cap,kind,pump) : -1;
    for (char *p=book.text;(p=memchr(p,'\t',book.text+book.size-p));) *p=' ';
    if (len<=0) {free(out);return;}
    if (kind) free(book.text);
    else
    {
        book.other=book.text;
        book.other_size=book.size;
    }
    book.text=(char *)out;
    book.size=len;
    book.markup=true;
}

static bool load_text(int kind)
{
    uint32_t n = book.file.size;
    book.text = malloc(n + 1);
    if (!book.text || !view_read(&book.file, 0, book.text, n)) return false;
    view_close(&book.file);
    const uint8_t *raw = (const uint8_t *)book.text;
    int needed = music_text(raw, n, NULL, 0, ebook_codepage(), book.pump);
    if (needed < 0) return false;
    if (needed)
    {
        char *out = malloc(needed);
        if (!out) return false;
        int len = music_text(raw, n, out, needed, ebook_codepage(), book.pump);
        free(book.text);
        book.text = out;
        if (len < 0) return false;
        n = len;
    }
    char *p = book.text;
    uint32_t start = n >= 3 && !memcmp(p, "\xef\xbb\xbf", 3) ? 3 : 0;
    uint32_t j = 0;
    for (uint32_t i = start; i < n; ++i)
    {
        if (!(i & 8191) && book.pump) book.pump();
        char c = p[i];
        if (c == '\r')
        {
            if (i + 1 < n && p[i+1] == '\n') ++i;
            c = '\n';
        }
        p[j++] = (unsigned char)c < 32 && c != '\n' && (c != '\t' || kind < 0) ? ' ' : c;
    }
    book.size = j;
    p[j] = 0;
    if (kind >= 0) lay_text(kind);
    return init_text();
}

// Start of the text line at pos. Lines are asked for in order, so the last
// answer usually saves the way back.
static uint32_t line_start(uint32_t pos)
{
    const char *s=book.text;
    uint32_t p=pos, low=pos>65536 ? pos-65536 : 0;
    while (p>low && s[p-1]!='\n')
    {
        if (book.line.valid && p==book.line.pos) {p=book.line.start;break;}
        --p;
    }
    book.line.start=p;
    book.line.pos=pos;
    book.line.valid=true;
    return p;
}

static unsigned page_width(void) { return book.ui.turn ? 178 : 242; }
static int page_font(void) { return book.ui.zoom ? FONT_16 : FONT_12; }

// Bytes of s, at most n, for one line of the width. Break after a space if
// there is one in the second half. A long URL or CJK run can wrap even
// without whitespace. dst gets the text.
static unsigned fit_text(char *dst, size_t cap, const char *s, size_t n, unsigned width)
{
    if (n>cap-1)
    {
        n=cap-1;
        while (n && (s[n]&0xc0)==0x80) --n;
    }
    memcpy(dst,s,n);
    dst[n]=0;
    unsigned fit=utext_fit(page_font(),dst,width);
    if (fit<n && s[fit]!=' ')
    {
        unsigned split=fit;
        while (split && s[split-1]!=' ') --split;
        if (split>fit/2) fit=split;
    }
    dst[fit]=0;
    return fit;
}

// Marks at the start of a text line. Returns their length.
static unsigned line_marks(const char *s, read_line_t *line, unsigned *hang)
{
    unsigned n=0, hashes=0;
    if (s[0]=='>' && s[1]==' ' && s[2]) {line->quote=true;n=2;}
    while (hashes<6 && s[n+hashes]=='#') hashes++;
    if (hashes && s[n+hashes]==' ' && s[n+hashes+1])
    {
        line->heading=true;
        return n+hashes+1;
    }
    if (s[n]==LINE_RULE) {line->rule=true;return n+1;}
    if (s[n]==LINE_CODE) {line->code=true;line->indent=4;*hang=10;return n+1;}
    if (s[n]==LINE_ITEM && s[n+1])
    {
        char mark[16]="• ";
        unsigned level=s[n+1]-'0', i=0;
        n+=2;
        if (level<10)
        {
            // The text of further lines stands below that of the first.
            while (i<sizeof(mark)-1 && s[n+i] && s[n+i]!=' ' && s[n+i]!='\n') {mark[i]=s[n+i];i++;}
            if (i<sizeof(mark)-1 && s[n+i]==' ') mark[i++]=' ';
            mark[i]=0;
        }
        else level-='a'-'0';
        *hang=utext_width_font(page_font(),mark);
        line->indent=(level<6 ? level : 0)*12;
        if (s[n-1]>='a') line->indent+=*hang;
    }
    return n;
}

static uint32_t line_at(uint32_t off, uint32_t limit, read_line_t *line)
{
    const char *s=book.text+off;
    memset(line,0,sizeof(*line));
    if (book.markup && !book.ui.plain)
    {
        uint32_t start=line_start(off);
        unsigned hang=0, n=line_marks(book.text+start,line,&hang);
        if (off-start<=n) s=book.text+start+n;
        else if (line->indent+hang<100) line->indent+=hang;
    }
    size_t n=0, at=(size_t)(s-book.text), max=limit>at ? limit-at : 0;
    while (n<sizeof(line->text)-1 && n<max && s[n] && s[n]!='\n') n++;
    unsigned fit=fit_text(line->text,sizeof(line->text),s,n,
                          page_width()-(line->quote ? 12 : 0)-line->indent);
    s+=fit;
    if (fit<max && (*s=='\n' || (*s==' ' && fit))) ++s;
    uint32_t next=(uint32_t)(s-book.text);
    // Valid text is normalized before this point. Never spin if a font
    // rejects a single glyph or a file contains a zero byte.
    if (next<=off && off<limit)
    {
        next=off+1;
        while (next<limit && (book.text[next]&0xc0)==0x80) next++;
    }
    return next;
}

static uint32_t table_of(uint32_t row)
{
    unsigned lo=0, hi=book.table_count;
    if (row>=book.table_end && book.table_end<book.size) return NO_TABLE;
    while (lo<hi)
    {
        unsigned mid=(lo+hi)/2;
        if (book.tables[mid]<=row) lo=mid+1;
        else hi=mid;
    }
    return lo ? book.tables[lo-1] : NO_TABLE;
}

static unsigned shape_width(uint8_t c)
{
    unsigned n=c-32;
    return n<64 ? n : 64+(n-64)*8;
}

static uint32_t cell_end(uint32_t p, uint32_t end)
{
    while (p<end && book.text[p]!=CELL) p++;
    return p;
}

static uint32_t row_end(uint32_t p)
{
    const char *e=memchr(book.text+p,'\n',book.size-p);
    return e ? (uint32_t)(e-book.text) : book.size;
}

// Width in pixels of a cell and of its longest word. Han characters and
// kana are words of their own.
static void cell_width(uint32_t p, uint32_t end, unsigned font, unsigned *wide, unsigned *word)
{
    unsigned sum=0;
    while (p<end)
    {
        char s[72];
        unsigned n=0;
        uint8_t c=book.text[p];
        if (c==' ') n=1;
        else if (c>=0xe3 && c<=0xe9) n=3;
        else while (p+n<end && n<60 && (c=book.text[p+n])!=' ' && !(c>=0xe3 && c<=0xe9 && n)) n++;
        while (p+n<end && (book.text[p+n]&0xc0)==0x80) n++;
        if (n>end-p) n=end-p;
        memcpy(s,book.text+p,n);
        s[n]=0;
        unsigned w=utext_width_font(font,s);
        if (*s!=' ' && w>*word) *word=w;
        sum+=w;
        p+=n;
    }
    if (sum>*wide) *wide=sum;
}

// The start of a table is measured. For the rest its shape has a guess.
static bool measure(uint32_t table, unsigned cols, unsigned font, unsigned *wide, unsigned *word)
{
    uint32_t p=table+1+SHAPE;
    for (;;)
    {
        uint32_t end=row_end(p);
        for (unsigned i=0;i<cols && p<end;i++)
        {
            uint32_t stop=cell_end(p,end);
            cell_width(p,stop,font,&wide[i],&word[i]);
            p=stop+1;
        }
        if (end+1>=book.size || book.text[end+1]!=LINE_ROW) return true;
        if (end-table>8192) return false;
        p=end+2;
    }
}

// Share the width out: each column gets its longest word, then what is left
// goes to the columns that would need the most lines.
static const grid_t *table_grid(uint32_t table)
{
    grid_t *g=&book.grid;
    unsigned font=page_font(), width=page_width();
    if (g->table==table && g->font==font && g->width==width) return g;
    *g=(grid_t){.table=table,.font=font,.width=width,.records=true};
    if (table==NO_TABLE || table+1+SHAPE>=book.size) return g;
    const uint8_t *shape=(const uint8_t *)book.text+table+1;
    unsigned cols=shape[0]-32u, unit=font==FONT_16 ? 9 : 6;
    unsigned want[READ_CELLS]={0}, words[READ_CELLS]={0}, sum=0, all=0, gaps=0;
    if (!cols || cols>READ_CELLS) return g;
    g->cols=cols;
    bool known=measure(table,cols,font,want,words);
    for (unsigned i=0;i<cols;i++)
    {
        const uint8_t *c=shape+1+i*3;
        unsigned word=words[i];
        if (c[0]>=32+95) return g;
        if (!known)
        {
            unsigned guess=shape_width(c[0])*unit;
            if (guess>want[i]) want[i]=guess;
            guess=shape_width(c[1])*unit;
            if (guess>word) word=guess;
            if (word && word<2*unit) word=2*unit;
        }
        if (word>14*unit) word=14*unit;
        if (word>200) return g;
        g->w[i]=word<want[i] ? word : want[i];
        g->side[i]=c[2];
        sum+=g->w[i];
        all+=want[i];
        gaps+=want[i]!=0;
    }
    gaps=gaps ? gaps-1 : 0;
    if (sum+gaps*8>width) return g;
    unsigned gap=8, left=width-gaps*8-sum;
    while (left)
    {
        int most=-1;
        for (unsigned i=0;i<cols;i++)
            if (g->w[i]<want[i] && (most<0 || want[i]*g->w[most]>want[most]*g->w[i])) most=i;
        if (most<0) break;
        g->w[most]++;
        left--;
    }
    if (gaps && all+gaps*8<=width)
    {
        gap+=(width-all-gaps*8)/gaps;
        if (gap>16) gap=16;
    }
    unsigned x=0;
    for (unsigned i=0;i<cols;i++)
    {
        // Leave room for the ends of the lines: words do not fill them.
        if (want[i]>g->w[i]*5u-g->w[i]/2) return g;
        g->x[i]=x;
        if (want[i]) x+=g->w[i]+gap;
    }
    g->records=false;
    return g;
}

// A row in columns. All of its lines or, without room for them, nothing.
static unsigned row_lines(uint32_t p, uint32_t end, const grid_t *g, bool head, read_line_t *rows, unsigned room)
{
    uint32_t at[READ_CELLS], stop[READ_CELLS];
    unsigned cols=0, used=0;
    for (;cols<g->cols && p<=end;cols++)
    {
        at[cols]=p;
        p=stop[cols]=cell_end(p,end);
        ++p;
    }
    for (bool more=true;more && used<CELL_LINES;used++)
    {
        more=false;
        if (used==room) {memset(rows,0,room*sizeof(*rows));return 0;}
        read_line_t *line=&rows[used];
        memset(line,0,sizeof(*line));
        line->cells=cols;
        line->head=head;
        unsigned n=0;
        for (unsigned i=0;i<cols;i++)
        {
            char *dst=line->text+n;
            size_t cap=sizeof(line->text)-n-(cols-1-i);
            unsigned fit=fit_text(dst,cap,book.text+at[i],stop[i]-at[i],g->w[i]);
            if (!fit && at[i]<stop[i] && cap>4)
            {
                // Not even one character fits: go on with the next one.
                do fit++; while (at[i]+fit<stop[i] && (book.text[at[i]+fit]&0xc0)==0x80);
                at[i]+=fit;
                fit=0;
            }
            at[i]+=fit;
            if (at[i]<stop[i] && used==CELL_LINES-1 && fit>3)
            {
                unsigned dots=utext_width_font(page_font(),"…");
                unsigned k=g->w[i]>dots ? utext_fit(page_font(),dst,g->w[i]-dots) : 0;
                if (k>fit-3) k=fit-3;
                while (k && (dst[k]&0xc0)==0x80) --k;
                memcpy(dst+k,"…",4);
            }
            if (at[i]<stop[i] && book.text[at[i]]==' ') ++at[i];
            more|=at[i]<stop[i];
            unsigned w=utext_width_font(page_font(),dst), x=g->x[i];
            if (w<g->w[i])
                x+=g->side[i]=='r' ? g->w[i]-w : g->side[i]=='c' ? (g->w[i]-w)/2 : 0;
            line->x[i]=x;
            line->at[i]=n;
            n+=strlen(dst)+1;
        }
    }
    return used;
}

// One line of a record: "name: value", the name from the table heading.
static uint32_t record_line(uint32_t start, uint32_t pos, uint32_t end, uint32_t table, read_line_t *line)
{
    uint32_t p=start+1, stop=cell_end(p,end);
    unsigned column=0;
    while (stop<end && (stop<pos || stop==p)) {p=stop+1;stop=cell_end(p,end);column++;}
    memset(line,0,sizeof(*line));
    if (p==stop) return end+1;
    unsigned n=0, width=page_width();
    if (pos>p) {line->indent=10;p=pos;}
    else
    {
        line->head=pos<=start+1;
        uint32_t h=table!=NO_TABLE ? table+1+SHAPE : 0, last=h ? row_end(h) : 0, e=cell_end(h,last);
        if (last>h)
        {
            for (unsigned i=0;i<column && h<last;i++) {h=e<last ? e+1 : last;e=cell_end(h,last);}
            n=fit_text(line->text,100,book.text+h,e-h,width/2);
            while (n && line->text[n-1]==' ') n--;
        }
        else if (column<26*27)
        {
            if (column>=26) line->text[n++]='A'+column/26-1;
            line->text[n++]='A'+column%26;
        }
        if (n) {memcpy(line->text+n,": ",3);n+=2;}
    }
    unsigned used=n ? utext_width_font(page_font(),line->text) : 0;
    unsigned fit=fit_text(line->text+n,sizeof(line->text)-n,book.text+p,stop-p,
                          width-line->indent-(used<width/2+20 ? used : width/2));
    if (!fit) do fit++; while (p+fit<stop && (book.text[p+fit]&0xc0)==0x80);
    p+=fit;
    if (p<stop && book.text[p]==' ') p++;
    if (p<stop) return p;
    // The next cell that has a text
    while (stop<end) {p=stop+1;stop=cell_end(p,end);if (stop>p) return p;}
    return end+1;
}

// Lays out what stands at pos: a line, or all of a table row. Returns where
// the next one starts, or pos if there is no room.
static uint32_t block_at(uint32_t pos, uint32_t limit, read_line_t *rows, unsigned room, unsigned *used)
{
    *used=0;
    if (book.markup && !book.ui.plain && book.table_count)
    {
        uint32_t start=line_start(pos);
        char code=book.text[start];
        if (code==LINE_TABLE || code==LINE_ROW)
        {
            uint32_t table=table_of(start), end=row_end(start), next=end<book.size ? end+1 : end;
            const grid_t *g=table_grid(table);
            uint32_t first=start+1+(code==LINE_TABLE ? SHAPE : 0);
            if (code==LINE_TABLE && (g->records || first>=end)) return next;
            if (!room) return pos;
            if (g->records)
            {
                uint32_t p=record_line(start,pos,end,table,rows);
                *used=rows->text[0]!=0;
                return p<next ? p : next;
            }
            *used=row_lines(first,end,g,code==LINE_TABLE,rows,room);
            return *used ? next : pos;
        }
    }
    if (!room) return pos;
    *used=1;
    return line_at(pos,limit,rows);
}

// Fills one page. A table that goes on repeats its heading.
static uint32_t page_at(uint32_t pos, uint32_t limit, read_line_t *rows)
{
    unsigned i=0, used, lines=book.ui.lines;
    memset(rows,0,READER_MAX_ROWS*sizeof(*rows));
    if (book.table_count && pos<limit && book.text[pos]==LINE_ROW && !book.ui.plain)
    {
        uint32_t table=table_of(pos);
        const grid_t *g=table_grid(table);
        if (!g->records)
        {
            uint32_t first=table+1+SHAPE, end=row_end(first);
            if (end>first) i=row_lines(first,end,g,true,rows,3);
        }
    }
    while (pos<limit)
    {
        uint32_t next=block_at(pos,limit,rows+i,lines-i,&used);
        if (next==pos) break;
        i+=used;
        pos=next;
    }
    return pos;
}

// A page starts at a whole table row and before the marks of a line.
static uint32_t snap(uint32_t pos)
{
    while (pos && (book.text[pos]&0xc0)==0x80) --pos;
    if (!book.markup || book.ui.plain) return pos;
    uint32_t start=line_start(pos);
    char code=book.text[start];
    if (code==LINE_TABLE || (code==LINE_ROW && !table_grid(table_of(start))->records)) return start;
    read_line_t line={0};
    unsigned hang;
    return pos-start<=(code==LINE_ROW ? 1 : line_marks(book.text+start,&line,&hang)) ? start : pos;
}

static void render_text(void)
{
    reader_t *r=&book.ui;
    layout();
    uint32_t pos=book.starts[r->page];
    uint32_t end=r->page+1<book.known ? book.starts[r->page+1] : book.size;
    pos=page_at(pos,end,r->rows);
    book.next=pos;
    if (pos>=book.size) r->total=r->page+1;
    else if (r->page+1==book.known)
    {
        if (book.known==WINDOW)
        {
            memmove(book.starts,book.starts+WINDOW/2,WINDOW/2*sizeof(*book.starts));
            book.known-=WINDOW/2;
            r->page-=WINDOW/2;
            r->anchored=true;
        }
        book.starts[book.known++]=pos;
    }
    r->percent=book.size ? pos*100/book.size : 100;
    if (book.ebook && r->sheets>1) r->percent=(r->sheet*100+r->percent)/r->sheets;
}

static void position_text(unsigned anchor)
{
    if (anchor>=book.size) anchor=book.size ? book.size-1 : 0;
    layout();
    anchor=snap(anchor);
    book.starts[0]=anchor;
    book.known=1;
    book.ui.total=book.ui.page=0;
    book.ui.anchored=anchor!=0;
    render_text();
}

static bool previous_text(void)
{
    reader_t *r=&book.ui;
    if (r->page) {--r->page; render_text();return true;}
    unsigned end=book.starts[0];
    if (!end) return false;
    // Rebuild a single preceding spread. Never split a code point and
    // stop exactly at the original anchor, even after changing the font.
    uint32_t rows[READER_MAX_ROWS], pos=end, count=0;
    unsigned cap=r->lines*(r->turn ? 100 : 134), used, first=0;
    while (pos && end-pos<cap)
    {
        if (book.text[pos-1]=='\n' && ++count>r->lines) break;
        --pos;
    }
    pos=snap(pos);
    count=0;
    while (pos<end)
    {
        uint32_t next=block_at(pos,end,r->rows,READER_MAX_ROWS,&used);
        if (used) rows[count++%r->lines]=pos;
        pos=next;
        if (!(count&31) && book.pump) book.pump();
    }
    // The rows of a table and its heading may need more than a line each.
    for (unsigned i=count>r->lines ? count-r->lines : 0;i<count;i++)
    {
        first=rows[i%r->lines];
        if (page_at(first,end,r->rows)>=end) break;
    }
    if (book.known==WINDOW) book.known=WINDOW/2;
    memmove(book.starts+1,book.starts,book.known*sizeof(*book.starts));
    book.known++;
    book.starts[0]=first;
    r->anchored=first!=0;
    r->total=0;
    render_text();
    return true;
}

// Native PDF pages use a separate Rust object index. Only the current
// sheet is kept, either as plain text or one downscaled scanned image.
typedef struct {
    uint32_t offset, bytes, width, height;
    const uint8_t *text;
} pdf_page_t;
typedef bool (*pdf_read_t)(void *,uint32_t,uint8_t *,size_t);
extern size_t music_pdf_work(void);
extern int music_pdf(void *,pdf_read_t,uint32_t,void *,int,pdf_page_t *,void (*)(void),const codepage_t *);

static bool pdf_read(void *ctx, uint32_t at, uint8_t *data, size_t size)
{
    view_stream_t *s=ctx;
    static uint32_t clock;
    if (at-s->base>=s->fill && s->cache)
    {
        // Change places with the window that has it, or with the oldest one.
        pdf_window_t *w=&book.windows[0];
        for (int i=0;i<PDF_WINDOWS;i++)
        {
            pdf_window_t *v=&book.windows[i];
            if (!v->cache) {w=NULL;break;}
            if (at-v->base<v->fill) {w=v;break;}
            if (v->used<w->used) w=v;
        }
        if (w)
        {
            pdf_window_t old={s->cache,s->base,s->fill,++clock};
            s->cache=w->cache;
            s->base=w->base;
            s->fill=w->fill;
            *w=old;
        }
    }
    return view_read(s,at,data,size);
}

static int pdf_call(int page, pdf_page_t *out)
{
    return music_pdf(&book.file,pdf_read,book.file.size,book.pdf,page,out,book.pump,ebook_codepage());
}

static bool scanned_view(void)
{
    reader_t *r=&book.ui;
    view_image_t *src=&book.tiles[0], *im=&r->image;
    if (!src->px || !src->w || !src->h) return false;
    if (!im->px && !(im->px=malloc(256*READER_HEIGHT*2))) return false;
    unsigned w=256u<<r->zoom, h=w*src->h/src->w;
    if (h>(384u<<r->zoom)) { h=384u<<r->zoom; w=h*src->w/src->h; }
    if (!w || !h) return false;
    r->width=w;
    r->height=h;
    im->w=w<256 ? w : 256;
    im->h=h<READER_HEIGHT ? h : READER_HEIGHT;
    if (r->x>w-im->w) r->x=w-im->w;
    if (r->y>h-im->h) r->y=h-im->h;
    uint16_t columns[256];
    for (unsigned x=0; x<im->w; ++x) columns[x]=(r->x+x)*src->w/w;
    for (unsigned y=0; y<im->h; ++y)
    {
        if (!(y&63) && book.pump) book.pump();
        const uint16_t *row=src->px+((r->y+y)*src->h/h)*src->w;
        for (unsigned x=0; x<im->w; ++x)
            im->px[y*im->w+x]=row[columns[x]];
    }
    return true;
}

static bool native_sheet(unsigned sheet)
{
    reader_t *r=&book.ui;
    pdf_page_t p;
    free(book.text); book.text=NULL;
    free(book.starts); book.starts=NULL;
    r->sheet=sheet;
    r->x=r->y=r->page=r->total=r->percent=0;
    bool was_image=r->kind==FILE_PAGES;
    r->kind=FILE_PAGES;
    if (pdf_call(sheet,&p)!=1) return false;
    if (!p.bytes)
    {
        const char *note=p.width ? TX("글자를 꺼낼 수 없는 쪽이에요. PC에서 DSPG로 변환하면 볼 수 있어요.",
                                      "This page has no readable text. Convert it to DSPG on a PC to see it.") :
                                   TX("빈 쪽이에요.","This page is empty.");
        p.text=(const uint8_t *)note;
        p.bytes=strlen(note);
    }
    if (p.text)
    {
        r->kind=FILE_TEXT;
        if (was_image) r->zoom=0;
        book.text=malloc(p.bytes+1);
        if (!book.text) return false;
        memcpy(book.text,p.text,p.bytes);
        book.text[p.bytes]=0;
        book.size=p.bytes;
        if (!init_text()) return false;
        render_text();
        return true;
    }
    if (!was_image) r->zoom=0;
    unsigned scale=0;
    while ((p.width>>scale)>1024 || (p.height>>scale)>1536) ++scale;
    view_image_t *scan=&book.tiles[0];
    if (!view_jpeg(scan,&book.file,p.offset,p.bytes,p.width,p.height,scale) ||
        scan->w!=(p.width>>scale) || scan->h!=(p.height>>scale)) return false;
    return scanned_view();
}

// DSPG v2 stores three resolutions for each page. Each layer has an
// (offset, width, height) descriptor followed by an index of 256x192 JPEG
// tiles. A 256x324 viewport intersects at most two columns and three rows.
static bool load_page(void)
{
    reader_t *r = &book.ui;
    uint8_t entry[8];
    uint32_t descriptor = 16 + (r->page * 3 + r->zoom) * 8;
    if (!view_read(&book.file, descriptor, entry, 8)) return false;
    unsigned w = r->width = view_u16(entry+4), h = r->height = view_u16(entry+6);
    uint32_t table = view_u32(entry);
    if (!w || !h || w > (256u<<r->zoom) || h > (384u<<r->zoom) ||
        table < 16 + r->total * 24 || table > book.file.size) return false;
    unsigned cols = (w+255)/256, rows = (h+191)/192;
    if (cols*rows*8 > book.file.size - table) return false;
    view_image_t *im = &r->image;
    if (!im->px && !(im->px = malloc(256*READER_HEIGHT*2))) return false;
    im->w = w < 256 ? w : 256;
    im->h = h < READER_HEIGHT ? h : READER_HEIGHT;
    if (r->x > w - im->w) r->x = w - im->w;
    if (r->y > h - im->h) r->y = h - im->h;
    unsigned x_end = r->x + im->w, y_end = r->y + im->h;
    for (unsigned ty = r->y/192; ty*192 < y_end; ++ty)
    for (unsigned tx = r->x/256; tx*256 < x_end; ++tx)
    {
        uint32_t at = table + (ty*cols + tx)*8;
        unsigned slot = (ty%3)*2 + tx%2;
        view_image_t *tile = &book.tiles[slot];
        if (book.cached[slot] != at)
        {
            book.cached[slot] = 0;
            if (!view_read(&book.file, at, entry, 8)) return false;
            uint32_t off = view_u32(entry), len = view_u32(entry+4);
            if (off < table + cols*rows*8 || !len || len > 256*1024 ||
                !view_jpeg(tile, &book.file, off, len, 256, 192, 0)) return false;
            book.cached[slot] = at;
        }
        unsigned x0 = tx*256, y0 = ty*192;
        unsigned a = x0 > r->x ? x0 : r->x, b = y0 > r->y ? y0 : r->y;
        unsigned right = x_end < x0+256 ? x_end : x0+256;
        unsigned bottom = y_end < y0+192 ? y_end : y0+192;
        if (tile->w < right-x0 || tile->h < bottom-y0) return false;
        for (unsigned y=b; y<bottom; ++y)
            memcpy(im->px+(y-r->y)*im->w+(a-r->x), tile->px+(y-y0)*tile->w+(a-x0), (right-a)*2);
    }
    return true;
}

static void outline(void)
{
    free(book.toc);
    book.toc=NULL;
    book.headings=0;
    if (!book.text || book.ui.sheets>1) return;
    uint32_t pos=0, serviced=0;
    while (pos<book.size && book.headings<OUTLINE)
    {
        if (pos-serviced>=16384)
        {
            if (book.pump) book.pump();
            if (view_cancelled()) return;
            serviced=pos;
        }
        char *s=book.text+pos;
        unsigned n=0;
        while (n<6 && s[n]=='#') n++;
        if ((n && s[n]==' ') || (s[0]=='C' && !strncmp(s,"CHAPTER ",8)) ||
            (!strncmp(s,"제",3) && s[3]>='0' && s[3]<='9'))
        {
            if (!book.toc && !(book.toc=malloc(OUTLINE*sizeof(*book.toc)))) return;
            book.toc[book.headings++]=pos;
        }
        char *end=memchr(s,'\n',book.size-pos);
        if (!end) break;
        pos=(uint32_t)(end-book.text)+1;
    }
}

static void short_line(char *dst, size_t cap, const char *text)
{
    if (!cap) return;
    if (*text==LINE_TABLE && strnlen(text,1+SHAPE)==1+SHAPE) text+=1+SHAPE;
    else if (*text==LINE_ITEM && text[1]) text+=2;
    while (*text=='#' || *text==' ' || *text==LINE_ROW || *text==LINE_CODE || *text==LINE_RULE) text++;
    size_t n=0;
    while (n+1<cap && text[n] && text[n]!='\n') n++;
    while (n && (text[n]&0xc0)==0x80) n--;
    memcpy(dst,text,n);
    dst[n]=0;
    for (char *p=dst;*p;p++) if (*p==CELL) *p=' ';
}

// Places are kept for the laid out text, also while its source is shown.
static const char *laid_text(void) { return book.ui.plain && book.other ? book.other : book.text; }
static uint32_t laid_size(void) { return book.ui.plain && book.other ? book.other_size : book.size; }
static uint32_t convert(uint32_t pos, uint32_t from, uint32_t to)
{
    return from==to || !from ? pos : (uint32_t)((uint64_t)pos*to/from);
}

// A line of our own in front of a chapter or after it
static bool chapter_note(ebook_state_t state)
{
    const char *note=state==EBOOK_PREVIEW ? TX("본문이 손상되어 미리보기만 보여요.","The text is damaged. Only the preview is left.") :
                     state==EBOOK_CUT ? TX("이 뒤는 읽을 수 없어요.","The rest cannot be read.") :
                     state==EBOOK_EMPTY ? TX("글자가 없는 쪽이에요.","There is no text here.") : NULL;
    if (!note) return true;
    size_t n=strlen(note), at=state==EBOOK_PREVIEW ? 0 : book.size;
    char *text=realloc(book.text,book.size+n+5);
    if (!text) return false;
    book.text=text;
    memmove(text+at+n+3,text+at,book.size-at);
    memcpy(text+at,at ? "\n> " : "> ",at ? 3 : 2);
    memcpy(text+at+(at ? 3 : 2),note,n);
    if (!at) text[n+2]='\n';
    book.size+=n+3;
    text[book.size]=0;
    return true;
}

static bool load_chapter(unsigned sheet)
{
    reader_t *r=&book.ui;
    if (!book.ebook || sheet>=r->sheets) return false;
    free(book.text);
    book.text=NULL;
    book.size=book.known=0;
    picture_dispose(&r->gallery.pic);
    r->sheet=sheet;
    r->page=r->total=r->percent=0;
    r->kind=FILE_BOOK;
    r->anchored=false;
    if (!ebook_chapter(book.ebook,sheet,&book.text,&book.size,&r->gallery.pic)) return false;
    if (r->gallery.pic.pixels.px)
    {
        r->kind=FILE_COMIC;
        gallery_layout(&r->gallery,true);
        r->percent=(sheet+1)*100/r->sheets;
        return true;
    }
    if (!book.text || !chapter_note(ebook_state()) || !init_text()) return false;
    if (book.titles)
    {
        const char *title=book.text;
        while (*title=='\n') title++;
        short_line(book.titles+64*sheet,64,title);
    }
    render_text();
    return true;
}

static location_t here(void)
{
    const reader_t *r=&book.ui;
    location_t v={r->sheets ? r->sheet : r->kind==FILE_PAGES ? r->page : 0,0};
    if (book.text && book.starts && book.known>r->page)
        v.offset=convert(book.starts[r->page],book.size,laid_size());
    return v;
}

static int mark_at(location_t pos)
{
    for (int i=0;i<book.record.count;i++)
        if (book.record.marks[i].sheet==pos.sheet && book.record.marks[i].offset==pos.offset) return i;
    return -1;
}

static void remember(bool save)
{
    reader_t *r=&book.ui;
    if (r->error || !book.history) return;
    book.record.last=here();
    book.record.turn=r->turn;
    book.record.tone=r->dark ? 1 : r->sepia ? 2 : 0;
    book.record.large=r->kind!=FILE_PAGES && r->zoom;
    book.record.wide=r->wide;
    book.record.span=r->gallery.dual;
    book.record.rotation=r->gallery.rotation;
    r->marked=mark_at(book.record.last)>=0;
    if (save && memcmp(&book.record,&book.saved,sizeof(book.record)))
    {
        r->save_failed=!shelf_save(&book.record);
        if (!r->save_failed) book.saved=book.record;
    }
}

// Books keep the chapter or sheet in the upper 11 bits: MAX_TEXT has 21.
static uint32_t place_of(location_t v)
{
    const reader_t *r=&book.ui;
    if (!r->sheets) return book.text ? v.offset : v.sheet;
    return v.sheet<<21 | (v.offset<0x1fffff ? v.offset : 0x1fffff);
}

bool reader_place(uint32_t *from, uint32_t *to)
{
    const reader_t *r=&book.ui;
    location_t v=here();
    if (r->error || (r->sheets && v.sheet>=2047)) return false;
    *from=place_of(v);
    if (book.text && book.next<book.size) v.offset=convert(book.next,book.size,laid_size());
    else
    {
        // The last page of a chapter takes everything behind it.
        *to=r->sheets ? (v.sheet+1)<<21 : book.text ? 0xfffffffeu : *from+1;
        return true;
    }
    *to=place_of(v);
    return true;
}

// Called by the one-second player heartbeat after the audio-ready check.
// The comparison in remember() avoids writing when the page is unchanged.
void reader_checkpoint(bool force)
{
    if (!book.history || (!force && ++book.checkpoint<60)) return;
    book.checkpoint=0;
    remember(true);
}

static void recover(location_t loc)
{
    reader_t *r=&book.ui;
    if (r->sheets)
    {
        if (loc.sheet>=r->sheets) return;
        if (r->sheet!=loc.sheet || r->error)
            r->error=!(book.ebook ? load_chapter(loc.sheet) : native_sheet(loc.sheet));
    }
    else if (r->kind==FILE_PAGES && loc.sheet<r->total)
    {
        r->page=loc.sheet;
        r->x=r->y=0;
        r->error=!load_page();
    }
    if (!r->error && book.text)
        position_text(loc.offset<laid_size() ? convert(loc.offset,laid_size(),book.size) : 0);
}

const char *reader_open(const char *path, int kind, void (*pump)(void))
{
    reader_close();
    if (!view_open(&book.file,path,pump)) return TX("문서를 열 수 없어요","Cannot open document.");
    book.pump=pump;
    reader_t *r=&book.ui;
    r->kind=kind;
    const char *err=NULL;
    const char *dot=strrchr(path,'.');
    book.markup=kind==FILE_MD || kind==FILE_BOOK || kind==FILE_PDF;
    bool history=kind!=FILE_PICTURE && kind!=FILE_PHOTO_PC && shelf_open(&book.saved,path,&book.file);
    book.record=book.saved;
    if (history)
    {
        r->turn=book.saved.turn;
        r->dark=book.saved.tone==1;
        r->sepia=book.saved.tone==2;
        r->wide=book.saved.wide;
        r->gallery.rotation=book.saved.rotation;
        r->gallery.dual=book.saved.span;
        if (kind!=FILE_PAGES && kind!=FILE_PDF) r->zoom=book.saved.large;
    }
    if (kind==FILE_PHOTO_PC) err=TX("PC에서 DSPG로 변환하세요","Convert to DSPG on PC.");
    else if (kind==FILE_PICTURE)
    {
        if (!picture_load(&r->gallery.pic,&book.file,path,true))
            err=TX("사진 확인 또는 DSPG 변환","Check picture or use DSPG.");
        else
        {
            gallery_layout(&r->gallery,true);
            if (!r->gallery.pic.animation && !r->gallery.pic.preview) view_close(&book.file);
        }
    }
    else if (kind==FILE_BOOK || kind==FILE_COMIC)
    {
        r->book=true;
        book.ebook=ebook_open(&book.file,path,kind==FILE_COMIC);
        r->sheets=ebook_count(book.ebook);
        if (kind==FILE_BOOK && r->sheets>1)
            book.titles=calloc(r->sheets,64);
        unsigned start=book.saved.last.sheet<r->sheets ? book.saved.last.sheet : 0;
        bool ok=load_chapter(start);
        // Many old EPUBs begin with an empty title or rights page. Try up
        // to three further entries. A failure later remains navigable.
        if (!ok && start && !view_cancelled()) ok=load_chapter(0);
        for (unsigned i=1;!ok && kind==FILE_BOOK && !view_cancelled() && i<4 && i<r->sheets;i++)
            ok=load_chapter(i);
        if (!ok)
            err=ebook_state()==EBOOK_PASSWORD ? TX("암호가 걸린 문서예요","This document has a password.") :
                ebook_state()==EBOOK_LOCKED ? TX("배포용 문서라서 열 수 없어요","This distribution copy is locked.") :
                ebook_state()==EBOOK_OLD ? TX("한글 프로그램에서 HWPX로 저장하세요","Save it as HWPX first.") :
                kind==FILE_COMIC ? TX("그림책 확인 또는 DSPG 변환","Check comic or use DSPG.") :
                                   TX("책 형식 또는 인코딩 확인","Check format or encoding.");
        else if (book.text && start==r->sheet && book.saved.last.offset<book.size && book.saved.last.offset)
            position_text(book.saved.last.offset);
    }
    else if (kind==FILE_PDF)
    {
        book.pdf=calloc(1,music_pdf_work());
        for (int i=0;i<PDF_WINDOWS;i++) book.windows[i].cache=aligned_alloc(32,PDF_WINDOW);
        int pages=book.pdf ? pdf_call(-1,NULL) : 0;
        r->sheets=pages>0 ? pages : 0;
        if (pages<0) err=TX("암호가 걸린 PDF예요","This PDF is encrypted.");
        else if (!pages || !native_sheet(book.saved.last.sheet<r->sheets ? book.saved.last.sheet : 0))
            err=TX("PC에서 DSPG로 변환하세요","Convert to DSPG on PC.");
        else if (book.text)
        {
            r->zoom=book.saved.large;
            position_text(book.saved.last.offset);
        }
    }
    else if (kind==FILE_PAGES)
    {
        uint8_t h[16];
        if (!view_read(&book.file,0,h,16) || memcmp(h,"DSPG\2\0\0\0",8) ||
            !(r->total=view_u32(h+8)) || r->total>65535 || view_u32(h+12)!=book.file.size)
            err=TX("페이지 파일을 확인하세요","Invalid page file.");
        else
        {
            if (book.saved.last.sheet<r->total) r->page=book.saved.last.sheet;
            if (!load_page()) err=TX("페이지 파일을 확인하세요","Invalid page file.");
        }
    }
    else if (book.file.size>MAX_TEXT) err=TX("문서 크기 제한 2 MiB","Text limit is 2 MiB.");
    else if (!load_text(kind==FILE_MD ? 0 : dot && !strcasecmp(dot,".csv") ? 1 :
                        dot && !strcasecmp(dot,".tsv") ? 2 : -1)) err=TX("인코딩 또는 메모리 확인","Check encoding or memory.");
    else position_text(book.saved.last.offset);
    if (!err && history && !view_cancelled())
    {
        outline();
        book.history=!view_cancelled();
        remember(false);
    }
    if (err || view_cancelled()) reader_close();
    return err;
}

static unsigned pan(unsigned pos, int step, unsigned size, unsigned span)
{
    if (size <= span || (int)pos + step < 0) return 0;
    unsigned next = (int)pos + step;
    return next > size - span ? size - span : next;
}

void reader_photo_position(unsigned pos, unsigned count, bool dual)
{
    book.ui.page=pos;
    book.ui.total=count;
    book.ui.gallery.dual=dual;
    gallery_layout(&book.ui.gallery,true);
}

static unsigned contents(void)
{
    const reader_t *r=&book.ui;
    return r->sheets>1 ? r->sheets : r->kind==FILE_PAGES ? r->total :
           book.headings ? book.headings : 11;
}

static unsigned progress(void)
{
    const reader_t *r=&book.ui;
    unsigned part=book.text && book.size ? convert(here().offset,laid_size(),100) : 0;
    if (r->sheets>1) return (r->sheet*100+part)/r->sheets;
    return r->kind==FILE_PAGES && r->total>1 ? r->page*100/(r->total-1) : part;
}

static void last_spread(void)
{
    if (!book.text || !book.size) return;
    book.starts[0]=book.size;
    book.known=1;
    book.ui.page=0;
    previous_text();
    // The end offset is only a boundary, never a separate blank page.
    book.known=1;
}

static void jump_to(unsigned percent)
{
    reader_t *r=&book.ui;
    location_t pos={0};
    if (percent>100) percent=100;
    if (r->sheets>1)
    {
        pos.sheet=percent*r->sheets/100;
        if (pos.sheet==r->sheets) pos.sheet--;
        recover(pos);
        percent=percent*r->sheets-pos.sheet*100;
    }
    else if (r->kind==FILE_PAGES && r->total)
    {
        pos.sheet=(r->total-1)*percent/100;
        recover(pos);
    }
    if (!book.text || r->error || !book.size) return;
    unsigned off=book.size*percent/100;
    if (off==book.size) last_spread();
    else
    {
        unsigned first=off>96 ? off-96 : 0, line=off;
        while (line>first && book.text[line-1]!='\n') --line;
        position_text(line==first && first ? off : line);
    }
}

void reader_go(uint32_t place)
{
    const reader_t *r=&book.ui;
    location_t v={0,0};
    if (r->sheets) {v.sheet=place>>21;v.offset=place&0x1fffff;}
    else if (book.text) v.offset=place;
    else v.sheet=place;
    recover(v);
    remember(false);
    ++book.ui.serial;
}

static void menu(unsigned type, unsigned cursor)
{
    reader_t *r=&book.ui;
    r->menu=type;
    r->choices=type==READ_MARKS ? book.record.count : type==READ_CONTENTS ? contents() : READER_ITEMS;
    r->cursor=cursor<r->choices ? cursor : 0;
    r->seek=progress();
}

static void remove_mark(unsigned idx)
{
    shelf_entry_t *v=&book.record;
    if (idx>=v->count) return;
    --v->count;
    memmove(v->marks+idx,v->marks+idx+1,(v->count-idx)*sizeof(location_t));
    v->marks[v->count]=(location_t){0};
    remember(true);
}

static void toggle_mark(void)
{
    shelf_entry_t *v=&book.record;
    location_t pos=here();
    int idx=mark_at(pos);
    if (idx>=0) remove_mark(idx);
    else if (v->count==SHELF_MARKS) menu(READ_MARKS,0);
    else
    {
        v->marks[v->count++]=pos;
        remember(true);
    }
}

static void tone(unsigned value)
{
    book.ui.dark=value==1;
    book.ui.sepia=value==2;
}

static void alter(int step, bool confirm)
{
    reader_t *r=&book.ui;
    bool comic=r->kind==FILE_COMIC, pages=r->kind==FILE_PAGES;
    unsigned anchor=book.text && book.starts && book.known>r->page ? book.starts[r->page] : 0;
    switch (r->cursor)
    {
    case TOOL_LAYOUT:
        if (comic)
        {
            r->gallery.rotation=(r->gallery.rotation+4+step)%4;
            gallery_layout(&r->gallery,true);
        }
        else
        {
            r->turn=(r->turn+3+step)%3;
            if (book.text) position_text(anchor);
        }
        break;
    case TOOL_PAPER:
        if (comic) gallery_move(&r->gallery,READ_DUAL);
        else if (pages) r->dark=!r->dark;
        else tone(((r->dark ? 1 : r->sepia ? 2 : 0)+3+step)%3);
        break;
    case TOOL_SPACING:
        if (comic) gallery_move(&r->gallery,READ_ZOOM);
        else if (pages) {menu(READING,0);reader_move(READ_ZOOM);return;}
        else if (book.text) {r->wide=!r->wide;position_text(anchor);}
        break;
    case TOOL_INDEX:
        if (confirm)
        {
            unsigned cur=r->sheets>1 ? r->sheet : pages ? r->page : 0;
            anchor=here().offset;
            if (r->sheets<=1 && !pages)
            {
                if (!book.headings) cur=r->seek/10;
                else while (cur+1<book.headings && book.toc[cur+1]<=anchor) cur++;
            }
            menu(READ_CONTENTS,cur);
        }
        return;
    case TOOL_MARK:
        if (confirm && !r->error && book.history) toggle_mark();
        return;
    case TOOL_MARKS:
        if (confirm && book.record.count) menu(READ_MARKS,0);
        return;
    case TOOL_NOTE:
        return;                 // app.c opens the note
    case TOOL_SEEK:
        if (confirm) jump_to(r->seek);
        else r->seek=pan(r->seek,step*5,100,0);
        break;
    case TOOL_TIMER:
    {
        static const unsigned seconds[]={0,10,20,30,45,60,90};
        unsigned i=0;
        while (i<6 && seconds[i]!=r->interval) i++;
        r->interval=seconds[(i+7+step)%7];
        break;
    }
    }
    if (confirm) menu(READING,0);
}

static void settings(int action)
{
    reader_t *r=&book.ui;
    if (action==READ_MENU) {menu(READING,0);return;}
    if (action==READ_CANCEL)
    {
        if (r->menu==READ_TOOLS) menu(READING,0);
        else menu(READ_TOOLS,r->menu==READ_CONTENTS ? TOOL_INDEX : TOOL_MARKS);
        return;
    }
    if (!r->choices) return;
    if (action>=READ_CHOOSE && action<READ_CHOOSE+READER_ITEMS)
    {
        unsigned n=r->cursor/READER_ITEMS*READER_ITEMS+action-READ_CHOOSE;
        if (n>=r->choices) return;
        r->cursor=n;
        action=READ_NEXT;
    }
    if (action==READ_UP || action==READ_DOWN)
    {
        r->cursor=(r->cursor+(action==READ_UP ? r->choices-1 : 1))%r->choices;
        return;
    }
    bool left=action==READ_LEFT || action==READ_SHEET_BACK;
    bool right=action==READ_RIGHT || action==READ_SHEET_NEXT;
    if (r->menu==READ_TOOLS)
    {
        if (action>=READ_GOTO && action<=READ_GOTO+100)
        {r->cursor=TOOL_SEEK;r->seek=action-READ_GOTO;return;}
        if (left || right || action==READ_NEXT) alter(left ? -1 : 1,action==READ_NEXT);
        return;
    }
    if (left || right)
    {
        r->cursor=pan(r->cursor,left ? -READER_ITEMS : READER_ITEMS,r->choices,1);
        return;
    }
    if (r->menu==READ_MARKS && action==READ_ZOOM)
    {
        remove_mark(r->cursor);
        menu(book.record.count ? READ_MARKS : READ_TOOLS,book.record.count ? 0 : TOOL_MARKS);
        return;
    }
    if (action!=READ_NEXT) return;
    unsigned i=r->cursor, type=r->menu;
    menu(READING,0);
    if (type==READ_MARKS) recover(book.record.marks[i]);
    else if (r->sheets>1 || r->kind==FILE_PAGES) recover((location_t){i,0});
    else if (book.headings) position_text(convert(book.toc[i],laid_size(),book.size));
    else jump_to(i*10);
}


void reader_label(unsigned i, char *dst, size_t cap)
{
    const reader_t *r=&book.ui;
    if (!cap) return;
    dst[0]=0;
    if (i>=r->choices) return;
    if (r->menu==READ_MARKS)
    {
        location_t p=book.record.marks[i];
        if (p.sheet==r->sheet && book.text && p.offset<laid_size())
            short_line(dst,cap,laid_text()+p.offset);
        if (!*dst) snprintf(dst,cap,"%s %u   %s %u",r->book ? TX("장","Ch.") : TX("쪽","Page"),
                            (unsigned)p.sheet+1,TX("위치","Pos."),(unsigned)p.offset);
        return;
    }
    if (r->menu==READ_CONTENTS)
    {
        if (r->sheets>1 || r->kind==FILE_PAGES)
        {
            const char *entry=book.titles && book.titles[i*64] ? book.titles+i*64 : ebook_label(book.ebook,i);
            if (*entry) short_line(dst,cap,entry);
            else snprintf(dst,cap,TX("%u쪽","Page %u"),i+1);
        }
        else if (book.headings) short_line(dst,cap,laid_text()+book.toc[i]);
        else snprintf(dst,cap,"%u%%",i*10);
        return;
    }
    bool comic=r->kind==FILE_COMIC, pages=r->kind==FILE_PAGES;
    const char *label=NULL,*value=NULL;
    char num[24];
    switch (i)
    {
    case TOOL_LAYOUT:
        label=comic ? TX("회전","Rotate") : TX("읽기 방향","Orientation");
        if (comic) {snprintf(num,sizeof(num),"%u",r->gallery.rotation*90);value=num;}
        else value=r->turn==1 ? TX("세로 · 오른쪽","Portrait R") :
                   r->turn==2 ? TX("세로 · 왼쪽","Portrait L") : TX("기본","Normal");
        break;
    case TOOL_PAPER:
        label=comic ? TX("화면","Display") : TX("종이색","Paper");
        value=comic ? (r->gallery.dual ? TX("두 화면","Span") : TX("한 화면","Single")) :
              r->dark ? TX("야간","Night") : r->sepia && !pages ? TX("세피아","Sepia") : TX("기본","Normal");
        break;
    case TOOL_SPACING:
        if (comic || pages)
        {
            label=TX("확대","Zoom");
            snprintf(num,sizeof(num),"%ux",1u<<(comic ? r->gallery.zoom : r->zoom)); value=num;
        }
        else {label=TX("줄 간격","Spacing");value=r->wide ? TX("넓게","Wide") : TX("보통","Normal");}
        break;
    case TOOL_INDEX:
        label=TX("목차","Contents");
        snprintf(num,sizeof(num),"%u",contents());value=num;break;
    case TOOL_MARK:
        label=r->marked ? TX("책갈피 해제","Remove bookmark") : TX("책갈피 추가","Add bookmark");
        if (book.record.count>=SHELF_MARKS && !r->marked) label=TX("책갈피 가득 참","Bookmarks full");
        if (!book.history || r->save_failed) label=TX("기록 저장 실패","Save failed");
        break;
    case TOOL_MARKS:
        label=TX("책갈피 목록","Bookmarks");
        snprintf(num,sizeof(num),"%u / %u",book.record.count,SHELF_MARKS);value=num;break;
    case TOOL_NOTE:
        label=TX("이 쪽에 스티커 메모","Sticky note on this page");break;
    case TOOL_SEEK:
        label=TX("위치 이동","Go to");snprintf(num,sizeof(num),"%u%%",r->seek);value=num;break;
    case TOOL_TIMER:
        label=TX("자동 넘김","Auto turn");
        if (r->interval) {snprintf(num,sizeof(num),TX("%u초","%u sec"),r->interval);value=num;}
        else value=TX("끔","Off");
        break;
    }
    snprintf(dst,cap,"%s%s%s",label ? label : "",value ? "   " : "",value ? value : "");
}

static void turn_sheet(int delta, bool tail)
{
    reader_t *r=&book.ui;
    int next=(int)r->sheet+delta;
    if (next<0 || (unsigned)next>=r->sheets) return;
    r->error=!(book.ebook ? load_chapter(next) : native_sheet(next));
    if (tail && !r->error) last_spread();
}

static void move_page(int action)
{
    reader_t *r=&book.ui;
    if (action==READ_STYLE) {r->dark=!r->dark;return;}
    if (action==READ_ZOOM)
    {
        if (r->zoom==2) r->zoom=r->x=r->y=0;
        else {r->zoom++;r->x*=2;r->y*=2;}
    }
    else if (action==READ_PREV && r->page) {--r->page;r->x=r->y=0;}
    else if (action==READ_NEXT && r->page+1<r->total) {++r->page;r->x=r->y=0;}
    else
    {
        int dx=action==READ_LEFT ? -64 : action==READ_RIGHT ? 64 : 0;
        int dy=action==READ_UP ? -96 : action==READ_DOWN ? 96 : 0;
        if (action>=READ_DRAG)
        {
            dx=((action>>9)&511)-256;
            dy=(action&511)-256;
        }
        unsigned x=r->x, y=r->y;
        r->x=pan(r->x,dx,r->width,256);
        r->y=pan(r->y,dy,r->height,READER_HEIGHT);
        if (x==r->x && y==r->y && !r->error) return;
    }
    r->error=book.pdf ? !scanned_view() : !load_page();
}

static void navigate(int action)
{
    reader_t *r=&book.ui;
    if (r->kind==FILE_PICTURE)
    {
        if (action==READ_ZOOM && r->gallery.pic.preview && r->gallery.zoom<3 &&
            picture_refine(&r->gallery.pic,&book.file)) view_close(&book.file);
        if (!view_cancelled()) gallery_move(&r->gallery,action==READ_MENU ? READ_DUAL : action);
        return;
    }
    if (r->menu) {settings(action);return;}
    if (action==READ_MENU) {menu(READ_TOOLS,0);return;}
    if (r->sheets && (book.pdf || r->error || r->kind==FILE_COMIC))
    {
        int delta=action==READ_SHEET_BACK ? -1 : action==READ_SHEET_NEXT ? 1 : 0;
        if (!book.text || r->error)
        {
            if (action==READ_NEXT) delta=1;
            if (action==READ_PREV) delta=-1;
        }
        if (delta) {turn_sheet(delta,false);return;}
        if (r->error) return;
    }
    if (action==READ_SHEET_NEXT) action=READ_NEXT;
    if (action==READ_SHEET_BACK) action=READ_PREV;
    if (r->kind==FILE_COMIC) {gallery_move(&r->gallery,action);return;}
    if (r->kind==FILE_PAGES) {move_page(action);return;}
    if (!book.text) return;
    if (action==READ_ZOOM || action==READ_STYLE)
    {
        if (action==READ_STYLE && r->kind!=FILE_MD) {tone(r->dark ? 0 : 1);return;}
        uint32_t at=book.starts[r->page];
        if (action==READ_ZOOM) r->zoom^=1;
        else
        {
            r->plain=!r->plain;
            if (book.other)
            {
                char *text=book.text;
                uint32_t size=book.size;
                book.text=book.other;
                book.size=book.other_size;
                book.other=text;
                book.other_size=size;
                init_text();
                at=convert(at,size,book.size);
                for (unsigned i=0;at && i<256 && book.text[at-1]!='\n';i++) --at;
            }
        }
        position_text(at);
        return;
    }
    if (book.ebook && r->sheets>1 && (action==READ_UP || action==READ_DOWN))
    {
        turn_sheet(action==READ_UP ? -1 : 1,false);
        return;
    }
    int delta=action==READ_UP ? -10 : action==READ_DOWN ? 10 :
              action==READ_PREV || action==READ_LEFT ? -1 :
              action==READ_NEXT || action==READ_RIGHT ? 1 : 0;
    if (delta<0)
    {
        if (!previous_text()) {turn_sheet(-1,true);return;}
        while (++delta<0 && previous_text()) {}
    }
    else if (delta>0)
    {
        if (r->page+1>=book.known) {turn_sheet(1,false);return;}
        while (delta-- && r->page+1<book.known) {r->page++;render_text();}
    }
}

void reader_move(int action)
{
    book.timer=0;
    navigate(action);
    remember(false);
    ++book.ui.serial;
}

bool reader_tick(unsigned elapsed_ms)
{
    reader_t *r=&book.ui;
    if (r->menu || r->error) return false;
    if (r->interval)
    {
        book.timer+=elapsed_ms;
        if (book.timer>=r->interval*1000)
        {
            location_t last=here();
            reader_move(READ_NEXT);
            location_t now=here();
            if (now.sheet==last.sheet && now.offset==last.offset) r->interval=0;
            return true;
        }
    }
    gallery_t *g=&r->gallery;
    if (g->paused || !g->pic.animation) return false;
    book.elapsed+=elapsed_ms;
    if (book.elapsed<g->pic.delay_ms) return false;
    book.elapsed=0;
    picture_advance(&g->pic);
    ++g->frame;
    return true;
}
