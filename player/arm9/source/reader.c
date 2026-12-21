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

#define MAX_TEXT (2u*1024*1024)
extern const uint16_t cp949_table[126*190];
extern int music_document(const uint8_t *, size_t, char *, size_t, const uint16_t *, void (*)(void));

static struct {
    reader_t ui;
    view_stream_t file;
    view_image_t tiles[6];
    uint32_t cached[6];
    void *pdf;
    char *text;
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
    free(book.text);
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

static bool load_text(void)
{
    uint32_t n = book.file.size;
    book.text = malloc(n + 1);
    if (!book.text || !view_read(&book.file, 0, book.text, n)) return false;
    view_close(&book.file);
    const uint8_t *raw = (const uint8_t *)book.text;
    int needed = music_document(raw, n, NULL, 0, cp949_table, book.pump);
    if (needed < 0) return false;
    if (needed)
    {
        char *out = malloc(needed);
        if (!out) return false;
        int len = music_document(raw, n, out, needed, cp949_table, book.pump);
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
        p[j++] = (unsigned char)c < 32 && c != '\n' ? ' ' : c;
    }
    book.size = j;
    p[j] = 0;
    return init_text();
}

// Bound the probe independently of physical line length. Avoid splitting
// UTF-8 sequences. A long URL or CJK run can wrap even without whitespace.
static uint32_t line_at(uint32_t off, uint32_t limit, read_line_t *line)
{
    const reader_t *r=&book.ui;
    char *s=book.text+off;
    bool md=(r->kind==FILE_MD || r->kind==FILE_BOOK) && !r->plain && (!off || s[-1]=='\n');
    line->heading=line->quote=false;
    if (md)
    {
        unsigned hashes=0;
        while (hashes<6 && s[hashes]=='#') hashes++;
        if (hashes && s[hashes]==' ' && off+hashes+1<limit) { line->heading=true; s+=hashes+1; }
        else if (s[0]=='>' && s[1]==' ' && off+2<limit) {line->quote=true; s+=2;}
    }
    size_t n=0, max=limit-(uint32_t)(s-book.text);
    while (n<sizeof(line->text)-1 && n<max && s[n] && s[n]!='\n') n++;
    while (n && (s[n]&0xc0)==0x80) --n;
    memcpy(line->text,s,n);
    line->text[n]=0;
    unsigned width=(r->turn ? 178 : 242)-(line->quote ? 12 : 0);
    unsigned fit=utext_fit(r->zoom ? FONT_16 : FONT_12,line->text,width);
    if (fit<n && s[fit]!=' ')
    {
        unsigned split=fit;
        while (split && s[split-1]!=' ') --split;
        if (split>fit/2) fit=split;
    }
    line->text[fit]=0;
    s+=fit;
    if (fit<max && *s=='\n') ++s;
    uint32_t next=(uint32_t)(s-book.text);
    // Valid text is normalized before this point. Never spin if a font
    // rejects a single glyph or a file contains a zero byte.
    if (next==off && next<limit)
    {
        next++;
        while (next<limit && (book.text[next]&0xc0)==0x80) next++;
    }
    return next;
}

static void render_text(void)
{
    reader_t *r=&book.ui;
    layout();
    uint32_t pos=book.starts[r->page];
    uint32_t end=r->page+1<book.known ? book.starts[r->page+1] : book.size;
    memset(r->rows,0,sizeof(r->rows));
    for (unsigned i=0;i<r->lines && pos<end;i++)
        pos=line_at(pos,end,&r->rows[i]);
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
    while (anchor && (book.text[anchor]&0xc0)==0x80) --anchor;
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
    unsigned cap=r->lines*(r->turn ? 100 : 134);
    while (pos && end-pos<cap)
    {
        if (book.text[pos-1]=='\n' && ++count>r->lines) break;
        --pos;
    }
    while (pos && (book.text[pos]&0xc0)==0x80) --pos;
    count=0;
    while (pos<end)
    {
        rows[count++%r->lines]=pos;
        pos=line_at(pos,end,&r->rows[0]);
        if (!(count&31) && book.pump) book.pump();
    }
    unsigned first=count>r->lines ? rows[count%r->lines] : rows[0];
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
extern uint32_t music_pdf(void *,pdf_read_t,uint32_t,void *,int,pdf_page_t *,void (*)(void));

static bool pdf_read(void *ctx, uint32_t at, uint8_t *data, size_t size)
{
    return view_read(ctx,at,data,size);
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
    if (!music_pdf(&book.file,pdf_read,book.file.size,book.pdf,sheet,&p,book.pump)) return false;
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
    while (*text=='#' || *text==' ') text++;
    size_t n=0;
    while (n+1<cap && text[n] && text[n]!='\n') n++;
    while (n && (text[n]&0xc0)==0x80) n--;
    memcpy(dst,text,n);
    dst[n]=0;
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
    if (!book.text || !init_text()) return false;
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
    if (book.text && book.starts && book.known>r->page) v.offset=book.starts[r->page];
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
    if (!r->error && book.text) position_text(loc.offset<book.size ? loc.offset : 0);
}

const char *reader_open(const char *path, int kind, void (*pump)(void))
{
    reader_close();
    if (!view_open(&book.file,path,pump)) return TX("문서를 열 수 없어요","Cannot open document.");
    book.pump=pump;
    reader_t *r=&book.ui;
    r->kind=kind;
    const char *err=NULL;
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
            err=kind==FILE_COMIC ? TX("그림책 확인 또는 DSPG 변환","Check comic or use DSPG.") :
                                   TX("책 형식 또는 인코딩 확인","Check format or encoding.");
        else if (book.text && start==r->sheet && book.saved.last.offset<book.size && book.saved.last.offset)
            position_text(book.saved.last.offset);
    }
    else if (kind==FILE_PDF)
    {
        book.pdf=calloc(1,music_pdf_work());
        if (!book.pdf || !(r->sheets=music_pdf(&book.file,pdf_read,book.file.size,
                                                book.pdf,-1,NULL,pump)) ||
            !native_sheet(book.saved.last.sheet<r->sheets ? book.saved.last.sheet : 0))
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
    else if (!load_text()) err=TX("인코딩 또는 메모리 확인","Check encoding or memory.");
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
    unsigned part=book.text && book.size ? here().offset*100/book.size : 0;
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
    unsigned anchor=here().offset;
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
    else if (book.headings) position_text(book.toc[i]);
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
        if (p.sheet==r->sheet && book.text && p.offset<book.size)
            short_line(dst,cap,book.text+p.offset);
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
        else if (book.headings) short_line(dst,cap,book.text+book.toc[i]);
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
        if (action==READ_STYLE) r->plain=!r->plain;
        else r->zoom^=1;
        position_text(here().offset);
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
    ++g->revision;
    return true;
}
