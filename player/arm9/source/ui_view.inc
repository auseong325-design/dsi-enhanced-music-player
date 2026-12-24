// Reading and watching are independent of the four music tabs. The browser
// stays on the same entry underneath and music keeps its own queue.
// Synchronous loads can take several seconds on a large scanned PDF. Keep
// the previous page visible until the next one is ready and animate only
// this small area while pumping audio. Repaint even if the load fails.
static void wait_box(const char *text)
{
    rrect(TOP,50,76,156,40,T->line);
    rrect(TOP,51,77,154,38,T->panel);
    text_center(TOP,FONT_12,53,83,150,text,T->text);
}

void ui_seek_wait(void)
{
    wait_box(TX("위치 찾는 중","Finding the position"));
    text_center(TOP,FONT_12,53,98,150,TX("버튼을 누르면 멈춤","Press a button to stop"),T->sub);
    invalidate(TOP);
}

void ui_view_wait(unsigned step, bool cancel)
{
    if (!step) wait_box(cancel ? TX("읽는 중   B 취소","Reading   B Cancel") : TX("읽는 중","Reading"));
    for (unsigned i=0; i<5; i++)
        rrect(TOP,95+14*i,102,10,5,i==step%5 ? T->accent : T->line);
    invalidate(TOP);
}

static const char *view_title(const app_model_t *m)
{
    return m->br->entries[m->br->cursor].name;
}

#include "ui_reading.inc"

// ARM9 video lines go straight to VRAM. Full word alignment permits
// paired load/store bursts without disabling the sound timer interrupt.
static void view_words(uint16_t *dst, const uint16_t *src, unsigned bytes)
{
#if defined(__arm__)
    while (bytes >= 32)
    {
        __builtin_memcpy(__builtin_assume_aligned(dst,4),__builtin_assume_aligned(src,4),32);
        dst+=16; src+=16; bytes-=32;
    }
#endif
    if (bytes) memcpy(dst,src,bytes);
}

static void view_bitmap(int s, const view_image_t *im, unsigned x, unsigned y,
                        unsigned y0, unsigned h, bool inverse)
{
    if (x >= im->w || y >= im->h || !im->px) return;
    unsigned w = im->w - x;
    if (w > 256) w = 256;
    if (h > im->h - y) h = im->h - y;
    uint16_t *dst = utext_fb(s) + y0 * 256 + (256 - w) / 2;
    const uint16_t *src = im->px + y * im->w + x;
    if (!inverse && w==256 && im->w==256 && !(((uintptr_t)dst | (uintptr_t)src) & 3))
    {
        view_words(dst,src,h*256*2);
        return;
    }
    for (unsigned row=0; row<h; row++, dst+=256, src+=im->w)
    {
        // VRAM ignores byte writes. Edge tiles and odd image widths can be
        // halfword aligned even if the first scanline was word aligned.
        if (!inverse && !(((uintptr_t)dst | (uintptr_t)src | (w*2)) & 3))
            view_words(dst,src,w*2);
        else
        {
            uint16_t mask = inverse ? 0x7fff : 0;
            for (unsigned col=0; col<w; ++col) dst[col] = src[col] ^ mask;
        }
    }
}

// The mark of a sticky note: empty where one can be stuck, in its colour
// where one is.
enum { NOTE_SLOT=9, FRAME_SLOT=5 };
static void note_mark(int x,int y)
{
    const uint16_t paper=studio_page_note();
    rect(BOT,x,y,11,11,T->bg);
    if (paper) for (int i=1;i<10;i++) rect(BOT,x+1,y+i,i<7 ? 9 : 16-i,1,paper);
    lcd_icon(x,y,IC_STICKY,paper ? RGB(84,72,52) : T->sub);
}

enum { PHOTO_Y = 81, PHOTO_H = 22 };
static uint32_t wall_view(const reader_t *r) { return hi(hi(hi(hi(5,r->serial),r->gallery.revision),r->gallery.frame),r->gallery.rotation); }

static void draw_gallery(const app_model_t *m, const reader_t *r)
{
    const gallery_t *g=&r->gallery;
    const bool note=changed(BOT,NOTE_SLOT,studio_page_note()), next=changed(TOP,FRAME_SLOT,g->frame);
    if (!changed(TOP,0,hi(hi(hi(hi(78,g->revision),r->serial),m->locked),wall_is(wall_view(r)))))
    {
        if (note && !r->menu && !g->dual) note_mark(237,7);
        if (!next) return;
        // The next picture of an animation: the paper and the buttons stay
        // as they are. Painted again every time, they were seen half done.
        gallery_blit(g,utext_fb(TOP),false,media_pump_audio);
        if (r->menu) return;
        if (g->dual) gallery_blit(g,utext_fb(BOT),true,media_pump_audio);
        else gallery_preview(g,utext_fb(BOT),9,27,133,105,T->accent);
        return;
    }
    if (g->w<256 || g->h<(g->dual ? 384u : 192u)) rect(TOP,0,0,256,192,0x8000);
    gallery_blit(g,utext_fb(TOP),false,media_pump_audio);
    media_pump_audio();
    if (r->menu) {reading_tools(r);return;}
    if (g->dual)
    {
        if (g->w<256 || g->h<384) rect(BOT,0,0,256,192,0x8000);
        gallery_blit(g,utext_fb(BOT),true,media_pump_audio);
        return;
    }
    rect(BOT,0,0,256,192,T->bg);
    text(BOT,FONT_12,7,5,222,view_title(m),T->text);
    note_mark(237,7);
    rrect(BOT,5,23,141,113,T->line);
    rrect(BOT,6,24,139,111,T->panel);
    gallery_preview(g,utext_fb(BOT),9,27,133,105,T->accent);
    char detail[48];
    if (r->book) reading_position(r,detail,sizeof(detail));
    else snprintf(detail,sizeof(detail),"%u / %u",(unsigned)r->page+1,(unsigned)r->total);
    text_center(BOT,FONT_12,148,28,104,detail,T->accent_dark);
    text_center(BOT,FONT_12,148,48,104,g->pic.codec,T->text);
    snprintf(detail,sizeof(detail),"%u x %u",g->pic.width,g->pic.height);
    text_center(BOT,FONT_12,148,65,104,detail,T->sub);
    if (r->book)
    {
        pref_button(152,86,97,g->rotation!=0,TX("Y 회전","Y Rotate"));
        pref_button(152,111,97,false,TX("START 설정","START Tools"));
    }
    else
    {
        // What is seen above, as it is.
        pref_button(152,PHOTO_Y,97,g->rotation!=0,TX("Y 회전","Y Rotate"));
        pref_button(152,PHOTO_Y+PHOTO_H,97,false,TX("START 두 화면","START Span"));
        pref_button(152,PHOTO_Y+2*PHOTO_H,97,wall_is(wall_view(r)),TX("배경으로","Backdrop"));
    }
    text_center(BOT,FONT_12,3,146,250,m->locked ? TX("잠금","Locked") :
                r->book ? TX("L/R 쪽 넘김   확대 후 드래그","L/R Pages   Drag after zoom") :
                g->pic.animation ? (g->paused ? TX("A 재생   L/R 사진 이동","A Play   L/R Browse") :
                                                TX("A 정지   L/R 사진 이동","A Pause   L/R Browse")) :
                TX("L/R 사진 이동   확대 후 드래그","L/R Browse   Drag after zoom"),T->sub);
    pref_button(2,169,60,false,TX("B 뒤로","B Back"));
    pref_button(66,169,60,false,TX("L 이전","L Prev"));
    snprintf(detail,sizeof(detail),"X %ux",1u<<g->zoom);
    pref_button(130,169,60,g->zoom!=0,detail);
    pref_button(194,169,60,false,TX("R 다음","R Next"));
}

static void draw_reader(const app_model_t *m)
{
    const reader_t *r = reader_state();
    if (r->kind==FILE_PICTURE || r->kind==FILE_COMIC) { draw_gallery(m,r); return; }
    bool pages = r->kind == FILE_PAGES;
    uint32_t key = hi(hi(hi(hi(hi(18, r->page), r->zoom), r->x), r->y),
                      r->dark | (r->plain<<1) | (r->error<<2) | (m->locked<<3));
    const bool note=changed(BOT,NOTE_SLOT,studio_page_note());
    if (!changed(TOP,0,hi(hi(key,r->sheet),r->serial)))
    {
        if (note && !r->menu && !(r->turn && !r->error)) note_mark(88,155);
        return;
    }
    uint16_t paper = pages ? (r->dark ? 0x8000 : 0xffff) : r->dark ? RGB(15,19,25) : T->panel;
    uint16_t ink = r->dark ? RGB(220,225,221) : T->text;
    if (r->sepia && !pages) {paper=RGB(247,231,196);ink=RGB(61,41,20);}
    if (r->turn && !r->error)
    {
        reading_portrait(m,r,paper,ink);
        if (r->menu) reading_tools(r);
        return;
    }
    rect(TOP,0,0,256,192,paper);
    rect(BOT,0,0,256,150,paper);
    rect(TOP,0,0,256,18,T->bg);
    text(TOP,FONT_12,6,3,244,view_title(m),T->text);
    if (r->error)
        text_center(TOP,FONT_12,0,90,256,r->book ? TX("읽기 실패 · L/R 다른 장","Cannot read. L/R to skip") : r->sheets ? TX("PC에서 DSPG로 변환하세요","Convert to DSPG on PC.") :
                    TX("페이지 읽기 실패","Cannot read page"),r->dark ? 0xffff : pages ? 0x8000 : ink);
    else if (pages)
    {
        view_bitmap(TOP,&r->image,0,0,18,174,r->dark);
        media_pump_audio();
        view_bitmap(BOT,&r->image,0,174,0,150,r->dark);
        if (r->height > READER_HEIGHT)
        {
            int h = 148*READER_HEIGHT/r->height;
            rect(BOT,253,1,3,148,T->line);
            rect(BOT,253,1+(148-h)*r->y/(r->height-READER_HEIGHT),3,h,T->accent);
        }
        if (r->width > 256)
        {
            int w = 250*256/r->width;
            rect(BOT,1,147,250,3,T->line);
            rect(BOT,1+(250-w)*r->x/(r->width-256),147,w,3,T->accent);
        }
    }
    else
    {
        int top=r->split, step=r->step;
        for (int i=0; i<(int)r->lines; i++)
        {
            if (i == top) media_pump_audio();
            reading_row(r,&r->rows[i],i < top ? TOP : BOT,i < top ? 22 + i*step : 2 + (i-top)*step,ink,paper);
        }
    }
    if (r->menu) {reading_tools(r);return;}
    rect(BOT,0,150,256,42,T->bg);
    rect(BOT,0,150,256,1,T->line);
    char pos[48];
    reading_position(r,pos,sizeof(pos));
    text(BOT,FONT_12,5,154,80,pos,T->text);
    note_mark(88,155);
    const char *style=pages ? TX("Y 반전","Y Invert") :
        r->kind==FILE_MD ? (r->plain ? TX("Y 제목","Y Style") : TX("Y 원문","Y Raw")) :
        r->dark ? TX("Y 기본","Y Day") : TX("Y 야간","Y Night");
    text_center(BOT,FONT_12,106,154,62,style,T->sub);
    text_right(BOT,FONT_12,167,154,84,m->locked ? TX("잠금","Locked") :
               r->interval ? TX("자동 · 설정","Auto · Tools") : TX("START 설정","START Tools"),T->accent_dark);
    pref_button(2,169,60,false,TX("B 뒤로","B Back"));
    pref_button(66,169,60,false,TX("◀ 이전","◀ Prev"));
    pref_button(130,169,60,r->zoom!=0,pages ? (r->zoom==2 ? "X 4x" : r->zoom ? "X 2x" : "X 1x") :
                r->zoom ? "X 16px" : "X 12px");
    pref_button(194,169,60,false,TX("다음 ▶","Next ▶"));
}

static void draw_movie(const app_model_t *m)
{
    const movie_t *v = movie_state();
    const bool words = film_text_at(v->ms), frame = changed(TOP,0,hi(v->shown,v->error));
    if ((frame || words) && !v->error)
    {
        // The top LCD has a single VRAM bitmap. A decode can finish at
        // any scanline. Present the complete frame early in blanking,
        // without moving any of the copy or decoding into the audio IRQ.
#ifdef REG_VCOUNT
        unsigned line = REG_VCOUNT;
        if (line < 192 || line > 206) swiWaitForVBlank();
#endif
        if (changed(TOP,1,hi(v->image.w,v->image.h))) rect(TOP,0,0,256,192,0x8000);
        const unsigned above = (192-v->image.h)/2;
        const bool band = words || film_text_shown();
        if (frame) view_bitmap(TOP,&v->image,0,0,above,band ? FILM_TEXT_Y-above : 192,false);
        if (band) film_text_blit(utext_fb(TOP),&v->image);
    }

    // Keep controls in VRAM while time advances. Clearing the whole lower
    // screen every 200 ms made buttons disappear for a scan on busy frames.
    char info[80];
    if (changed(BOT,0,17))
    {
        rect(BOT,0,0,256,192,T->bg);
        rect(BOT,0,0,256,48,T->panel);
        const ppm_info_t *memo=v->memo ? ppm_info() : NULL;
        if (memo && memo->author[0])
        {
            snprintf(info,sizeof(info),TX("%s의 움직이는 메모","Animated memo by %s"),memo->author);
            text(BOT,FONT_16,8,6,240,info,T->text);
        }
        else text(BOT,FONT_16,8,6,240,view_title(m),T->text);
        if (memo && strcmp(memo->author,memo->original))
            snprintf(info,sizeof(info),TX("%u장   1초에 %u장   처음 그린 사람 %s","%u pages   %u a second   first drawn by %s"),
                     (unsigned)memo->frames,(unsigned)memo->speed/100,memo->original);
        else if (memo && memo->speed<100)
            snprintf(info,sizeof(info),TX("%u장   2초에 1장","%u pages   one in two seconds"),(unsigned)memo->frames);
        else if (memo)
            snprintf(info,sizeof(info),TX("%u장   1초에 %u장","%u pages   %u a second"),(unsigned)memo->frames,(unsigned)memo->speed/100);
        else snprintf(info,sizeof(info),"%s   %ux%u   %u.%u fps   %s",
                 v->vp8 ? "VP8" : v->y4m ? "YUV" : v->raw ? "RGB" : v->mpeg2 ? "MPEG-2" : v->mpeg1 ? "MPEG-1" : v->avc ? "H.264" :
                 v->div3 ? "DivX 3" : v->h263 ? "H.263" : v->m4v ? "MPEG-4" : "MJPEG",
                 v->image.w,v->image.h,(unsigned)(v->rate/v->scale),(unsigned)((v->rate*10/v->scale)%10),
                 v->vorbis ? "Vorbis" : v->opus ? "Opus" : v->mp2 ? "MP2" : v->aac ? "AAC" : v->mp3 ? "MP3" : v->sound ? "PCM" : TX("무음","Silent"));
        text(BOT,FONT_12,8,29,240,info,T->sub);
        button(BOT,"btn4",5,97,58,32,false,TX("B 뒤로","B Back"));
        button(BOT,"btn4",68,97,58,32,false,memo ? TX("◀ 한 장","◀ Page") : "-10s");
        button(BOT,"btn4",194,97,58,32,false,memo ? TX("한 장 ▶","Page ▶") : "+10s");
        text_center(BOT,FONT_12,0,165,256,memo ? TX("▲▼ 음량   ◀▶ 한 장씩   B 목록","▲▼ Volume   ◀▶ Turn pages   B Files") : v->silent_fallback ? TX("강제 재생 · 음성 제외   B 목록","Force play · No audio   B Files") :
                    v->forced ? TX("강제 재생   ◀▶ 이동   B 목록","Force play   ◀▶ Seek   B Files") :
                    film_text_any() ? TX("START 자막   ▲▼ 음량   ◀▶ 이동","START Subtitles   ▲▼ Volume   ◀▶ Seek") :
                    TX("▲▼ 음량   ◀▶ 이동   B 목록","▲▼ Volume   ◀▶ Seek   B Files"),T->sub);
    }
    if (changed(BOT,1,v->memo ? v->shown : v->ms/1000))
    {
        char a[20], b[20];
        fmt_time(a,sizeof(a),v->ms);
        fmt_time(b,sizeof(b),v->duration);
        snprintf(info,sizeof(info),"%s / %s",a,b);
        if (v->memo) snprintf(info,sizeof(info),TX("%u / %u장","Page %u of %u"),(unsigned)v->shown,(unsigned)ppm_info()->frames);
        rect(BOT,10,50,158,24,T->bg);
        text(BOT,FONT_12,10,55,158,info,T->text);
    }
    if (changed(BOT,2,m->vol_db))
    {
        snprintf(info,sizeof(info),"%d dB",m->vol_db);
        rect(BOT,168,50,78,24,T->bg);
        text_right(BOT,FONT_12,168,55,78,m->vol_db < -40 ? TX("음소거","Mute") : info,T->sub);
    }
    unsigned progress = (uint64_t)v->ms*240/v->duration;
    if (v->memo) progress = v->shown*240/ppm_info()->frames;
    if (changed(BOT,3,progress))
    {
        // Drawing directly to BG2 exposed the cleared bar for a scanline
        // on busy frames. Compose in the reader's idle line buffer first.
        gfx_surface_t bar={.px=strip};
        gfx_bind(BOT,&bar);
        gfx_clip(8,0,240,8);
        rect(BOT,8,0,240,8,T->bg);
        rrect(BOT,8,0,240,6,T->line);
        if (progress && !put_bar(BOT,"prog_fill",8,0,progress)) rrect(BOT,8,0,progress,6,T->accent);
        gfx_noclip();
        gfx_bind(BOT,NULL);
        gfx_dirty(BOT,8,76,240,8);
        uint16_t *dst=utext_fb(BOT)+76*256;
        for (int y=0;y<8;y++) memcpy(dst+y*256+8,strip+y*256+8,240*2);
    }
    if (changed(BOT,4,v->paused | (v->ended<<1)))
    {
        rect(BOT,131,97,58,32,T->bg);
        button(BOT,"btn4",131,97,58,32,!v->paused,v->ended ? TX("다시","Replay") :
               v->paused ? TX("재생","Play") : TX("일시정지","Pause"));
    }
    if (film_text_any() && !v->error && !m->locked)
    {
        film_text_label(info,sizeof(info));
        if (changed(BOT,5,hs(6,info)))
        {
            rect(BOT,0,132,256,28,T->bg);
            pref_button(5,137,58,false,TX("L -0.5초","L -0.5 s"));
            pref_button(68,137,121,false,info);
            pref_button(194,137,58,false,TX("+0.5초 R","+0.5 s R"));
        }
    }
    else if (changed(BOT,5,v->error | (m->locked<<1)))
    {
        rect(BOT,0,132,256,28,T->bg);
        text_center(BOT,FONT_12,0,142,256,v->error ? TX("영상 읽기 실패","Cannot decode video") :
                    m->locked ? TX("잠금","Locked") : TX("A 재생/멈춤   X 처음   Y 음소거","A Play/Pause   X Restart   Y Mute"),T->text);
    }
}

static bool view_pressed, view_drag;
static int view_x, view_y;

static app_action_t view_touch(const app_model_t *m, int x, int y, uint32_t down, uint32_t up)
{
    if (x < 0 || x > 255 || y < 0 || y > 191) { view_pressed=false; return act(ACT_NONE,0); }
    if (m->mode == MODE_READER)
    {
        const reader_t *r=reader_state();
        bool photo=r->kind==FILE_PICTURE || r->kind==FILE_COMIC;
        unsigned turn=photo ? 0 : r->turn;
        if (turn)
        {
            int px=x;
            x=turn==1 ? 191-y : y;
            y=turn==1 ? px : 255-px;
        }
        if (r->menu)
        {
            if (!(down&KEY_TOUCH)) return act(ACT_NONE,0);
            unsigned height=turn ? 256 : 192, width=turn ? 192 : 256;
            int start=turn ? 25 : 22, step=turn ? 22 : 16;
            if (y>=start && y<start+step*READER_ITEMS)
            {
                int item=(y-start)/step;
                if (r->menu==READ_TOOLS && item==TOOL_SEEK && r->cursor!=TOOL_SEEK)
                    return act(ACT_VIEW_MOVE,READ_GOTO+x*100/(width-1));
                return act(ACT_VIEW_MOVE,READ_CHOOSE+item);
            }
            if (y<start || (unsigned)y<height-(turn?25:24)) return act(ACT_VIEW_MOVE,READ_CANCEL);
            return act(ACT_VIEW_MOVE,x<width/4 ? READ_CANCEL : x<width/2 ? READ_LEFT :
                        x<width*3/4 ? READ_NEXT : READ_RIGHT);
        }
        if (turn && !r->error)
        {
            if (down&KEY_TOUCH)
            {
                if (y>=232) return act(ACT_VIEW_MOVE,READ_MENU);
                view_x=x; view_y=y;
                view_pressed=true;view_drag=false;
            }
            if (!view_pressed) return act(ACT_NONE,0);
            int dx=view_x-x,dy=view_y-y;
            if (up&KEY_TOUCH) view_pressed=false;
            if (r->kind==FILE_PAGES && (abs(dx)>=8 || abs(dy)>=8))
            {
                view_x=x;view_y=y;view_drag=true;
                return act(ACT_VIEW_MOVE,READ_DRAG | ((dx+256)<<9) | (dy+256));
            }
            if (!view_pressed && !view_drag)
                return act(ACT_VIEW_MOVE,abs(dx)>=20 ? (dx>0 ? READ_NEXT : READ_PREV) :
                           x<96 ? READ_PREV : READ_NEXT);
            return act(ACT_NONE,0);
        }
        if (photo && !r->gallery.dual && !r->book && (down & KEY_TOUCH) && x>=148 && y>=PHOTO_Y-1 && y<PHOTO_Y+3*PHOTO_H)
        {
            int row=(y-PHOTO_Y+1)/PHOTO_H;
            return row==2 ? act(ACT_WALL,(int32_t)wall_view(r)) : act(ACT_VIEW_MOVE,row ? READ_DUAL : READ_STYLE);
        }
        if (photo && !r->gallery.dual && r->book && (down & KEY_TOUCH) && x>=148 && y>=84 && y<136)
            return act(ACT_VIEW_MOVE, y<109 ? READ_STYLE : READ_MENU);
        if (photo && !r->gallery.dual && (down & KEY_TOUCH) && x>=228 && y<23) return act(ACT_STUDIO,STUDIO_STICKY);
        if ((down & KEY_TOUCH) && (y < 150 || (photo && r->gallery.dual)))
        {
            view_x=x; view_y=y;
            view_pressed=true; view_drag=false;
        }
        if (view_pressed)
        {
            int dx=view_x-x, dy=view_y-y;
            if (up & KEY_TOUCH) view_pressed=false;
            if ((r->kind==FILE_PAGES || (photo && r->gallery.zoom)) && (abs(dx)>=8 || abs(dy)>=8))
            {
                view_x=x; view_y=y; view_drag=true;
                return act(ACT_VIEW_MOVE, READ_DRAG | ((dx+256)<<9) | (dy+256));
            }
            if (!view_pressed && !view_drag && photo && abs(dx)<20 && abs(dy)<20)
                return act(ACT_VIEW_MOVE,r->gallery.dual ? READ_DUAL : r->gallery.pic.animation ? READ_PLAY : READ_ZOOM);
            if (!view_pressed && !view_drag)
                return act(ACT_VIEW_MOVE,abs(dx)>=20 ? (dx>0 ? READ_NEXT : READ_PREV) :
                          x<128 ? READ_PREV : READ_NEXT);
            return act(ACT_NONE,0);
        }
        if (!(down & KEY_TOUCH)) return act(ACT_NONE,0);
        if (y<168 && !photo && x>=80 && x<106) return act(ACT_STUDIO,STUDIO_STICKY);
        if (y<168 && !photo && x>=164) return act(ACT_VIEW_MOVE,READ_MENU);
        if (y < 168) return act(ACT_VIEW_MOVE,photo ? (r->gallery.pic.animation ? READ_PLAY : READ_DUAL) : READ_STYLE);
        if (x < 64) return act(ACT_VIEW_CLOSE,0);
        return act(ACT_VIEW_MOVE,x < 128 ? READ_PREV : x < 192 ? READ_ZOOM : READ_NEXT);
    }
    if (!(down & KEY_TOUCH)) return act(ACT_NONE,0);
    if (y >= 68 && y <= 92)
        return act(ACT_VIEW_MOVE,MOV_SEEK + (x <= 8 ? 0 : x >= 248 ? 1000 : (x-8)*1000/240));
    if (film_text_any() && y >= 133 && y <= 160)
        return act(ACT_FILM_TEXT,x < 66 ? -500 : x < 192 ? 0 : 500);
    if (y < 94 || y > 132) return act(ACT_NONE,0);
    if (x < 64) return act(ACT_VIEW_CLOSE,0);
    return act(ACT_VIEW_MOVE,x < 128 ? MOV_BACK : x < 192 ? MOV_TOGGLE : MOV_FORWARD);
}
