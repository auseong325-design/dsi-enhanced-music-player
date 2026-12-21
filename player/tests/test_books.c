#include "ebook.h"
#include "browser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// File names written by make_books.py select the expectation:
//   broken.*, reject-open-*  ebook_open() itself returns NULL
//   refuse-*                 well-formed ZIP without a readable body; refused
//   reject-pageN-*           opens; ebook_chapter() fails for page N only
//   images-*.epub            three red, green, blue picture pages
//   pagesNN-*.cbz            NN pages, page k is RGB(8k,0,248)
//   *.cbz                    three red, green, blue pages
//   other                    the standard three-chapter text (.epub, .kepub
//                            and .hwpx: one chapter each; others: one text)

enum { TEXT, RGB, RAMP };

typedef struct {
    bool opened;
    unsigned count;
    uint32_t failed;    // ebook_chapter() returned false, bit per chapter
    bool content;       // every loaded chapter had the expected content
    unsigned seen, hangul;
} result_t;

static int calls,stop;
static void pump(void)
{
    if (++calls==stop) view_set_cancelled(true);
}

static uint16_t pixel(int style, unsigned i)
{
    return style==RAMP ? 0x8000|(i+1)|(31<<10) : 0x8000|(31<<(i*5));
}

static result_t run(view_stream_t *s,const char *name,bool comic,int style)
{
    result_t r={0};
    r.content=true;
    ebook_t *b=ebook_open(s,name,comic);
    if (!b) return r;
    r.opened=true;
    r.count=ebook_count(b);
    for (unsigned i=0;i<r.count && i<32;i++)
    {
        picture_t pic={0};
        char *text=NULL;
        uint32_t n=0;
        if (!ebook_chapter(b,i,&text,&n,&pic))
        {
            r.failed|=1u<<i;
            r.content&=!text && !n;
            if (r.count==3) r.seen=i+1;  // the next chapter keeps its marker slot
        }
        else if (style!=TEXT)
            r.content&=!text && n==0 && pic.pixels.px && pic.pixels.px[0]==pixel(style,i);
        else
        {
            r.content&=text && n && strlen(text)==n && !strstr(text,"HIDDEN");
            const char *marks[]={"CHAPTER-ONE","CHAPTER-TWO","CHAPTER-THREE"};
            const char *p=text;
            for (unsigned j=0;j<3 && text;j++)
            {
                const char *next=strstr(text,marks[j]);
                if (!next) continue;
                r.content&=next>=p && j==r.seen;
                p=next;
                r.seen++;
            }
            for (unsigned j=0;j<n;j++)
                if ((unsigned char)text[j]>=0xea && (unsigned char)text[j]<=0xed) r.hangul++;
        }
        picture_dispose(&pic);
        free(text);
    }
    ebook_close(b);
    return r;
}

int main(int argc,char **argv)
{
    unsigned failed=0;
    for (int i=1;i<argc;i++)
    {
        const char *name=strrchr(argv[i],'/');
        name=name ? name+1 : argv[i];
        bool comic=strstr(name,".cbz") || strstr(name,".cbt") || strstr(name,".tar");
        assert(music_view_kind(name)==(comic?FILE_COMIC:FILE_BOOK));
        bool reject_open=!strncmp(name,"broken.",7) || !strncmp(name,"reject-open-",12) ||
                         !strncmp(name,"refuse-",7);
        int bad_page=-1;
        if (!strncmp(name,"reject-page",11)) bad_page=atoi(name+11)-1;
        assert(bad_page<32);
        int style=comic || !strncmp(name,"images-",7) ? RGB : TEXT;
        // EPUB/KEPUB spine items and HWPX sections are chapters; .hml/.fodt are one.
        unsigned want=(comic || strstr(name,".epub") || strstr(name,".kepub") ||
                       strstr(name,".hwpx")) ? 3 : 1;
        if (!strncmp(name,"pages",5)) {style=RAMP; want=(unsigned)atoi(name+5);}

        view_stream_t s;
        assert(view_open(&s,argv[i],pump));
        result_t r=run(&s,name,comic,style);
        bool ok;
        const char *why="";
        if (reject_open) {ok=!r.opened; why="ebook_open accepted it";}
        else if (bad_page>=0)
        {
            ok=r.opened && r.count==want && r.failed==1u<<bad_page && r.content;
            why=!r.opened ? "ebook_open refused it" :
                !(r.failed&(1u<<bad_page)) ? "damaged page loaded" : "other pages wrong";
        }
        else
        {
            ok=r.opened && !r.failed && r.count==want && r.content &&
               (style!=TEXT || (r.seen==3 && r.hangul>6000));
            why=!r.opened ? "ebook_open refused it" : r.failed ? "a chapter failed" :
                r.count!=want ? "wrong chapter count" : "wrong content";
        }
        if (ok && !reject_open && bad_page<0)
        {
            // A cancel at the first pump must be an explicit refusal.
            s.fill=0; stop=calls+1;
            result_t c=run(&s,name,comic,style);
            view_set_cancelled(false);
            if (c.opened && !c.failed) {ok=false; why="cancel was ignored";}
        }
        printf("%s %s",ok?"OK":"FAIL",name);
        if (!ok) printf(" (%s; opened=%d count=%u failed=%#x)",why,r.opened,r.count,r.failed);
        printf("\n");
        failed+=!ok;
        view_close(&s);
    }
    assert(argc>1);
    return !!failed;
}
