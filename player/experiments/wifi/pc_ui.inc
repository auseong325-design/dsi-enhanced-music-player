// Draw inside the active theme. No second framebuffer, separate font or
// permanently reserved Wi-Fi sprites.
#include "heard_now.h"
static void pc_ip_text(char *out, size_t len, uint32_t ip)
{
    snprintf(out,len,"%u.%u.%u.%u",(unsigned)(ip>>24),(unsigned)((ip>>16)&255),
             (unsigned)((ip>>8)&255),(unsigned)(ip&255));
}

#ifdef MUSIC_USB
// The USB page of the same panel. Shown only for a recognized DSpico, or
// while a session still holds Slot-1. In the DSi-only area, like all of USB.
#define USB_CODE __attribute__((section(".twl.text.usb"), noinline))
#define USB_DATA __attribute__((section(".twl.bss.usb")))
static bool in(int px,int py,int x,int y,int w,int h);
static app_action_t touch_wheel(const app_model_t *m,uint32_t down,uint32_t held,uint32_t up,int px,int py);
void clip_text(char *out,size_t size,const char *text);     // studio/shell.h

// The page next to the PC's sound has a sheet for its settings, and a note
// of the PC lies over either. Over Wi-Fi (pc_desk_air) the same page is the
// remote control of a PC that plays by itself: no level, tone or volume of its
// own, and every key is a letter.
enum { DESK_PLAY, DESK_SOUND, DESK_MEMO };
enum { DESK_ROWS=3, DESK_VOLUME=4, VOLUME_X=48, VOLUME_W=100 };
static struct { uint8_t page, row, shown, held; bool clock; } pc_desk USB_DATA;

USB_CODE static unsigned usb_page(void)
{
    unsigned color,saved;
    uint32_t revision;
    return pico_usb_memo(&color,&saved,&revision)?DESK_MEMO:pc_desk.page;
}

// Drawing waits when the sound of the PC runs low, for no longer than a
// fifth of a second.
USB_CODE static bool usb_waits(void)
{
    if (pico_usb_speaker() && pico_usb_state()==USB_STREAM && !pico_usb_relaxed() && pc_desk.held<12)
    {
        pc_desk.held++;
        return true;
    }
    pc_desk.held=0;
    return false;
}

USB_CODE static const char *usb_chrome(const app_model_t *m)
{
    return m->pc && pc_desk_on() && usb_page()==DESK_PLAY?"bot_play":"bot_settings";
}

// ---------------------------------------------------------------------------
// Upper screen

// The sound of the PC: 24 bands and the level of both sides, with the
// analyzer and the colours of the analyzer view.
enum { SCOPE_X=8, SCOPE_Y=126, SCOPE_W=240, SCOPE_H=59, SCOPE_BASE=SCOPE_Y+34, SCOPE_CELLS=36 };
static struct { uint8_t bars[ANALYSIS_BANDS], peaks[ANALYSIS_BANDS], level[2]; } scope_was USB_DATA;

USB_CODE static void usb_scope(bool full,bool live)
{
    static int16_t samples[2*ANALYSIS_FRAMES] __attribute__((aligned(4))) USB_DATA;
    static spectrum_t data USB_DATA;
    // Without news the bars sink. A dry or refilling queue is no silence.
    if (live && pico_usb_relaxed() && audio_peek_stereo(samples,ANALYSIS_FRAMES)) analyze_pcm(&data,samples);
    else if (live && !full) return;
    else if (!live) memset(&data,0,sizeof(data));
    const meter_color_t p=meter_palette();
    if (full)
    {
        memset(&scope_was,0,sizeof(scope_was));
        rrect(TOP,SCOPE_X,SCOPE_Y,SCOPE_W,SCOPE_H,p.bg);
        text(TOP,FONT_12,SCOPE_X+4,SCOPE_BASE,12,"L",p.ink);
        text(TOP,FONT_12,SCOPE_X+4,SCOPE_BASE+11,12,"R",p.ink);
    }
    for (int i=0;i<ANALYSIS_BANDS;i++)
    {
        // Ten cells of three rows for 60 dB.
        int x=SCOPE_X+2+i*10,old=scope_was.bars[i],was=scope_was.peaks[i];
        int now=(data.bars[i]+5)/6;
        if (now<old-1) now=old-1;
        int peak=was>now*3?was-1:now*3;
        if (!full && now==old && peak==was) continue;
        scope_was.bars[i]=(uint8_t)now;
        scope_was.peaks[i]=(uint8_t)peak;
        rect(TOP,x,SCOPE_BASE-31,8,31,p.bg);
        for (int j=1;j<=3;j++) rect(TOP,x,SCOPE_BASE-j*9-1,8,1,p.grid);
        for (int j=0;j<now;j++) rect(TOP,x,SCOPE_BASE-3-j*3,8,2,blend(p.bar,p.peak,45+j*12));
        rect(TOP,x,SCOPE_BASE-1,8,1,p.grid);
        if (peak) rect(TOP,x,SCOPE_BASE-1-peak,8,1,p.peak);
    }
    for (int c=0;c<2;c++)
    {
        int now=(data.peak[c]*SCOPE_CELLS+59)/60,old=scope_was.level[c];
        if (now<old-3) now=old-3;
        for (int i=0;i<SCOPE_CELLS;i++)
        {
            if (!full && (i<now)==(i<old)) continue;
            uint16_t lit=i<SCOPE_CELLS*4/5?p.bar:i<SCOPE_CELLS-1?p.peak:RGB(255,116,98);
            rect(TOP,SCOPE_X+18+i*6,SCOPE_BASE+3+c*11,5,5,i<now?lit:p.grid);
        }
        scope_was.level[c]=(uint8_t)now;
    }
}

// Without a song to show: a clock, and the movement of the sound below it.
USB_CODE static void usb_clock(const app_model_t *m)
{
    static const label_t days[7] = {{"일요일","Sunday"},{"월요일","Monday"},{"화요일","Tuesday"},{"수요일","Wednesday"},
                                    {"목요일","Thursday"},{"금요일","Friday"},{"토요일","Saturday"}};
    const struct tm *t=ui_clock(time(NULL));
    if (!region_ok(TOP,7))
    {
        fill(TOP,0,16,256,176,T->bg);
        invalidate(TOP);
        region_set(TOP,7,true);
    }
    draw_status(m);
    if (changed(TOP,1,hi(hi(641,t?t->tm_yday*1440+t->tm_hour*60+t->tm_min:-1),language_en)))
    {
        fill(TOP,0,16,256,SCOPE_Y-16,T->bg);
        if (gfx_chrome(TOP)==NULL) rect(TOP,8,35,240,1,T->line);
        const int digits[4]={t?t->tm_hour/10:10,t?t->tm_hour%10:10,t?t->tm_min/10:10,t?t->tm_min%10:10};
        for (int i=0;i<4;i++) if (i || digits[0]) clock_digit(41+i*40+(i>1?20:0),50,digits[i],T->text,0);
        rrect(TOP,125,68,6,6,T->text);
        rrect(TOP,125,88,6,6,T->text);
        if (t)
        {
            char line[48];
            const char *day=local_label(days[(unsigned)t->tm_wday%7]);
            if (language_en) snprintf(line,sizeof(line),"%s  %d/%d",day,t->tm_mon+1,t->tm_mday);
            else snprintf(line,sizeof(line),"%d월 %d일 %s",t->tm_mon+1,t->tm_mday,day);
            str(TOP,FONT_12,4,20,248,line,T->sub,CENTER,true);
        }
    }
    if (!pc_desk_air()) { usb_scope(changed(TOP,2,642),pico_usb_state()==USB_STREAM); return; }
    const pc_song_t *s=pc_song();
    if (!changed(TOP,2,hi(hs(643,s?s->name:""),language_en))) return;
    fill(TOP,0,SCOPE_Y,256,192-SCOPE_Y,T->bg);
    str(TOP,FONT_12,4,146,248,TX("PC에서 틀면 곡이 나와요","Play something on the PC"),T->text,CENTER,true);
    str(TOP,FONT_12,4,164,248,s?s->name:"",T->sub,CENTER,true);
}

USB_CODE static void usb_top(const app_model_t *m)
{
    const bool desk=m->pc && pc_desk_on(),clock=desk && !m->np.valid;
    if (clock!=pc_desk.clock)
    {
        pc_desk.clock=clock;
        invalidate(TOP);
    }
    if (desk) motion_clock(m);
    if (!clock) { draw_top(m); return; }
    if (diag_top) { uit_clear(TOP); diag_top=false; invalidate(TOP); }
    if (use_chrome(TOP,wall_on()?"wall_lyrics":"top_lyrics")) invalidate(TOP);
    usb_clock(m);
}

// The two lines below the progress: what is sung now and next, or where the
// sound comes from.
USB_CODE static void usb_lines(const app_model_t *m,char *l1,char *l2,size_t len)
{
    const pc_song_t *s=pc_song();
    if (!s) return;
    if (s->timed && media_lyr_ok)
    {
        const int at=lyrics_find(&media_lyr,m->np.source_ms);
        if (at>=0) clip_text(l1,len,media_lyr.lines[at].text);
        if (at+1<media_lyr.count) clip_text(l2,len,media_lyr.lines[at+1].text);
        return;
    }
    clip_text(l1,len,s->player);
    if (!pc_desk_air()) snprintf(l2,len,TX("USB  48 kHz  16비트","USB  48 kHz  16 bit"));
    else snprintf(l2,len,*s->name?"Wi-Fi  ·  %s":"Wi-Fi",s->name);
}

// ---------------------------------------------------------------------------
// The page with the large buttons

USB_CODE static void usb_tabs(const char **names,bool *shut)
{
    static const uint8_t pages[4]={0,STUDIO_DESK,STUDIO_STICKY,STUDIO_TOYS};
    names[0]=pc_desk_air()?TX("PC 리모컨","PC remote"):TX("PC 소리","PC sound");
    names[1]=TX("탁상","Desk");
    names[2]=TX("메모","Note");
    names[3]=TX("장난감","Toys");
    for (int i=1;i<4;i++) shut[i]=pico_usb_closed(pages[i])!=NULL;
}

// The keys of a theme with a wheel. It turns the volume of the PC, or the
// place in the song.
USB_CODE static void desk_wheel(const usb_view_t *u)
{
    const int active=wheel.turned?0:wheel.button;
    const bool air=pc_desk_air();
    char value[24];
    if (wheel_seek && wheel.seconds) snprintf(value,sizeof(value),"%+ds",wheel.seconds);
    else if (wheel_seek) snprintf(value,sizeof(value),"%s",TX("탐색","Seek"));
    else if (air) snprintf(value,sizeof(value),"PC");
    else if (u->muted) snprintf(value,sizeof(value),"%s",TX("무음","Mute"));
    else snprintf(value,sizeof(value),"%u%%",(unsigned)u->percent);
    if (!changed(BOT,1,hi(hi(hi(hi(hi(hs(656,value),active),air),u->sound),u->muted),language_en))) return;
    fill(BOT,0,TAB_H,256,192-TAB_H,T->bg);
    text_center(BOT,FONT_12,2,40,48,!air && u->muted?TX("소리","Sound"):TX("음소거","Mute"),!air && u->muted?T->accent:T->sub);
    text_center(BOT,FONT_12,206,40,48,air?TX("화면","View"):TX("음색","Tone"),!air && u->sound?T->accent:T->sub);
    text_center(BOT,FONT_12,2,161,50,TX("서랍","Drawer"),T->sub);
    text_center(BOT,FONT_12,204,161,50,air?TX("뒤로","Back"):TX("해제","End"),T->sub);
    text_center(BOT,FONT_12,103,102,50,value,active==5 || wheel_seek?T->accent:T->sub);
    if (active>0 && active<5)
    {
        static const uint8_t x[]={0,72,128,184,128},y[]={0,119,175,119,61};
        rect(BOT,x[active]-5,y[active],10,2,T->accent);
    }
}

USB_CODE static void desk_play(const app_model_t *m,const usb_view_t *u)
{
    const now_playing_t *np=&m->np;
    const pc_song_t *s=pc_song();
    const uint32_t pos=seek_drag?seek_ms:np->pos_ms;
    const bool can=np->valid && np->len_ms && s && (s->can & PC_CAN_SEEK);
    const bool air=pc_desk_air();
    char gaps[24]="",line[64];
    if (!air && u->errors) snprintf(gaps,sizeof(gaps),TX("끊김 %u","Gaps %u"),(unsigned)u->errors);
    uint32_t key=hi(hi(hi(hs(hs(651,np->info.tags.title),gaps),np->valid),pos/(seek_drag?100:1000)),np->len_ms/1000);
    if (changed(BOT,1,hi(hi(hi(hi(hi(key,seek_drag),can),u->state),u->sounding+air*2+(s!=NULL)*4),language_en)))
    {
        fill(BOT,0,TAB_H,256,52,T->bg);
        if (np->valid)
        {
            stext(BOT,FONT_12,12,26,*gaps?172:232,np->info.tags.title,T->text);
            str(BOT,FONT_12,188,26,56,gaps,T->sub,RIGHT,true);
            draw_seek_bar(pos,np->len_ms,click_wheel,can);
            fmt_time(line,sizeof(line),pos);
            str(BOT,FONT_12,12,58,76,line,seek_drag?T->accent_dark:T->sub,LEFT,true);
            if (np->len_ms)
            {
                line[0]='-';
                fmt_time(line+1,sizeof(line)-1,np->len_ms>pos?np->len_ms-pos:0);
                str(BOT,FONT_12,144,58,100,line,T->sub,RIGHT,true);
            }
        }
        else
        {
            const char *head=air?s?TX("PC에서 재생하는 곡이 없어요","Nothing plays on the PC"):TX("PC를 기다리는 중","Waiting for the PC"):
                             u->state==USB_READY?TX("PC 소리가 멈춤","PC sound is paused"):
                             u->sounding?TX("PC 소리 재생 중","Playing PC sound"):
                                         TX("소리를 기다리는 중","Waiting for audio");
            if (air) clip_text(line,sizeof(line),s && *s->name?s->name:"Wi-Fi");
            else snprintf(line,sizeof(line),*gaps?"%s  ·  %s":"%s",TX("48 kHz · 16비트","48 kHz · 16 bit"),gaps);
            str(BOT,FONT_12,8,27,240,head,T->text,CENTER,true);
            str(BOT,FONT_12,8,58,240,line,T->sub,CENTER,true);
        }
    }
    if (changed(BOT,2,hi(hi(652,np->state),pressed))) draw_transport(np->state==PS_PLAYING,click_wheel);
    if (air)
    {
        if (changed(BOT,3,hi(657,language_en)))
        {
            fill(BOT,0,138,256,16,T->bg);
            button(BOT,"pill48",VOLUME_X,138,48,14,false,"−");
            button(BOT,"pill48",256-VOLUME_X-48,138,48,14,false,"+");
            str(BOT,FONT_12,98,139,60,TX("PC 음량","PC vol."),T->sub,CENTER,true);
        }
    }
    else if (changed(BOT,3,hi(hi(hi(653,u->percent),u->muted),pressed==DESK_VOLUME)))
    {
        // Some themes have ornaments left and right of here.
        const int w=u->percent*VOLUME_W/100;
        fill(BOT,0,138,256,16,T->bg);
        rrect(BOT,VOLUME_X,142,VOLUME_W,6,T->line);
        if (w>3) rrect(BOT,VOLUME_X,142,w,6,u->muted?T->sub:T->accent);
        rrect(BOT,VOLUME_X-3+w,139,7,12,pressed==DESK_VOLUME?T->accent_dark:T->accent);
        snprintf(line,sizeof(line),"%u%%",(unsigned)u->percent);
        str(BOT,FONT_12,155,139,28,line,T->sub,LEFT,true);
    }
    if (changed(BOT,4,hi(hi(hi(hi(654,u->muted),u->sound),air),language_en)))
    {
        const char *const names[4]={!air && u->muted?TX("소리 A","Sound A"):TX("음소거 A","Mute A"),air?TX("화면 Y","View Y"):TX("음색","Tone"),
                                    TX("서랍 X","Drawer X"),air?TX("뒤로 B","Back B"):TX("해제 B","End B")};
        fill(BOT,0,154,256,38,T->bg);
        for (int i=0;i<4;i++) button(BOT,"btn4",8+i*61,154,58,32,!air && (i?i==1 && u->sound:u->muted),names[i]);
    }
}

USB_CODE static void desk_sound(const usb_view_t *u)
{
    static const label_t names[DESK_ROWS]={{"이퀄라이저","EQ"},{"음장","Mode"},{"지연","Delay"}};
    if (!changed(BOT,1,hi(hi(hi(hi(661,u->sound),u->quick),pc_desk.row),language_en))) return;
    const unsigned eq=USB_EQ(u->sound),tone=USB_TONE(u->sound);
    fill(BOT,0,TAB_H,256,192-TAB_H,T->bg);
    stext(BOT,FONT_12,9,30,238,TX("PC 소리에만 적용돼요","Only for the sound of the PC"),T->sub);
    for (int i=0;i<DESK_ROWS;i++)
    {
        const int y=PREF_Y+i*PREF_H(PAGE_DEVICE)+4;
        if (i==pc_desk.row) triangle(BOT,3,y+6,5,9,1,T->accent);
        stext(BOT,FONT_12,9,y+4,72,local_label(names[i]),T->text);
        if (i==2)
        {
            const char *speed[2]={TX("안정","Steady"),TX("빠름","Quick")};
            segments(BOT,PREF_X,y,pref_width(2),SET_H,speed,2,u->quick);
            continue;
        }
        const unsigned value=i?tone:eq;
        pref_button(PREF_X,y,32,!value,TX("끔","Off"));
        pref_button(PREF_X+34,y,32,false,"◀");
        pref_button(PREF_X+68,y,66,value!=0,!value?"-":i?tone_name(tone):eq_preset_name(eq));
        pref_button(PREF_X+136,y,32,false,"▶");
    }
    stext(BOT,FONT_12,9,141,238,pc_desk.row<2?"":u->quick?TX("소리가 끊기면 안정으로 바꾸세요","Choose Steady if the sound breaks up"):
          TX("빠름은 소리가 조금 일찍 나와요","Quick plays the sound a little sooner"),T->sub);
    pref_button(7,165,82,false,TX("B 뒤로","B Back"));
}

// One line of a text: whole words where there are any. Returns where the
// next one begins.
USB_CODE static const char *memo_line(const char *from,char *line,size_t len,int w)
{
    size_t n=utext_fit(FONT_12,from,w);
    const char *end=memchr(from,'\n',n);
    if (end) n=end-from;
    else if (from[n]=='\n') end=from+n;
    else if (from[n])
    {
        size_t k=n;
        while (k && from[k]!=' ') k--;
        if (k) { n=k; end=from+k; }     // the blank goes with the line
    }
    if (n>=len) n=len-1;
    memcpy(line,from,n);
    line[n]=0;
    if (end) return end+1;
    return n?from+n:from+strlen(from);
}

USB_CODE static void desk_memo(void)
{
    unsigned color,saved;
    uint32_t revision;
    const char *note=pico_usb_memo(&color,&saved,&revision);
    if (!note || !changed(BOT,1,hi(hi(671,revision),language_en))) return;
    const uint16_t paper=(uint16_t)color,ink=RGB(56,44,36),low=blend(paper,RGB(0,0,0),40);
    char line[128];
    fill(BOT,0,TAB_H,256,192-TAB_H,T->bg);
    rect(BOT,10,28,240,161,blend(T->bg,RGB(0,0,0),70));
    rect(BOT,8,26,240,161,paper);
    rect(BOT,8,26,240,4,low);
    for (int y=34;y<=164 && *note;y+=13)
    {
        note=memo_line(note,line,sizeof(line),226);
        text(BOT,FONT_12,15,y,226,line,ink);
    }
    text_center(BOT,FONT_12,8,173,240,saved==MEMO_SAVED?TX("서랍에 저장했어요","Kept in the drawer"):
                saved==MEMO_LATER?TX("연결을 끝내면 서랍에 넣어요","Goes into the drawer after the connection"):
                TX("저장하지 않은 메모예요","This note is not kept"),blend(ink,paper,90));
}

USB_CODE static void draw_desk(const app_model_t *m,const usb_view_t *u)
{
    const unsigned page=usb_page();
    if (pc_desk.shown!=page+1)
    {
        pc_desk.shown=(uint8_t)(page+1);
        invalidate(BOT);
        fill(BOT,0,TAB_H,256,192-TAB_H,T->bg);
    }
    draw_tabs(m);
    if (page==DESK_MEMO) desk_memo();
    else if (page==DESK_SOUND) desk_sound(u);
    else if (click_wheel) desk_wheel(u);
    else desk_play(m,u);
}

USB_CODE static void desk_change(int row,int step,bool off)
{
    const unsigned sound=pico_usb_view()->sound;
    unsigned eq=USB_EQ(sound),tone=USB_TONE(sound);
    pc_desk.row=(uint8_t)row;
    if (row==2)
    {
        const unsigned bits=app_usb_memory();
        app_usb_remember(step<0?bits&~USB_PREF_QUICK:bits|USB_PREF_QUICK);
        pico_usb_tune();
        return;
    }
    const unsigned count=row?TONE_COUNT:eq_preset_count+1;
    unsigned *value=row?&tone:&eq;
    *value=off?0:(*value+count+step)%count;
    app_usb_choose(eq|tone<<4);
}

USB_CODE static void desk_open(int page)
{
    seek_drag=false;
    pressed=wheel.button=0;
    app_do(ACT_STUDIO,page);
}

// To the PC: a letter over Wi-Fi, else what the cable has for it.
USB_CODE static void desk_do(action_t act,int32_t arg) { if (!pc_desk_do(act,arg)) app_do(act,arg); }

USB_CODE static void desk_keys(uint32_t down,uint32_t rep)
{
    if (!pc_desk_air()) { pico_usb_input(down,rep); return; }
    if (down&KEY_L) desk_do(ACT_PREV,0);
    if (down&KEY_R) desk_do(ACT_NEXT,0);
    if (down&KEY_START) desk_do(ACT_PLAY_PAUSE,0);
    if (down&KEY_A) desk_do(ACT_MUTE_TOGGLE,0);
    if (rep&(KEY_UP|KEY_DOWN)) desk_do(ACT_VOLUME,rep&KEY_UP?1:-1);
    if (rep&(KEY_LEFT|KEY_RIGHT)) desk_do(ACT_SEEK_REL,rep&KEY_RIGHT?10:-10);
    if (down&KEY_B) pc_desk_remote(false);
}

USB_CODE static void desk_view(const app_model_t *m)
{
    // Nothing is decoded here, and over Wi-Fi nothing is heard either.
    const int last=pc_desk_air()?3:2;
    int next=m->top_view;
    for (int i=0;i<TOP_VIEWS;i++)
    {
        next=next_top_view(&m->prefs,next);
        if (next<2 || next>last) break;
    }
    if ((next<2 || next>last) && next!=m->top_view) app_do(ACT_TOP_VIEW,next);
}

// The wheel and what lies in the corners around it. Returns the keys that a
// corner stands for.
USB_CODE static uint32_t desk_turn(const app_model_t *m,uint32_t down,uint32_t held,uint32_t up,int px,int py)
{
    const int x=px-128,y=py-108;
    if (down&KEY_TOUCH)
    {
        wheel.button=wheel.seconds=0;
        if (py<TAB_H) return 0;
        if (x*x+y*y>78*78)
        {
            if (py<71) return px<52?KEY_A:px>=204?KEY_Y:0;
            return py<144?0:px<52?KEY_X:px>=204?KEY_B:0;
        }
    }
    const pc_song_t *s=pc_song();
    const app_action_t a=touch_wheel(m,down,held,up,px,py);
    if (!s || !(s->can&PC_CAN_SEEK)) wheel_seek=false;
    if (a.act==ACT_POD_HOME) return KEY_X;
    if (a.act!=ACT_NONE) desk_do(a.act,a.arg);
    return 0;
}

void ui_pc_page(const app_model_t *m,uint32_t down,uint32_t held,uint32_t up,uint32_t rep) __attribute__((section(".twl.text.usb")));
void ui_pc_page(const app_model_t *m,uint32_t down,uint32_t held,uint32_t up,uint32_t rep)
{
    static int px,py;
    const uint32_t music=down&(KEY_L|KEY_R|KEY_START);
    const usb_view_t *u=pico_usb_view();
    const unsigned page=usb_page();
    const bool air=pc_desk_air();
    bool tap=false;
    if (held&KEY_TOUCH)
    {
        touchPosition at;
        touchRead(&at);
        px=at.px;
        py=at.py;
        tap=(down&KEY_TOUCH) && px>=0 && py>=0 && px<256 && py<192;
    }
    if (page==DESK_MEMO)
    {
        // Every touch or key puts the note away and does nothing else.
        if (tap || (down&(KEY_A|KEY_B|KEY_X|KEY_Y))) pico_usb_memo_away();
        if (music) desk_keys(music,0);
        return;
    }
    if (tap && py<TAB_H)
    {
        const int i=px/64;
        if (!i) pc_desk.page=DESK_PLAY;
        else desk_open(i==1?STUDIO_DESK:i==2?STUDIO_STICKY:STUDIO_TOYS);
        return;
    }
    if (page==DESK_PLAY && click_wheel && ((down|held|up)&KEY_TOUCH))
    {
        const uint32_t key=desk_turn(m,down&KEY_TOUCH,held&KEY_TOUCH,up&KEY_TOUCH,px,py);
        if (key==KEY_Y && !pc_desk_air()) { pc_desk.page=DESK_SOUND; return; }
        down|=key;
        tap=false;
    }
    if (down&KEY_X) { desk_open(STUDIO_HOME); return; }
    if (page==DESK_SOUND)
    {
        const int i=(py-PREF_Y)/PREF_H(PAGE_DEVICE),x=px-PREF_X;
        if ((down&KEY_B) || (tap && py>=161 && px<92)) pc_desk.page=DESK_PLAY;
        else if (tap && py>=PREF_Y && i<DESK_ROWS)
        {
            if (x<0) pc_desk.row=(uint8_t)i;
            else if (i==2) desk_change(i,x<83?-1:1,false);
            else if (x<33) desk_change(i,0,true);
            else desk_change(i,x<67?-1:1,false);
        }
        else if (rep&(KEY_UP|KEY_DOWN)) pc_desk.row=(uint8_t)((pc_desk.row+(rep&KEY_DOWN?1:DESK_ROWS-1))%DESK_ROWS);
        else if (rep&(KEY_LEFT|KEY_RIGHT)) desk_change(pc_desk.row,rep&KEY_RIGHT?1:-1,false);
        if (music) desk_keys(music,0);
        return;
    }
    if (down&KEY_Y) desk_view(m);
    if (tap)
    {
        const pc_song_t *s=pc_song();
        if (in(px,py,0,38,256,20)) seek_drag=m->np.valid && m->np.len_ms && s && (s->can&PC_CAN_SEEK);
        else if (in(px,py,12,78,64,56)) { pressed=1; desk_do(ACT_PREV,0); }
        else if (in(px,py,92,78,72,56)) { pressed=2; desk_do(ACT_PLAY_PAUSE,0); }
        else if (in(px,py,180,78,64,56)) { pressed=3; desk_do(ACT_NEXT,0); }
        else if (air && in(px,py,VOLUME_X-8,135,272-2*VOLUME_X,19)) desk_do(ACT_VOLUME,px<128?-1:1);
        else if (air && in(px,py,69,154,58,32)) desk_view(m);
        else if (!air && in(px,py,VOLUME_X-16,135,VOLUME_W+32,19)) pressed=DESK_VOLUME;
        else if (in(px,py,8,154,244,32))
        {
            const int i=(px-8)/61;
            if (i==1) pc_desk.page=DESK_SOUND;
            else if (i==2) { desk_open(STUDIO_HOME); return; }
            else down|=i?KEY_B:KEY_A;
        }
    }
    if (held&KEY_TOUCH)
    {
        const int x=px<12?0:px>244?232:px-12;
        if (seek_drag) seek_ms=(uint32_t)((uint64_t)m->np.len_ms*x/232);
        if (pressed==DESK_VOLUME) pico_usb_aim(px<VOLUME_X?0:px>VOLUME_X+VOLUME_W?100:(px-VOLUME_X)*100/VOLUME_W);
    }
    if (up&KEY_TOUCH)
    {
        if (seek_drag) desk_do(ACT_SEEK_TO,(int32_t)seek_ms);
        seek_drag=false;
        pressed=0;
    }
    if (u->muted && pressed==DESK_VOLUME && tap) down|=KEY_A;      // a hand on the volume wants to hear it
    desk_keys(down&~(uint32_t)(KEY_TOUCH|KEY_X|KEY_Y),rep);
}

// ---------------------------------------------------------------------------
// The menu and what goes wrong, in words

USB_CODE static const char *usb_note(unsigned note)
{
    static const label_t notes[] = {
        [USB_NOTE_NONE]      = {"",""},
        [USB_NOTE_NO_TRACK]  = {"먼저 곡을 재생하세요","Play a track first"},
        [USB_NOTE_VIEWER]    = {"문서·영상을 닫고 시작하세요","Close the document or video"},
        [USB_NOTE_OUTPUT]    = {"소리 출력을 넘길 수 없습니다","Audio output is busy"},
        [USB_NOTE_TOO_LARGE] = {"카트리지 곡이 너무 큽니다","Cart track too large"},
        [USB_NOTE_NO_RAM]    = {"메모리가 부족합니다","Out of memory"},
        [USB_NOTE_READ]      = {"카트리지 곡을 읽지 못했습니다","Cannot read the cart track"},
        [USB_NOTE_NO_CART]   = {"DSpico가 응답하지 않습니다","DSpico not responding"},
        [USB_NOTE_IPC]       = {"본체 응답이 없습니다","No reply from the console"},
        [USB_NOTE_CANCELLED] = {"취소했습니다","Cancelled"},
        [USB_NOTE_RELEASED]  = {"해제 완료 · 케이블을 뽑아도 됩니다","Released. Safe to unplug."}
    };
    return local_label(notes[note<=USB_NOTE_RELEASED?note:USB_NOTE_NONE]);
}

USB_CODE static void draw_usb(const app_model_t *m,const usb_view_t *u)
{
    const char *headline="",*line1="",*line2="",*line3="",*tip="",*more="";
    const char *a=NULL,*y=NULL,*b=TX("B 닫기","B Close");
    char stat[72];
    static char notes[64] USB_DATA;
    bool speaker=u->kind==USB_KIND_SPEAKER,lit=false;
    unsigned waiting,put;
    stat[0]=notes[0]=0;
    switch (u->step)
    {
    case USB_STEP_MENU:
    {
        headline=u->note?usb_note(u->note):!u->present?usb_note(USB_NOTE_NO_CART):
                 TX("USB로 PC와 소리 주고받기","PC audio over USB");
        if (u->note==USB_NOTE_TOO_LARGE)
        {
            // As much as the memory of the moment holds.
            snprintf(stat,sizeof(stat),TX("지금은 %lu.%lu MiB까지 담을 수 있습니다","Room for %lu.%lu MiB at present"),
                     (unsigned long)(u->room/1024),(unsigned long)(u->room%1024*10/1024));
            headline=stat;
        }
        // Many themes rule this panel every 28 rows. The three rows sit
        // between the lines, and the last field explains the selected one.
        static const label_t rows[2] = {
            {"DSi 소리를 PC로 보내기","Send DSi sound to the PC"},
            {"PC 소리를 DSi로 듣기","Play PC sound on the DSi"}
        };
        const char *detail[2] = {
            u->send_note?usb_note(u->send_note):
                u->ram?TX("카트리지 곡: 이 한 곡을 담아 반복","Cart track: buffered, repeats"):
                       TX("본체 SD 재생 목록을 그대로","Internal SD queue as it plays"),
            u->speaker_note?usb_note(u->speaker_note):
                TX("음악은 멈춘 자리에서 기다림","Music waits where it stopped")
        };
        for (int i=0;i<2;i++) pref_button(8,54+28*i,240,u->row==i,local_label(rows[i]));
        pref_button(8,54+28*2,240,u->row==2,
                    u->remote==USB_REMOTE_SONG?TX("리모컨과 곡 정보","Remote and song info"):
                    u->remote==USB_REMOTE_KEYS?TX("리모컨만","Remote only"):TX("리모컨 끔","Remote: off"));
        more=u->row<2?detail[u->row]:
             u->remote==USB_REMOTE_SONG?TX("PC 재생 조작 · 곡 정보는 PC 앱에서","Controls the PC. Songs need the PC app"):
             u->remote==USB_REMOTE_KEYS?TX("듣는 동안 PC 재생과 음량 조작","Controls PC playback and volume"):
                                        TX("소리만 받고 PC는 조작하지 않음","Sound only, no control of the PC");
        tip=TX("끝낼 때는 B 해제 후 케이블 분리","To end: B Release, then unplug");
        waiting=pico_usb_waiting(&put);
        if (waiting) snprintf(notes,sizeof(notes),TX("메모 %u장을 아직 서랍에 못 넣었어요","Notes not in the drawer yet: %u"),waiting);
        else if (put && u->note==USB_NOTE_RELEASED) snprintf(notes,sizeof(notes),TX("메모 %u장을 서랍에 넣었어요","Notes put into the drawer: %u"),put);
        if (*notes) { more=notes; tip=""; }
        if (u->row==2) a=TX("A 바꾸기","A Change");
        else if (!(u->row?u->speaker_note:u->send_note)) a=TX("A 시작","A Start");
        if (!pico_usb_reserved()) y="Y Wi-Fi";
        break;
    }
    case USB_STEP_LOADING:
        if (speaker)
        {
            headline=TX("장난감을 챙기는 중","Packing the toys");
            line1=TX("PC가 카트리지를 쓰는 동안에도","So that the drawer stays with you");
            line2=TX("서랍을 쓸 수 있게 담아 둬요","while the PC has the cartridge");
            tip=TX("음악은 계속 재생됩니다","Music keeps playing");
            b=TX("B 취소","B Cancel");
            break;
        }
    {
        headline=TX("카트리지 곡을 메모리에 담는 중","Buffering the cart track");
        line1=u->name;
        unsigned percent=u->size?(unsigned)((uint64_t)u->done*100/u->size):0;
        snprintf(stat,sizeof(stat),"%u%%    %lu / %lu KiB",percent,
                 (unsigned long)(u->done/1024),(unsigned long)(u->size/1024));
        line2=stat;
        rrect(BOT,13,107,230,6,T->line);
        if (percent) rect(BOT,13,107,230*percent/100,6,T->accent);
        tip=TX("음악은 계속 재생됩니다","Music keeps playing");
        b=TX("B 취소","B Cancel");
        break;
    }
    case USB_STEP_STARTING:
        headline=TX("USB 시작 중","Starting USB");
        line1=TX("잠시만 기다려 주세요","One moment");
        b=TX("B 해제","B Release");
        break;
    case USB_STEP_ENDING:
        headline=TX("USB 해제 중","Releasing USB");
        line1=TX("잠시만 기다려 주세요","One moment");
        tip=TX("끝날 때까지 케이블을 그대로","Keep the cable in until done");
        b=NULL;
        break;
    case USB_STEP_FAULT:
        headline=u->cause==USB_LOST_SPENT?TX("USB를 더 시작할 수 없습니다","No more USB starts"):
                                          TX("USB 연결이 끊겼습니다","USB session lost");
        line1=u->cause==USB_LOST_BUSY?TX("본체 타이머가 사용 중입니다","A console timer is in use"):
              u->cause==USB_LOST_SLOT?TX("카트리지가 빠졌거나 꺼졌습니다","Cartridge removed or off"):
              u->cause==USB_LOST_SPENT?TX("전원을 켠 뒤 3번 모두 썼습니다","All 3 starts since power-on used"):
              u->cause==USB_LOST_SILENT?TX("본체 응답이 없습니다","No reply from the console"):
                                        TX("카트리지가 응답하지 않았습니다","The cartridge did not answer");
        line2=u->cause==USB_LOST_BUSY?TX("B 해제 · Wi-Fi 뒤라면 앱 재실행","B Release. After Wi-Fi, relaunch"):
              u->cause==USB_LOST_SPENT?TX("케이블을 뽑고 본체 전원을 껐다 켜기","Unplug, then power off and on"):
                                      TX("A 다시 시도 · B 해제","A Retry   /   B Release");
        tip=TX("해제 전에는 카트리지 파일을 쉽니다","Cart files rest until released");
        if (u->cause!=USB_LOST_SPENT) a=TX("A 재시도","A Retry");
        b=TX("B 해제","B Release");
        break;
    case USB_STEP_DEAD:
        headline=TX("카트리지가 응답하지 않습니다","The cartridge is silent");
        line1=TX("USB 케이블을 먼저 뽑으세요","Unplug the USB cable first");
        line2=TX("본체 전원을 껐다가 다시 켜세요","Then turn the console off and on");
        waiting=pico_usb_waiting(&put);
        if (waiting) snprintf(notes,sizeof(notes),TX("메모 %u장이 아직 메모리에 있어요","Notes still in memory: %u"),waiting);
        line3=waiting?notes:TX("본체 SD 음악은 계속 됩니다","Internal SD music still plays");
        tip=TX("그때까지 카트리지 파일을 쉽니다","Cart files rest until then");
        a=TX("A 다시 확인","A Check again");
        break;
    default:
        b=TX("B 해제","B Release");
        switch (u->state)
        {
        case USB_HOST:
            headline=TX("PC가 장치를 확인하는 중","The PC is reading the device");
            line1=TX("잠시만 기다려 주세요","One moment");
            break;
        case USB_REPLUG:
            headline=TX("PC에 다시 연결하는 중","Reconnecting to the PC");
            snprintf(stat,sizeof(stat),TX("자동 재시도 %u / 3","Automatic retry %u of 3"),(unsigned)u->replugs);
            line1=stat;
            break;
        case USB_READY:
            headline=TX("PC와 연결됨","Connected to the PC");
            line1=speaker?TX("PC 소리 출력을 이 장치로 선택","Select this device as PC output"):
                          TX("PC에서 USB 모니터를 켜세요","Start the USB monitor on the PC");
            line2=speaker?"DSi Music Speaker":"DSi Music USB Audio Lab";
            break;
        case USB_IDLE:
            headline=TX("소리를 기다리는 중","Waiting for audio");
            line1=speaker?TX("PC에서 소리를 재생하세요","Play something on the PC"):
                          TX("PC에서 USB 모니터를 켜세요","Start the USB monitor on the PC");
            line2=speaker?"DSi Music Speaker":"DSi Music USB Audio Lab";
            break;
        case USB_STREAM:
            headline=speaker?TX("PC 소리 재생 중","Playing PC sound"):TX("PC로 보내는 중","Sending to the PC");
            snprintf(stat,sizeof(stat),TX("48 kHz · 16비트 · 끊김 %u","48 kHz   /   16 bit   /   gaps %u"),
                     (unsigned)u->errors);
            line1=stat;
            if (!speaker) line2=u->quiet?TX("소리는 PC에서만 납니다","Only the PC plays"):
                                         TX("본체와 PC에서 함께 재생","The console plays along");
            break;
        case USB_SLEEP:
            headline=TX("PC 절전 또는 케이블 분리","PC asleep or cable out");
            line1=TX("다시 연결하면 이어집니다","Reconnect to continue");
            if (u->rouse) line2=TX("START로 PC 깨우기","START wakes the PC");
            break;
        default:
            if (u->replugs>=3)
            {
                headline=TX("PC가 인식하지 못했습니다","The PC did not recognize it");
                line1=TX("케이블을 뽑았다 다시 꽂으세요","Unplug and plug the cable again");
                line2=TX("다른 USB 단자 · 데이터 케이블","Another port   /   a data cable");
            }
            else
            {
                headline=TX("PC 연결을 기다리는 중","Waiting for the PC");
                line1=TX("DSpico의 USB 단자를 PC에 연결","Plug the DSpico into the PC");
                line2=TX("데이터 케이블이 필요합니다","A data cable is required");
            }
            break;
        }
        if (speaker)
        {
            static char volume[48];
            snprintf(volume,sizeof(volume),u->muted?TX("음소거","Muted"):TX("음량 %u%%","Volume %u%%"),(unsigned)u->percent);
            line3=volume;
            tip=TX("상하 음량 · A 음소거","Up/down volume   /   A mute");
            if (u->ready)
            {
                more=TX("L/R 이전·다음 · START 재생·멈춤","L/R skip   /   START play or pause");
                tip=u->knob?TX("상하·볼륨 버튼 PC 음량 · A 음소거","Up/down, volume keys: PC   /   A mute"):
                            TX("상하 PC 음량 · A 음소거","Up/down PC volume   /   A mute");
            }
            a=u->muted?TX("A 소리","A Unmute"):TX("A 음소거","A Mute");
        }
        else
        {
            line3=u->name;
            tip=u->ram?TX("상하 음량 · 좌우 10초","Up/down volume   /   Left/right 10 s"):
                       TX("상하 음량 · 좌우 10초 · L/R 곡","Volume   /   Seek 10 s   /   L/R skip");
            a=m->np.state==PS_PLAYING?TX("A 멈춤","A Pause"):TX("A 재생","A Play");
            y=TX("Y 본체 소리","Y Console");
            lit=!u->quiet;
        }
        break;
    }
    bool menu=u->step==USB_STEP_MENU;
    text_center(BOT,FONT_12,5,menu?30:31,246,headline,T->text);
    if (!menu)
    {
        text_center(BOT,FONT_12,8,61,240,line1,T->text);
        text_center(BOT,FONT_12,7,82,242,line2,T->text);
    }
    if (!menu && u->step!=USB_STEP_LOADING) text_center(BOT,FONT_12,5,111,246,line3,T->text);
    if (m->locked) { tip=TX("버튼 잠금","Keys locked"); more=""; }
    text_center(BOT,FONT_12,5,134,246,more,menu && !a?T->text:T->sub);
    text_center(BOT,FONT_12,5,more[0]?147:140,246,tip,T->sub);
    if (b) pref_button(5,164,76,false,b);
    if (y) pref_button(89,164,76,lit,y);
    if (a) pref_button(173,164,78,true,a);
}
#endif

static void draw_pc(const app_model_t *m)
{
    static const label_t states[] = {
        [PC_READY]     = {"PC와 파일 주고받기","Files & remote control"},
        [PC_STARTING]  = {"무선 장치 준비 중","Starting Wi-Fi"},
        [PC_SEARCH]    = {"저장한 WPA2 망 찾는 중","Finding saved WPA2 networks"},
        [PC_SELECT]    = {"연결할 Wi-Fi 선택","Choose a saved network"},
        [PC_JOIN]      = {"공유기 인증 중","Joining access point"},
        [PC_DHCP]      = {"IP 주소 받는 중","Getting an IP address"},
        [PC_DISCOVER]  = {"등록된 PC 찾는 중","Finding your PC"},
        [PC_MANUAL]    = {"PC 주소 입력","Enter PC address"},
        [PC_CALL]      = {"PC에 연결 중","Connecting to PC"},
        [PC_TLS]       = {"PC 인증서 확인 중","Checking PC certificate"},
        [PC_SIGNIN]    = {"카드 확인 중","Checking card"},
        [PC_LIVE]      = {"PC와 연결됨","Connected to PC"},
        [PC_ENDING]    = {"무선 연결 종료 중","Disconnecting"},
        [PC_NO_CARD]   = {"카드 등록 정보 없음","Card pairing missing"},
        [PC_NO_RADIO]  = {"무선 장치 시작 실패","Wi-Fi startup failed"},
        [PC_NO_SAVED]  = {"등록된 Wi-Fi가 없습니다","No saved networks"},
        [PC_NO_AP]     = {"저장한 WPA2 망이 없습니다","No saved WPA2 network in range"},
        [PC_NO_JOIN]   = {"공유기 인증 실패","Could not join access point"},
        [PC_NO_IP]     = {"IP 주소를 받지 못했습니다","No IPv4 address"},
        [PC_NO_LAN]    = {"사설 네트워크가 필요합니다","Private LAN required"},
        [PC_NO_SERVER] = {"PC를 찾지 못했습니다","PC not found"},
        [PC_NO_TCP]    = {"PC에 접속할 수 없습니다","PC unreachable"},
        [PC_NO_TLS]    = {"PC 인증서 확인 실패","PC verification failed"},
        [PC_NO_TOKEN]  = {"카드 인증 실패","Card verification failed"},
        [PC_NO_SEED]   = {"카드에 기록할 수 없습니다","Cannot update card seed"},
        [PC_CLOSED]    = {"PC 연결이 끝났습니다","Connection ended"},
        [PC_NO_RAM]    = {"여유 메모리가 부족합니다","Out of memory"},
        [PC_IDLE]      = {"5분간 사용하지 않아 종료","Offline after 5 min idle"},
        [PC_USB]       = {"USB 연결","USB link"}
    };
    const pc_view *v=pc_status();
    unsigned p=v->phase;
    // The song the PC left, while the panel has room for it.
    const resume_t *left=p==PC_LIVE && !v->transfer?resume_offer():NULL;
    const char *left_line=p==PC_LIVE && !v->transfer?resume_line():NULL;
    uint32_t hash=hi(hi(hi(hi(510,v->revision),m->locked),m->np.state),p);
    if (left_line) hash=hs(hs(hash,left_line),left?left->title:"");
#ifdef MUSIC_USB
    // The USB page repaints on its own revisions, and the Wi-Fi page when
    // a DSpico comes or goes (the Y button).
    const usb_view_t *usb=pico_usb_view();
    bool usb_offered=pico_usb_present();
    hash=hi(hi(hash,p==PC_USB?usb->revision:0),usb_offered);
    const bool song=pc_desk_offered();
    hash=hi(hash,song);
#endif
#ifdef MUSIC_USB
    if (m->pc && pc_desk_on()) { draw_desk(m,usb); return; }
    if (pc_desk.shown) { pc_desk.shown=0; pc_desk.page=DESK_PLAY; invalidate(BOT); }
#endif
    if (!changed(BOT,0,hs(hash,v->ssid))) return;
    fill(BOT,0,0,256,192,T->bg);
    if (!put_wide(BOT,"tab_on",0,0,168)) rect(BOT,0,0,168,TAB_H,T->accent);
    str(BOT,FONT_12,0,5,168,p==PC_USB?"USB  /  PC Link":"Wi-Fi  /  PC Link",T->tab_on_text,CENTER,false);
    pref_button(170,1,81,p==PC_LIVE,p==PC_USB?"DSpico":p==PC_LIVE?"TLS 1.2":"WPA2");
#ifdef MUSIC_USB
    if (p==PC_USB) { draw_usb(m,usb); return; }
#endif
    const char *headline=local_label(states[p]);
    const char *a=NULL,*y=NULL,*line1="",*line2="",*line3="",*tip="";
    char here[40],there[40],progress[72],choice[42];
    char ip[20];
    pc_ip_text(ip,sizeof(ip),v->ip);
    snprintf(here,sizeof(here),"DSi   %s",ip);
    pc_ip_text(ip,sizeof(ip),v->peer);
    snprintf(there,sizeof(there),"PC    %s",ip);
    if (p==PC_READY || p>=PC_NO_CARD)
    {
#ifdef MUSIC_USB
        if (usb_offered) y="Y USB";
#endif
        a=p==PC_READY?TX("A 연결","A Connect"):TX("A 재시도","A Retry");
        line1=TX("본체 설정에서 WPS 버튼 등록","Register WPS in System Settings");
        line2=TX("고급 설정 4~6 · WPA2-AES","Advanced 4-6   /   WPA2-AES");
        line3=TX("PC에서 연결 대기를 켜세요","Start listening on the PC");
        tip=TX("같은 공유기 · 2.4 GHz","Same router   /   2.4 GHz");
        if (p==PC_NO_CARD || p==PC_NO_TLS || p==PC_NO_TOKEN || p==PC_NO_SEED)
        {
            line1=TX("카드를 PC에서 확인해 주세요","Check the card on the PC");
            line2="DSi-Music.exe";
            line3=TX("연결 탭에서 SD 카드 등록","Pair the SD in Connection");
            tip=TX("등록한 Windows 계정으로 실행","Use the same Windows account");
        }
        else if (p==PC_NO_SERVER || p==PC_NO_TCP || p==PC_NO_LAN || p==PC_CLOSED || p==PC_IDLE)
        {
            line1=TX("PC와 같은 사설망에 연결하세요","Join the same private LAN");
            line2=TX("PC 연결 대기와 방화벽 확인","Check PC listener and firewall");
            line3=TX("자동 검색 중 Y로 주소 입력","Press Y during PC search");
            tip=v->ip?here:"TCP 47731";
        }
        else if (p==PC_NO_JOIN || p==PC_NO_IP || p==PC_NO_RADIO)
        {
            line1=TX("본체 무선 설정을 확인하세요","Check wireless settings");
            line2=TX("WPA2 전용 · AES · 2.4 GHz","WPA2 only   /   AES   /   2.4 GHz");
            line3=TX("본체에서 연결 시험 후 재시도","Test the connection and retry");
            tip=v->ssid;
        }
    }
    else if (p==PC_MANUAL)
    {
        for (unsigned i=0;i<4;i++)
        {
            char number[8];
            snprintf(number,sizeof(number),"%u",(unsigned)((v->peer>>(24-i*8))&255));
            pref_button(5+63*i,66,56,i==v->octet,number);
        }
        line3=TX("좌우 선택 · 상하 조절 · L/R 10씩","Left/right · Up/down · L/R 10");
        tip=v->invalid_ip?TX("같은 사설망의 IP만 가능","Enter a local PC address"):here;
        if (!v->invalid_ip) a=TX("A 접속","A Join");
        y=TX("Y 자동","Y Find");
    }
    else if (p==PC_SELECT)
    {
        line1=v->ssid;
        snprintf(choice,sizeof(choice),"<   %u  /  %u   >",v->choice+1,v->choices);
        line2=choice;
        line3=TX("좌우로 네트워크 선택","Choose with left and right");
        tip=TX("본체에 등록한 망만 표시","Saved networks only");
        a=TX("A 선택","A Join");
    }
    else if (p==PC_LIVE && (v->transfer || v->result>=0))
    {
        headline=v->transfer?(v->receiving?TX("PC에서 받는 중","Receiving from PC"):TX("PC로 보내는 중","Sending to PC")):
                 v->result==LINK_OK?TX("전송 완료","Complete"):
                 v->result==LINK_STOP?TX("전송 취소","Cancelled"):TX("전송 실패","Transfer failed");
        line1=v->filename;
        unsigned percent=v->size?(unsigned)((uint64_t)v->done*100/v->size):v->transfer?0:100;
        snprintf(progress,sizeof(progress),"%u%%    %lu / %lu KiB    %lu KiB/s",percent,
                 (unsigned long)(v->done/1024),(unsigned long)(v->size/1024),(unsigned long)(v->rate/1024));
        line2=progress;
        rrect(BOT,13,107,230,6,T->line);
        if (percent) rect(BOT,13,107,230*percent/100,6,T->accent);
        tip=v->transfer?TX("전송 중에는 음악을 잠시 멈춥니다","Music pauses while transferring"):
            v->result==LINK_OK?(v->receiving?"SHA-256   /   OK":TX("PC에서 저장 결과 확인","Check the saved file on PC")):
            v->result==LINK_STOP?there:
            TX("PC에서 자세한 내용 확인","See PC for details");
        a=v->transfer?TX("A 취소","A Cancel"):TX("A 재생","A Play");
    }
    else
    {
        line1=v->ssid;
        line2=v->ip?here:TX("저장된 보안 연결만 사용","Saved WPA2 settings only");
        if (p==PC_DISCOVER)
        {
            line3=TX("PC에서 연결 대기를 켜세요","Start listening on the PC");
            y=TX("Y 주소","Y IP");
            tip=TX("Y로 PC 주소 직접 입력","Press Y to enter PC address");
        }
        else if (v->ip)
        {
            line3=there;
            if (p==PC_LIVE)
            {
                tip=TX("PC에서 전송 · L/R 곡 이동","Send on PC · L/R skip");
                a=TX("A 재생","A Play");
            }
        }
    }
    if (left_line)
    {
        // In place of the addresses, which the page showed on its way here.
        if (left && v->result<0) { line2=left_line; line3=left->title; }
        else tip=left_line;
        if (left) y=TX("Y 이어 듣기","Y Go on");
    }
    text_center(BOT,FONT_12,5,34,246,headline,T->text);
    text_center(BOT,FONT_12,8,61,240,line1,T->text);
    text_center(BOT,FONT_12,7,82,242,line2,T->text);
    text_center(BOT,FONT_12,5,103,246,line3,T->text);
#ifdef MUSIC_USB
    if (song && v->result<0 && !m->locked) pref_button(PC_REMOTE_X,PC_REMOTE_Y,PC_REMOTE_W,true,TX("X PC 리모컨","X PC remote"));
    else
#endif
    text_center(BOT,FONT_12,5,134,246,m->locked?TX("버튼 잠금","Keys locked"):tip,T->sub);
    pref_button(5,164,76,false,TX("B 닫기","B Close"));
    if (y) pref_button(89,164,76,false,y);
    if (a) pref_button(173,164,78,true,p==PC_LIVE && !v->transfer && m->np.state==PS_PLAYING?
                       TX("A 멈춤","A Pause"):a);
}
