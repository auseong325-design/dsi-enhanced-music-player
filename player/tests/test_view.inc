#include "movie.h"
#include "movie_avc.h"
#include "reader.h"
#include "shelf.h"

static void choose_view(const char *filename)
{
    assert(m.mode == MODE_BROWSER);
    for (int i=0; i<m.br->count; ++i)
    {
        if (strcmp(m.br->entries[i].name,filename)) continue;
        app_do(ACT_LIST_SELECT,i);
        frame();
        press(KEY_A);
        return;
    }
    fprintf(stderr,"Missing test file: %s\n",filename);
    abort();
}

// Optional path for complete playback of arbitrary converted test fixtures.
// Hardware time advances in 800-sample steps; the real SPU is tested separately.
static void viewer_matrix(bool extras)
{
    unsigned count = 0;
    for (int i=0; i<m.br->count; i++)
    {
        const char *name = m.br->entries[i].name;
        if (music_view_kind(name)!=FILE_AVI && music_view_kind(name)!=FILE_MOVIE &&
            !(extras && music_view_kind(name)==FILE_VIDEO)) continue;
        fprintf(stderr,"Playing %s\n",name);
        choose_view(name);
        const movie_t *v=movie_state();
        if (extras && m.mode==MODE_BROWSER)
        {
            press(KEY_X);
            assert(m.menu_count>8 && m.menu[5].name && !m.menu[6].name);
            app_do(ACT_MENU_GO,3);
            frame();
            if (!strcmp(name,"hd_high.mp4"))
            {
                assert(m.mode==MODE_BROWSER && m.notice);
                puts("HD guard PASS");
                continue;
            }
            assert(v->forced && m.mode==MODE_MOVIE);
        }
        assert(m.mode==MODE_MOVIE && v->shown && v->image.px);
        if (extras)
        {
            if (strstr(name,"ac3"))
                assert(v->forced && v->silent_fallback && !v->sound);
            if (strstr(name,"wide_aac")) assert(v->forced && v->sound);
            if (strstr(name,"vp8")) assert(v->vp8);
            if (strstr(name,"vorb")) assert(v->vorbis && !v->forced && v->sound);
            if (strstr(name,"opus")) assert(v->opus && v->sound && !v->forced);
            if (!strncmp(name,"m2",2)) assert(v->mpeg2 && !v->forced);
            if (strstr(name,".h264")) assert(v->avc && !v->forced);
            if (strstr(name,"raw420.")) assert(v->y4m);
            if (strstr(name,"mp4v") || strstr(name,"asp_")) assert(v->m4v && !v->h263 && !v->div3 && v->sound);
            if (strstr(name,"div3")) assert(v->m4v && v->div3 && !v->forced && v->mp3);
            if (strstr(name,"h263")) assert(v->m4v && v->h263 && !v->forced && v->aac);
            press(KEY_A);
            assert(v->paused);
            app_do(ACT_VIEW_MOVE,MOV_SEEK+450);
            assert(v->paused && !v->error && v->shown>1);
            if (!strncmp(name,"vfr.",4))
            {
                assert(v->duration>=1999 && v->duration<=2001 && !v->forced && v->sound);
                assert(v->shown==10 && v->ms>=832 && v->ms<=834);
                // Missing pictures 5, 11 and 17 hold the preceding image.
                app_do(ACT_VIEW_MOVE,MOV_SEEK+720);
                assert(!v->error && v->shown==15 && v->ms>=1332 && v->ms<=1334);
            }
            press(KEY_X);
            assert(!v->error);
            if (v->paused) press(KEY_A);
        }
        int peak=0;
        uint32_t digest=2166136261u;
        for (unsigned tick=0; !v->ended && tick < 60*60*60; tick++)
        {
            assert(!v->error && running && written>played);
            unsigned n=written-played>800 ? 800 : written-played;
            for (unsigned j=0; j<n; j++,played++)
            {
                const int16_t *p=sample_window+(played&(PCM_FIFO_FRAMES-1))*2;
                digest=(digest^(uint16_t)p[0])*16777619u;
                digest=(digest^(uint16_t)p[1])*16777619u;
                int sample=abs(p[0]);
                if (sample>peak) peak=sample;
            }
            movie_tick();
            movie_prepare();
        }
        assert(v->ended && !v->error && (v->sound ? peak>100 : !peak));
        if (extras && !strncmp(name,"vfr.",4)) assert(v->shown==21);
        printf("%s frames=%lu peak=%d pcm=%08lx\n",name,(unsigned long)v->shown,peak,(unsigned long)digest);
        press(KEY_B);
        if (extras && (strstr(name,"wide_aac") || strstr(name,"opus") || strstr(name,"vorb") || strstr(name,"_mp2")))
        {
            press(KEY_X);
            app_do(ACT_MENU_GO,4);
            frame();
            assert(v->shown && v->silent_fallback && !v->sound && v->forced);
            press(KEY_B);
        }
        count++;
    }
    assert(count);
    printf("Movie matrix PASS: %u complete files\n",count);
    library_free();
}

static unsigned reference_channel(int c)
{
    return c<=0 ? 0 : c>=(255<<8) ? 31 : c>>11;
}

static void color_table(void)
{
    uint8_t y[512], u[128], v[128];
    const uint8_t *planes[]={y,u,v};
    uint16_t pixels[512];
    for (int i=0; i<256; ++i) y[i]=y[511-i]=i;
    for (int cb=-128; cb<128; ++cb)
    {
        memset(u,cb+128,sizeof(u));
        for (int cr=-128; cr<128; ++cr)
        {
            memset(v,cr+128,sizeof(v));
            movie_yuv(pixels,planes,256,2,256);
            for (int i=0; i<256; ++i)
            {
                int light=298*(i-16)+128;
                uint16_t expected=0x8000 | reference_channel(light+409*cr) |
                    (reference_channel(light-100*cb-208*cr)<<5) | (reference_channel(light+516*cb)<<10);
                assert(pixels[i]==expected && pixels[511-i]==expected);
            }
        }
    }
    puts("YUV PASS: all 16777216 Y/Cb/Cr combinations match the integer RGB555 reference");
}

static void jpeg_progress(void) {}

static void movie_pixels(void)
{
    unsigned pixels=0;
    for (int i=0; i<5; i++)
    {
        char name[32];
        snprintf(name,sizeof(name),"fat:/frame-%d.jpg",i);
        view_stream_t stream;
        view_image_t a={0}, b={0};
        assert(view_open(&stream,name,jpeg_progress));
        assert(view_jpeg(&a,&stream,0,stream.size,256,192,0));
        stream.pump=NULL;
        assert(view_jpeg(&b,&stream,0,stream.size,256,192,0));
        assert(a.w==b.w && a.h==b.h && a.w && a.h);
        assert(!memcmp(a.px,b.px,a.w*a.h*2));
        pixels+=a.w*a.h;
        view_dispose(&a);
        view_dispose(&b);
        view_close(&stream);
    }
    printf("Video RGB555 PASS: %u identical pixels, full and partial blocks\n",pixels);
}

static shelf_entry_t last_position(void)
{
    shelf_entry_t last;
    view_stream_t s;
    const char *path=browser_path(m.br,m.br->cursor);
    assert(view_open(&s,path,NULL) && shelf_open(&last,path,&s));
    view_close(&s);
    return last;
}

static void reading_history(void)
{
    const reader_t *r=reader_state();
    choose_view("long.txt");
    assert(r->lines==21 && !r->page && !r->anchored);
    for (unsigned i=1;i<=460;i++)
    {
        reader_move(READ_NEXT);
        assert(!r->error && atoi(r->rows[0].text)==(int)i*21);
    }
    assert(r->anchored);
    for (int i=459;i>=100;i--)
    {
        reader_move(READ_PREV);
        assert(!r->error && atoi(r->rows[0].text)==i*21);
    }
    for (int i=0;i<60;i++) reader_checkpoint(false);
    uint32_t saved=last_position().last.offset;
    assert(saved>0);
    for (int i=0;i<8;i++)
    {
        reader_move(READ_MENU);
        reader_move(READ_CHOOSE+TOOL_MARK);
        assert(r->marked);
        reader_move(READ_CANCEL);
        reader_move(READ_NEXT);
    }
    reader_move(READ_MENU);
    reader_move(READ_CHOOSE+TOOL_MARK);
    assert(r->menu==READ_MARKS && r->choices==8);
    reader_move(READ_CANCEL);
    reader_move(READ_CANCEL);
    app_save(true);
    shelf_entry_t entry=last_position();
    assert(entry.count==8 && entry.marks[0].offset==saved && entry.last.offset>saved);
    press(KEY_B);
    choose_view("long.txt");
    assert(atoi(r->rows[0].text)==108*21);
    reader_move(READ_MENU);
    reader_move(READ_CHOOSE+TOOL_MARKS);
    reader_move(READ_CHOOSE);
    assert(r->marked && atoi(r->rows[0].text)==100*21);
    press(KEY_B);
    puts("Reading history PASS: 820 spreads, 8 bookmarks, autosave, resume and jump");
}

static void reading_test(void)
{
    const reader_t *r=reader_state();
    choose_view("aa01.png");
    assert(r->kind==FILE_PICTURE && r->gallery.pic.width==160 && running && player_queue_len()==2);
    snapshot("photo");
    press(KEY_X);
    assert(r->gallery.zoom==1 && r->gallery.x==128 && r->gallery.y==96);
    test_touch=(touchPosition){122,95};
    input(KEY_TOUCH,KEY_TOUCH,0);
    test_touch=(touchPosition){96,65};
    input(0,KEY_TOUCH,0);
    input(0,0,KEY_TOUCH);
    assert(r->gallery.x==154 && r->gallery.y==126);
    press(KEY_Y);
    assert(r->gallery.rotation==1 && r->gallery.h==384);
    press(KEY_START);
    assert(r->gallery.dual);
    press(KEY_R);
    assert(r->gallery.dual && r->gallery.pic.animation && !r->gallery.paused);
    uint16_t before=r->gallery.pic.pixels.px[0];
    assert(reader_tick(520) && r->gallery.pic.pixels.px[0]!=before);
    press(KEY_A);
    assert(r->gallery.paused && !reader_tick(520));
    press(KEY_R);
    assert(!r->gallery.pic.animation && !strcmp(r->gallery.pic.codec,"WebP"));
    press(KEY_B);
    assert(!strcmp(m.br->entries[m.br->cursor].name,"aa03.webp"));
    choose_view("novel.epub");
    assert(m.mode==MODE_READER && r->sheets==3 && r->sheet==0 && r->rows[0].heading && r->book);
    assert(strstr(r->rows[0].text,"제1장") && !r->turn && !r->error);
    snapshot("ebook");
    press(KEY_START);
    press(KEY_A);
    assert(r->turn==1 && r->lines==30 && !r->menu);
    snapshot("portrait");
    press(KEY_START);
    press(KEY_RIGHT); // pointing down when the hinge stands upright
    assert(r->menu==READ_TOOLS && r->cursor==TOOL_PAPER);
    press(KEY_UP);
    assert(r->dark);
    press(KEY_DOWN);
    assert(!r->dark);
    press(KEY_B);
    press(KEY_R);
    assert(r->page==1 && r->sheet==0);
    press(KEY_X);
    assert(r->zoom==1 && r->lines==22);
    char line[256];
    strcpy(line,r->rows[0].text);
    press(KEY_START);
    app_do(ACT_VIEW_MOVE,READ_CHOOSE+TOOL_MARK);
    assert(r->marked && !r->save_failed);
    press(KEY_B);
    assert(!r->menu && m.mode==MODE_READER);
    press(KEY_B);
    choose_view("novel.epub");
    assert(!strcmp(r->rows[0].text,line) && r->turn==1 && r->zoom && r->marked);
    press(KEY_L);
    assert(!r->marked);
    press(KEY_R);
    assert(!strcmp(r->rows[0].text,line) && r->marked);
    press(KEY_START);
    app_do(ACT_VIEW_MOVE,READ_CHOOSE+TOOL_INDEX);
    assert(r->menu==READ_CONTENTS && r->choices==3);
    char title[96];
    reader_label(1,title,sizeof(title));
    assert(strstr(title,"제2장"));
    app_do(ACT_VIEW_MOVE,READ_CHOOSE+1);
    assert(!r->menu && r->sheet==1 && !r->marked && strstr(r->rows[0].text,"제2장"));
    press(KEY_START);
    app_do(ACT_VIEW_MOVE,READ_CHOOSE+TOOL_MARKS);
    assert(r->menu==READ_MARKS && r->choices==1);
    press(KEY_A);
    assert(!r->menu && r->sheet==0 && !strcmp(r->rows[0].text,line) && r->marked);
    press(KEY_START);
    app_do(ACT_VIEW_MOVE,READ_CHOOSE+TOOL_MARKS);
    press(KEY_X);
    assert(!r->marked);
    press(KEY_B);
    press(KEY_START);
    press(KEY_A);
    assert(r->turn==2);
    snapshot("portrait-left");
    press(KEY_START);
    press(KEY_LEFT);
    assert(r->cursor==TOOL_PAPER);
    tap(14,17); // leftmost portrait footer cell
    assert(!r->menu);
    press(KEY_START);
    app_do(ACT_VIEW_MOVE,READ_CHOOSE+TOOL_SPACING);
    assert(r->wide && r->lines==20);
    press(KEY_START);
    app_do(ACT_VIEW_MOVE,READ_CHOOSE+TOOL_TIMER);
    assert(r->interval==10 && !reader_tick(9900) && reader_tick(101));
    press(KEY_START);
    app_do(ACT_VIEW_MOVE,READ_GOTO+100);
    press(KEY_A);
    assert(r->sheet==2 && r->percent==100 && !r->error && reader_tick(10001) && !r->interval);
    press(KEY_B);
    choose_view("comic.cbz");
    assert(r->kind==FILE_COMIC && r->sheets==3 && *r->gallery.pic.pixels.px==0x801f);
    press(KEY_R);
    assert(*r->gallery.pic.pixels.px==0x83e0);
    press(KEY_Y);
    press(KEY_X);
    assert(r->gallery.rotation==1 && r->gallery.zoom==1);
    press(KEY_R);
    assert(*r->gallery.pic.pixels.px==0xfc00 && r->gallery.rotation==1);
    press(KEY_B);
    choose_view("comic.cbz");
    assert(r->sheet==2 && r->gallery.rotation==1 && *r->gallery.pic.pixels.px==0xfc00);
    press(KEY_B);
    choose_view("pocket.mobi");
    assert(r->sheets==1 && strstr(r->rows[0].text,"제1장"));
    tap(211,156);
    assert(r->menu==READ_TOOLS);
    tap(100,84);
    assert(r->menu==READ_CONTENTS && r->choices==3);
    tap(80,65);
    assert(!r->menu && strstr(r->rows[0].text,"제3장"));
    press(KEY_B);
    assert(running && player_queue_len()==2);
    puts("Books PASS: 2 orientations, bookmarks, resume, contents, timer, comics, GIF, pan and queue isolation");
}

// An animated memo is a film whose pages can be turned by hand
static void memo_test(void)
{
    const uint32_t pos=m.np.pos_ms;
    choose_view("memo.ppm");
    const movie_t *v=movie_state();
    assert(m.mode==MODE_MOVIE && v->memo && v->sound && running && !v->error);
    assert(v->image.w==256 && v->image.h==192 && v->duration==2000 && v->rate==1200 && v->scale==100);
    char path[600];
    snprintf(path,sizeof(path),"%s",browser_path(m.br,m.br->cursor));
    strcpy(strrchr(path,'.'),".ref");
    FILE *f=fopen(path,"rb");
    static uint8_t want[24][4+2*6144];
    assert(f && !fseek(f,8,SEEK_SET) && fread(want,1,sizeof(want),f)==sizeof(want) && !fclose(f));
    static const uint16_t pens[4]={0,0,0x94bf,0xfce1};
    press(KEY_RIGHT);
    press(KEY_LEFT);
    press(KEY_LEFT);
    for (int i=23, n=0; n<30; n++, i=(i+(n<4 ? 23 : 1))%24)
    {
        // Back from the first page to the last, on around the end
        const uint8_t *w=want[i];
        assert(v->paused && !running && !v->error && v->shown==(unsigned)i+1);
        uint16_t paper=w[0] ? 0xffff : 0x8421, ink=w[0] ? 0x8421 : 0xffff;
        for (int p=0; p<256*192; p++)
        {
            uint16_t c=w[4+p/8]>>(p&7)&1 ? (w[1]<2 ? ink : pens[w[1]]) :
                       w[4+6144+p/8]>>(p&7)&1 ? (w[2]<2 ? ink : pens[w[2]]) : paper;
            assert(v->image.px[p]==c);
        }
        press(n<3 ? KEY_LEFT : KEY_RIGHT);
    }
    press(KEY_A);
    assert(!v->paused && running);
    // Two seconds a round, and it goes on until B
    unsigned rounds=0, last=v->shown, loud=0;
    for (int i=0; i<500; i++)
    {
        // Only the end of a round leaves less than a frame of sound
        assert(running && written>played);
        for (unsigned j=0; j<790 && played<written; j++,played++)
            loud+=abs(sample_window[(played&(PCM_FIFO_FRAMES-1))*2])>1000;
        movie_tick();
        frame();
        movie_prepare();
        assert(!v->error && !v->ended && m.np.pos_ms==pos);
        if (v->shown<last) rounds++;
        last=v->shown;
    }
    assert(rounds==5 && v->skipped==0 && loud>20000);
    snapshot("memo");
    press(KEY_B);
    assert(m.mode==MODE_BROWSER && running);
    choose_view("badmemo.ppm");
    assert(m.mode==MODE_BROWSER && m.notice && running);
}

static void viewer_test(void)
{
    movie_pixels();
    color_table();
    assert(m.mode == MODE_BROWSER);
    press(KEY_Y);
    choose_view("01.mp3");
    assert(m.mode == MODE_PLAYER && running && player_queue_len()==2);
    fill();
    played += 16000;
    press(KEY_B);
    reading_test();
    reading_history();
    choose_view("notes.md");
    const reader_t *r=reader_state();
    assert(m.mode==MODE_READER && r->rows[0].heading && !strcmp(r->rows[0].text,"밤의 기록"));
    assert(r->rows[2].quote && running && player_queue_len()==2);
    snapshot("document");
    press(KEY_Y);
    assert(r->plain && !strcmp(r->rows[0].text,"# 밤의 기록"));
    press(KEY_R);
    assert(r->page==1);
    tap(85,177);
    assert(!r->page);
    tap(147,177);
    assert(r->zoom);
    press(KEY_DOWN);
    assert(r->page>1);
    press(KEY_B);
    assert(m.mode==MODE_BROWSER && running);
    choose_view("old.txt");
    assert(m.mode==MODE_READER && !strcmp(r->rows[0].text,"안녕하세요"));
    tap(18,178);
    choose_view("unicode.txt");
    assert(m.mode==MODE_READER && !strcmp(r->rows[0].text,"한글"));
    press(KEY_B);
    choose_view("book.pdf");
    assert(m.mode==MODE_READER && r->total==2 && r->image.w==256);
    snapshot("page");
    press(KEY_X);
    press(KEY_DOWN);
    press(KEY_RIGHT);
    assert(r->zoom==1 && r->y && r->x);
    test_touch=(touchPosition){150,95};
    input(KEY_TOUCH,KEY_TOUCH,0);
    test_touch=(touchPosition){130,55};
    input(0,KEY_TOUCH,0);
    input(0,0,KEY_TOUCH);
    assert(r->x==84 && r->y==136 && !r->page);
    press(KEY_R);
    assert(r->page==1 && !r->x && !r->y);
    press(KEY_Y);
    assert(r->dark);
    press(KEY_B);
    choose_view("native.pdf");
    assert(m.mode==MODE_READER && r->sheets==2 && r->kind==FILE_TEXT && !r->sheet);
    assert(!strcmp(r->rows[0].text,"한글문서") && !strcmp(r->rows[1].text,"A B") && running);
    press(KEY_R);
    assert(r->sheet==1 && r->kind==FILE_PAGES && !r->error && r->width==256);
    press(KEY_X);
    press(KEY_RIGHT);
    press(KEY_DOWN);
    assert(r->zoom==1 && r->x==64 && r->y==96 && !r->error);
    press(KEY_L);
    assert(!r->sheet && !r->error && !strcmp(r->rows[0].text,"한글문서"));
    press(KEY_B);
    const char *bad[]={"loop.pdf","bad.mpg","large.mp4","bad.dpg","bad.flv","bad.mkv","short.avi","bad.mp4","invalid.txt","missing.mp4","bad.dspg","huge.txt","bad.avi"};
    for (unsigned i=0; i<sizeof(bad)/sizeof(*bad); i++)
    {
        choose_view(bad[i]);
        assert(m.mode==MODE_BROWSER && m.notice && running);
    }
    const char *xvid[]={"classic.avi","cif.avi"};
    for (unsigned i=0; i<2; i++)
    {
        choose_view(xvid[i]);
        const movie_t *x=movie_state();
        assert(m.mode==MODE_MOVIE && x->m4v && !x->forced && !x->error && x->shown && x->image.w==(i ? 234 : 256));
        press(KEY_B);
        assert(m.mode==MODE_BROWSER && running);
    }
    memo_test();
    uint32_t pos=m.np.pos_ms;
    choose_view("clip.avi");
    const movie_t *v=movie_state();
    assert(m.mode==MODE_MOVIE && running && v->sound && v->image.w==256 && !v->error);
    assert(m.np.state==PS_PAUSED && m.np.pos_ms==pos);
    uint32_t hash=0;
    for (unsigned i=0; i<v->image.w*v->image.h; i++) hash=hash*31+v->image.px[i];
    int peak=0;
    for (int i=0; i<75; ++i)
    {
        assert(running && written-played>=790);
        for (unsigned j=0; j<790; j++,played++)
        {
            int val=abs(sample_window[(played&(PCM_FIFO_FRAMES-1))*2]);
            if (val>peak) peak=val;
        }
        movie_tick();
        frame();
        movie_prepare();
        assert(!v->error && m.np.pos_ms==pos);
    }
    assert(peak>1000 && v->shown>=18 && v->skipped==0);
    uint32_t next=0;
    for (unsigned i=0; i<v->image.w*v->image.h; i++) next=next*31+v->image.px[i];
    assert(hash!=next);
    snapshot("movie");
    press(KEY_A);
    assert(v->paused && !running);
    tap(128,78);
    assert(v->ms>=1400 && v->ms<=1500 && v->paused && !v->error);
    tap(151,110);
    assert(!v->paused && running);
    app_lid(true);
    assert(v->paused && !running);
    app_lid(false);
    press(KEY_X);
    assert(!v->ms && !v->paused);
    played+=20000;
    movie_tick();
    assert(v->skipped>=4 && !v->error);
    for (int i=0; i<200 && !v->ended; ++i)
    {
        played+=written-played>810 ? 810 : written-played;
        movie_tick();
    }
    assert(v->ended && v->paused && !running);
    press(KEY_B);
    assert(m.mode==MODE_BROWSER && running && m.np.valid && m.np.pos_ms+1>=pos && m.np.pos_ms<=pos+1);
    app_do(ACT_PLAY_PAUSE,0);
    assert(!running);
    choose_view("compact.avi");
    assert(m.mode==MODE_MOVIE && v->mp3 && running);
    unsigned audible=0;
    for (unsigned i=0; i<105; i++)
    {
        assert(written-played>=800);
        for (unsigned j=0; j<800; ++j,++played)
            if (abs(sample_window[(played&(PCM_FIFO_FRAMES-1))*2])>600) audible++;
        movie_tick();
        assert(!v->error);
    }
    assert(audible>35000 && v->shown>20);
    tap(174,78);
    assert(v->ms>=1900 && v->ms<=2200 && !v->error);
    press(KEY_B);
    assert(!running);
    choose_view("native.mp4");
    assert(m.mode==MODE_MOVIE && v->avc && v->aac && !v->error && v->duration==15000);
    uint16_t *first_avc=malloc(v->image.w*v->image.h*2);
    assert(first_avc);
    memcpy(first_avc,v->image.px,v->image.w*v->image.h*2);
    movie_prepare();
    assert(v->shown==1 && !memcmp(first_avc,v->image.px,v->image.w*v->image.h*2));
    press(KEY_RIGHT);
    assert(v->ms==10000 && !v->error && v->shown==151);
    press(KEY_A);
    tap(185,78);
    assert(v->ms>10500 && !v->error && v->paused);
    press(KEY_X);
    assert(!v->ms && !v->error && running);
    press(KEY_B);
    const char *iso[]={"native.3gp","native.m4v","camera.mov"};
    for (int k=0;k<3;k++)
    {
        choose_view(iso[k]);
        assert(m.mode==MODE_MOVIE && v->sound && !v->error);
        assert(v->aac==(k==0) && v->mp3==(k==1) && v->avc==(k!=2));
        tap(178,78);
        assert(!v->error && v->ms>1900);
        press(KEY_B);
    }
    const char *wrapped[]={"native.mkv","native.flv"};
    for (unsigned k=0;k<2;k++)
    {
        choose_view(wrapped[k]);
        assert(m.mode==MODE_MOVIE && v->avc && v->aac && !v->error && v->duration==15000);
        assert(v->image.w==256 && v->image.h==144 && !memcmp(first_avc,v->image.px,256*144*2));
        press(KEY_RIGHT);
        assert(v->ms==10000 && !v->error && v->shown==151);
        press(KEY_X);
        assert(!v->ms && !v->error && running && !memcmp(first_avc,v->image.px,256*144*2));
        press(KEY_B);
    }
    free(first_avc);
    choose_view("mp2sound.avi");
    assert(m.mode==MODE_MOVIE && v->mp2 && !v->error && v->sound);
    tap(173,78);
    assert(!v->error && v->ms>1800);
    press(KEY_B);
    choose_view("native.dpg");
    assert(m.mode==MODE_MOVIE && v->mpeg1 && v->mp2 && !v->error && v->duration==15000);
    assert(v->image.w==256 && v->image.h==192);
    press(KEY_RIGHT);
    assert(!v->error && v->ms==10000 && v->shown==151);
    tap(155,78);
    assert(!v->error && v->ms>8800 && v->ms<9400);
    press(KEY_X);
    assert(!v->ms && !v->error);
    press(KEY_B);
    const char *ps[]={"native.mpg","pack.mpeg","simple.m1v","pieces.mpg"};
    uint32_t first_mpeg=0;
    for (unsigned i=0;i<4;i++)
    {
        choose_view(ps[i]);
        assert(m.mode==MODE_MOVIE && v->mpeg1 && !v->error && v->duration==15000);
        assert(v->sound==(i<2) && v->mp2==v->sound);
        assert(v->image.w==192 && v->image.h==144);
        uint32_t digest=0;
        for (unsigned j=0;j<192*144;j++) digest=digest*31+v->image.px[j];
        if (i==0) first_mpeg=digest;
        assert(first_mpeg && digest==first_mpeg);
        press(KEY_RIGHT);
        assert(!v->error && v->ms==10000 && v->shown==251);
        press(KEY_X);
        assert(!v->ms && !v->error && v->shown==1);
        press(KEY_B);
    }
    const char *larger[]={"qvga.mp4","portrait.3gp"};
    const unsigned width[]={256,144};
    for (unsigned i=0;i<2;i++)
    {
        choose_view(larger[i]);
        assert(m.mode==MODE_MOVIE && !v->error && !v->sound && v->duration==4000);
        assert(v->image.w==width[i] && v->image.h==192 && v->avc);
        tap(142,78);
        assert(v->ms>=2100 && v->ms<=2400 && !v->error);
        press(KEY_B);
    }
    choose_view("silent.avi");
    assert(m.mode==MODE_MOVIE && !v->sound && v->raw && v->image.px[0]==0x801f);
    press(KEY_B);
    assert(m.mode==MODE_BROWSER && !running && m.np.state==PS_PAUSED);
    library_free();
    puts("Viewer PASS: UTF-8 Markdown / UTF-16 / CP949 / PDF native + prepared / MJPEG+PCM / Xvid / H.264+AAC / MOV / M4V / 3GP / MKV / FLV / DPG+MP2 / MPEG-PS / M1V / QVGA / portrait /  RGB / seek / pause / damage / music restore");
}
