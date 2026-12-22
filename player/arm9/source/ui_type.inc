// Fold-out keyboard, rendered directly into the existing 256 x 192 surfaces.
// Only the input line and the previous/new key need to change while typing.
#include "keycaps.h"

static uint16_t type_ink(uint16_t face)
{
    // A few downloaded skins have white button labels on a pale highlight.
    int y = 3*(face & 31) + 6*((face>>5)&31) + ((face>>10)&31);
    return y >= 164 ? RGB(15,21,33) : RGB(255,255,255);
}

// 13 x 11 LCD symbols for the keyboard's top strip. One row per halfword.
static void type_stamp(int x, int y, uint16_t c)
{
    static const uint16_t stamp[][11] = {
        [GLASS]       ={0x0000,0x03f8,0x071c,0x0aaa,0x1fff,0x088a,0x0514,0x0228,0x0150,0x00e0,0x0040},
        [SCANNER]     ={0x0000,0x1c07,0x1001,0x02b4,0x02b4,0x1fff,0x02b4,0x02b4,0x1001,0x1c07,0x0000},
        [WAVE]        ={0x0000,0x0080,0x0080,0x0140,0x0148,0x1e29,0x002a,0x0014,0x0010,0x0000,0x0000},
        [REELS]       ={0x0000,0x0ffe,0x1001,0x171d,0x1515,0x171d,0x1001,0x13f9,0x1405,0x0ffe,0x0000},
        [WATER]       ={0x0040,0x00e0,0x00e0,0x01f0,0x03f8,0x02f8,0x05fc,0x05fc,0x02f8,0x03f8,0x00e0},
        [LCD]         ={0x0000,0x1fff,0x1001,0x17fd,0x1445,0x1445,0x1445,0x17fd,0x1001,0x1fff,0x0000},
        [HEART]       ={0x0000,0x070e,0x0f9f,0x19ff,0x1bff,0x1fff,0x0ffe,0x07fc,0x03f8,0x01f0,0x00e0},
        [PIXEL]       ={0x0000,0x0410,0x0220,0x07f0,0x0ff8,0x1bbd,0x1ffd,0x15d5,0x0404,0x0a0a,0x0000},
        [RADIO]       ={0x0002,0x001c,0x00e0,0x0700,0x1fff,0x1001,0x17b9,0x16a1,0x17b9,0x1001,0x1fff},
        [TILES]       ={0x0000,0x0f7e,0x0f7e,0x0f7e,0x0f7e,0x0000,0x0f7e,0x0f7e,0x0f7e,0x0f7e,0x0000},
        [SONAR]       ={0x01f0,0x060c,0x0802,0x09ca,0x1225,0x1261,0x1221,0x09c2,0x0802,0x060c,0x01f0},
        [DOTS]        ={0x0000,0x00e0,0x00e0,0x0eee,0x0eee,0x0040,0x0eee,0x0eee,0x00e0,0x00e0,0x0000},
        [CONSOLE]     ={0x0444,0x0444,0x0e44,0x0e44,0x0444,0x044e,0x044e,0x0444,0x04e4,0x04e4,0x0444},
        [GLIDER]      ={0x0001,0x000f,0x007e,0x03ea,0x1fd4,0x07b4,0x0178,0x0178,0x00a8,0x0084,0x0000},
        [SIGNAL_BARS] ={0x0003,0x0003,0x0003,0x001b,0x001b,0x001b,0x00db,0x00db,0x00db,0x06db,0x06db},
        [BEACH_WAVE]  ={0x0000,0x00c0,0x00c0,0x0700,0x0886,0x0886,0x0700,0x0000,0x0e38,0x11c7,0x0000},
        [ORBIT_DIAL]  ={0x01f0,0x020a,0x0406,0x080a,0x0812,0x0832,0x0862,0x0882,0x0504,0x0608,0x09f0},
    };
    for (int r=0;r<11;r++)
    {
        unsigned v=stamp[motif][r];
        for (int i=0; i<13 && v; i++, v>>=1)
            if (v&1) rect(BOT,x+12-i,y+r,1,1,c);
    }
}

static void type_banner(const app_model_t *m)
{
    const library_view_t *v=m->library;
    uint16_t edge=blend(T->button,T->text,65);
    rect(BOT,0,0,256,CAP_HEADER,T->button);
    rect(BOT,0,0,256,1,blend(T->button,RGB(255,255,255),70));
    rect(BOT,0,21,256,1,edge);
    rect(BOT,CAP_BACK_WIDTH,3,1,15,edge);
    for (int i=0; i<5; i++) rect(BOT,5+i,10-i,1,1+i*2,T->accent);
    text_center(BOT,FONT_12,11,5,41,TX("뒤로","Back"),T->text);
    type_stamp(64,5,T->accent);
    text(BOT,FONT_12,83,5,116,v->naming ? TX("재생목록 이름","Playlist name") :
                                      TX("보관함 검색","Find music"),T->text);
    const char *name=v->keyboard==KBD_KO ? TX("한글","KO") :
                     v->keyboard==KBD_SYMBOL ? "#+=" : v->shifted ? "ABC" : "abc";
    // A recessed language indicator, like the small status window on a
    // phone keypad. Preserve clean, square edges for the tile-style skin.
    const uint16_t high=blend(T->button,RGB(255,255,255),145);
    const uint16_t low=blend(T->accent,RGB(0,0,0),103);
    if (motif==TILES) rect(BOT,205,2,47,17,low);
    else rrect(BOT,205,2,47,17,low);
    rect(BOT,207,18,43,1,high);
    rect(BOT,206,3,45,15,T->accent);
    rect(BOT,207,3,43,1,blend(low,T->accent,80));
    rect(BOT,207,17,43,1,blend(T->accent,high,61));
    text_center(BOT,FONT_12,207,5,43,name,type_ink(T->accent));
}

// A shared silhouette avoids a 17 x 45 image atlas. Corners are defined on
// the native pixel grid, even on the smaller number keys.
static void type_shape(int x, int y, int w, int h, uint16_t c)
{
    switch (motif)
    {
    case TILES: case SCANNER: case REELS: case CONSOLE: case LCD:
        rect(BOT,x,y,w,h,c);
        break;
    case PIXEL:
        rect(BOT,x+3,y,w-6,h,c);
        rect(BOT,x,y+3,w,h-6,c);
        break;
    case ORBIT_DIAL: case SIGNAL_BARS: case WATER: case HEART: case BEACH_WAVE:
        rect(BOT,x+5,y,w-10,h,c);
        rect(BOT,x+3,y+1,w-6,h-2,c);
        rect(BOT,x+1,y+3,w-2,h-6,c);
        rect(BOT,x,y+5,w,h-10,c);
        break;
    case GLIDER: case WAVE:
        rect(BOT,x+4,y,w-4,h-4,c);
        rect(BOT,x,y+4,w-4,h-4,c);
        for (int i=1;i<4;i++)
        {
            rect(BOT,x+4-i,y+i,i,1,c);
            rect(BOT,x+w-4,y+h-i-1,i,1,c);
        }
        break;
    default:
        rrect(BOT,x,y,w,h,c);
    }
}

static void type_key(int id, const library_view_t *v)
{
    const keycap_box_t box=keycap_box(id);
    const int x=box.x+1,y=box.y+1,w=box.w-2,h=box.h-2;
    bool focus=id==v->key, active=id==CAP_SHIFT && v->shifted;
    bool control=id==CAP_SHIFT || id>=CAP_DEL;
    bool mark=focus || active || id==CAP_OK;
    uint16_t cap=mark ? T->accent : control ? T->button : id<10 ? blend(T->panel,T->button,152) : T->panel;
    uint16_t line=blend(T->line,T->text,88), rim=focus ? T->text : mark ? T->accent : line;
    uint16_t light=blend(cap,RGB(255,255,255),79), shade=blend(cap,RGB(0,0,0),66);
    uint16_t label=mark ? type_ink(cap) : T->text;
    type_shape(x,y,w,h,rim);
    type_shape(x+1,y+1,w-2,h-2,cap);
    // Keep the centre clear for a full 16 px Hangul syllable.
    switch (motif)
    {
    case GLASS:
        rect(BOT,x+1,y+2,w-2,h/2-2,blend(cap,light,145));
        rect(BOT,x+3,y+1,w-6,1,light);
        rect(BOT,x+3,y+h-2,w-6,1,shade);
        break;
    case SCANNER:
        rect(BOT,x+1,y+1,w-2,1,blend(light,cap,114));
        rect(BOT,x+1,y+h-3,w-2,2,shade);
        if (control) rect(BOT,x+3,y+2,6,2,mark ? label : T->accent);
        break;
    case WAVE:
        rect(BOT,x+1,y+5,1,h-7,blend(cap,T->accent,107));
        rect(BOT,x+w-2,y+2,1,h-7,blend(cap,T->accent,107));
        break;
    case REELS:
        rect(BOT,x+1,y+1,w-2,2,light);
        rect(BOT,x+1,y+h-4,w-2,3,shade);
        rect(BOT,x+1,y+h-3,w-2,1,cap);
        break;
    case WATER:
        rect(BOT,x+5,y+2,w-10,2,light);
        rect(BOT,x+5,y+h-3,w-10,2,blend(cap,T->accent,50));
        rect(BOT,x+3,y+4,2,2,light);
        break;
    case LCD:
        rect(BOT,x+1,y+1,1,h-2,shade);
        rect(BOT,x+1,y+1,w-2,1,shade);
        rect(BOT,x+2,y+h-2,w-3,1,light);
        break;
    case HEART:
        rect(BOT,x+3,y+3,w-6,h/2-3,blend(cap,light,130));
        rect(BOT,x+6,y+1,w-12,1,light);
        rect(BOT,x+5,y+h-3,w-10,2,blend(cap,T->accent,64));
        rect(BOT,x+3,y+4,2,2,RGB(255,255,255));
        break;
    case PIXEL:
        rect(BOT,x+4,y+1,w-8,2,light);
        rect(BOT,x+3,y+h-4,w-6,3,mark ? shade : blend(T->button,T->accent,92));
        rect(BOT,x+w-3,y+4,2,h-8,shade);
        break;
    case RADIO:
        rect(BOT,x+2,y+h-3,w-4,2,shade);
        for (int i=0;i<3;i++) rect(BOT,x+w/2-4+3*i,y+2,2,1,control ? T->accent : line);
        break;
    case TILES:
        rect(BOT,x,y,w,h,cap);
        rect(BOT,x,y+h-2,w,2,mark ? shade : blend(T->line,T->text,36));
        if (control) rect(BOT,x,y,3,h-2,mark ? light : T->accent);
        break;
    case SONAR:
        rect(BOT,x+4,y,w-8,1,mark ? T->accent : T->line);
        rect(BOT,x+4,y+h-1,w-8,1,mark ? T->accent : T->line);
        if (control) rect(BOT,x+2,y+2,2,2,mark ? label : T->accent);
        break;
    case DOTS:
        if (!mark)
        {
            static const uint16_t candy[]={RGB(255,113,106),RGB(0,147,150),RGB(245,169,30)};
            rect(BOT,x+3,y+h-3,w-6,2,candy[id%3]);
        }
        break;
    case CONSOLE:
        rect(BOT,x+1,y+1,w-2,1,light);
        rect(BOT,x+1,y+h-4,w-2,3,shade);
        if (control) rect(BOT,x+w/2-5,y+3,10,2,mark ? shade : T->accent);
        break;
    case GLIDER:
        rect(BOT,x+5,y+1,w-6,1,light);
        rect(BOT,x+1,y+h-3,w-6,2,blend(cap,T->accent,83));
        rect(BOT,x+w-3,y+2,2,6,blend(cap,T->accent,80));
        break;
    case SIGNAL_BARS:
        rect(BOT,x+5,y+2,w-10,2,light);
        rect(BOT,x+3,y+h-5,w-6,2,blend(shade,cap,132));
        rect(BOT,x+5,y+h-3,w-10,2,shade);
        rect(BOT,x+6,y+h-2,w-12,1,light);
        break;
    case BEACH_WAVE:
        rect(BOT,x+6,y+h-3,w-12,2,mark ? shade : RGB(59,193,181));
        rect(BOT,x+3,y+4,3,2,mark ? light : RGB(253,204,56));
        break;
    case ORBIT_DIAL:
        rect(BOT,x+5,y+1,w-10,1,light);
        rect(BOT,x+4,y+h-4,w-8,2,shade);
        rect(BOT,x+6,y+h-2,w-12,1,mark ? shade : blend(cap,T->accent,100));
        break;
    }
    int cx=x+w/2,cy=y+h/2-(motif==REELS || motif==PIXEL || motif==SIGNAL_BARS);
    if (focus)
    {
        rect(BOT,cx-3,y+h-3,7,1,label);
        rect(BOT,cx-1,y+h-4,3,1,label);
    }
    if (id==CAP_SHIFT)
    {
        for (int i=0;i<7;i++) rect(BOT,cx-i,cy-6+i,2*i+1,1,label);
        rect(BOT,cx-3,cy,7,5,label);
    }
    else if (id==CAP_DEL)
    {
        for (int i=0;i<6;i++) rect(BOT,cx-9+i,cy-i,1,1+2*i,label);
        rect(BOT,cx-4,cy-5,13,11,label);
        for (int i=-3;i<=3;i++)
        {
            rect(BOT,cx+2+i,cy+i,1,1,cap);
            rect(BOT,cx+2-i,cy+i,1,1,cap);
        }
    }
    else if (id==CAP_LEFT || id==CAP_RIGHT)
    {
        int sign=id==CAP_RIGHT ? 1 : -1;
        for (int i=0;i<6;i++) rect(BOT,cx+(3-i)*sign,cy-i,1,2*i+1,label);
    }
    else
    {
        const char *glyph=keycap_glyph(v->keyboard,v->shifted,id);
        if (id==CAP_LANGUAGE) glyph=v->keyboard==KBD_KO ? "ABC" : TX("한글","KO");
        if (id==CAP_SYMBOL) glyph=v->keyboard==KBD_SYMBOL ? TX("복귀","abc") : "#+=";
        if (id==CAP_SPACE) glyph=TX("띄어쓰기","Space");
        if (id==CAP_OK) glyph=v->naming ? TX("저장","Save") : TX("검색","Find");
        bool big=!control && id>=10;
        text_center(BOT,big ? FONT_16 : FONT_12,x+1,cy-(big ? 8 : 6),w-2,glyph,label);
    }
    if ((id==23 || id==26) && v->keyboard!=KBD_SYMBOL && !focus)
        rect(BOT,cx-2,y+h-3,5,1,blend(cap,label,132));
}

// Keep a complete UTF-8 glyph on each boundary. The composing syllable is
// underlined, the insertion point stays visible even at the end of the buffer.
static void type_input(const library_view_t *v)
{
    const int x=31,w=207;
    rect(BOT,0,CAP_HEADER,256,CAP_INPUT_BOTTOM-CAP_HEADER,T->bg);
    rrect(BOT,4,25,248,25,blend(T->line,T->text,94));
    rrect(BOT,5,26,246,23,T->panel);
    if (v->naming)
    {
        for (int i=0;i<10;i++) rect(BOT,12+i,40-i,3,3,T->accent);
        rect(BOT,11,43,12,1,T->sub);
    }
    else
    {
        rrect(BOT,10,30,11,11,T->accent);
        rrect(BOT,12,32,7,7,T->panel);
        for (int i=0;i<5;i++) rect(BOT,18+i,39+i,3,2,T->accent);
    }

    char before[sizeof(v->query)];
    size_t n=strlen(v->query),caret=(size_t)v->caret;
    if (caret>n) caret=n;
    while (caret>0 && ((uint8_t)v->query[caret]&0xc0)==0x80) --caret;
    memcpy(before,v->query,caret);
    before[caret]=0;
    int obscured=utext_width_font(FONT_16,before)-(w-5);
    int first=obscured<=0 ? 0 : utext_fit(FONT_16,before,obscured);
    if (obscured>0)
    {
        // Start at the first character whose leading edge is in the window.
        while (before[first] && utext_width_font(FONT_16,before+first)>w-5)
        {
            first++;
            while (((uint8_t)before[first]&0xc0)==0x80) first++;
        }
        for (int i=0;i<3;i++) rect(BOT,x-5+i,37-i,1,1+2*i,T->sub);
    }
    const int width=utext_width_font(FONT_16,before+first);
    text(BOT,FONT_16,x,29,width,before+first,T->text);
    if (!n)
        text(BOT,FONT_12,x+6,32,w-6,v->naming ? TX("비우면 자동으로 이름 지정","Leave empty for auto name") :
             TX("초성 · 제목 · 가수 · 앨범","Title, artist or album"),T->sub);
    if (caret<n)
    {
        const int room=w-width-4;
        text(BOT,FONT_16,x+width+4,29,room,v->query+caret,T->text);
        if (utext_width_font(FONT_16,v->query+caret)>room)
            for (int i=0;i<3;i++) rect(BOT,x+w+5-i,37-i,1,1+2*i,T->sub);
    }
    rect(BOT,x+width+1,29,2,16,T->accent);
    if (v->composing && caret)
    {
        int last=(int)caret-1;
        while (last>0 && ((uint8_t)before[last]&0xc0)==0x80) --last;
        int under=utext_width_font(FONT_16,before+last);
        rect(BOT,x+width-under,46,under,1,T->accent);
    }
}

static void type_deck(const app_model_t *m)
{
    const library_view_t *v=m->library;
    const uint32_t style=hi(hi(hi(hi(733,motif),v->keyboard),v->shifted),v->naming);
    const bool full=changed(BOT,1,style);
    uint32_t edit=hi(hi(hi(913,v->caret),v->composing),v->naming);
    if (changed(BOT,8,hs(edit,v->query)) || full) type_input(v);
    // Repainting two entire rows for a focus move could run into scanout.
    // Cap outlines never overlap. A page or skin change invalidates the deck.
    static int previous=-1;
    if (full)
    {
        rect(BOT,0,CAP_INPUT_BOTTOM,256,192-CAP_INPUT_BOTTOM,T->bg);
        for (int i=0;i<CAP_COUNT;i++) type_key(i,v);
    }
    else if (previous!=v->key)
    {
        if ((unsigned)previous<CAP_COUNT) type_key(previous,v);
        if ((unsigned)v->key<CAP_COUNT) type_key(v->key,v);
    }
    previous=v->key;
}

// Compose one 16-pixel strip before showing it on the upper LCD. The
// reader and video controls are never visible while the keyboard is open.
// Clipping also keeps taller user fonts within the shared scratch space.
static void type_line(int x, int y, int w, int font, const char *label,
                      uint16_t ink, uint16_t paper, int align, int number)
{
    gfx_surface_t row={.px=strip};
    gfx_bind(TOP,&row);
    gfx_clip(x,0,w,16);
    rect(TOP,x,0,w,16,paper);
    if (number)
    {
        char mark[]={'0',(char)('0'+number),0};
        text(TOP,FONT_12,x+1,2,19,mark,T->accent);
        text(TOP,FONT_12,x+22,2,w-25,label,ink);
    }
    else str(TOP,font,x,font==FONT_16 ? 0 : 2,w,label,ink,align,false);
    gfx_noclip();
    gfx_bind(TOP,NULL);
    gfx_dirty(TOP,x,y,w,16);
    uint16_t *lcd=utext_fb(TOP)+y*256+x;
    for (int j=0;j<16;j++) memcpy(lcd+j*256,strip+j*256+x,(size_t)w*2);
}

static void type_top(const app_model_t *m)
{
    const library_view_t *v=m->library;
    char buf[sizeof(v->query)+16];
    bool full=changed(TOP,2,hi(587,v->naming));
    if (full)
    {
        rect(TOP,0,16,256,176,T->bg);
        text(TOP,FONT_16,10,23,158,v->naming ? TX("재생목록 저장","Save playlist") :
                                            TX("검색 결과","Matches"),T->text);
        rrect(TOP,8,46,240,91,T->panel);
        rect(TOP,8,48,3,87,T->accent);
        if (v->naming)
        {
            text(TOP,FONT_12,20,54,216,TX("대기열을 이 이름으로 저장합니다","Save current queue as"),T->sub);
            rect(TOP,20,100,212,1,T->line);
        }
        else for (int i=1;i<4;i++) rect(TOP,18,49+21*i,220,1,T->line);
        text_center(TOP,FONT_12,6,147,244,TX("X 한영    Y 지움    L R 커서 이동","X Language    Y Del    L R Move"),T->sub);
        rrect(TOP,8,166,240,21,T->button);
        text_center(TOP,FONT_12,9,171,238,v->naming ?
                    TX("B 취소        START 저장","B Cancel       START Save") :
                    TX("B 뒤로        START 전체 결과","B Back       START All results"),T->text);
    }
    int count=v->naming ? m->np.count : v->matches;
    if (changed(TOP,3,hi(hi(43,count),v->searching)) || full)
    {
        snprintf(buf,sizeof(buf),TX("%d곡",count==1 ? "%d track" : "%d tracks"),count);
        type_line(168,24,78,FONT_12,!v->naming && v->searching ?
                  TX("검색 중","Searching") : buf,T->accent,T->bg,RIGHT,0);
    }
    if (v->naming)
    {
        // Preview the normalized name, including a user-typed extension.
        if (!changed(TOP,4,hs(192,v->query)) && !full) return;
        bool valid=!v->query[0] || session_name(v->query,buf,sizeof(buf));
        if (!v->query[0]) strcpy(buf,"DSi-####.m3u8");
        else if (!valid) strcpy(buf,v->query);
        if (valid && utext_width_font(FONT_16,buf)>216)
        {
            static const char end[]="...m3u8";
            int n=utext_fit(FONT_16,buf,216-utext_width_font(FONT_16,end));
            if ((size_t)n+sizeof(end)<=sizeof(buf)) memcpy(buf+n,end,sizeof(end));
        }
        type_line(20,76,216,FONT_16,buf,T->text,T->panel,LEFT,0);
        if (changed(TOP,5,valid) || full)
            type_line(20,109,216,FONT_12,valid ?
                      TX("비워 두면 번호를 붙입니다","Leave blank to number it.") :
                      TX("파일 이름을 다시 확인하세요","Check the file name."),T->accent,T->panel,LEFT,0);
        return;
    }
    for (int i=0;i<4;i++)
    {
        bool empty=!v->matches && i==1;
        if (empty && library_filling())
            snprintf(buf,sizeof(buf),TX("음악을 찾고 있어요 · %u곡","Looking for music: %u"),catalog_status()->found);
        const char *label=empty ? (library_filling() ? buf : v->searching ? TX("검색 중","Searching...") :
                                  !catalog_count() ? TX("아직 찾은 음악이 없어요","No music found yet") :
                                  TX("일치하는 곡이 없어요","No matches")) :
                          i<v->matches ? library_result_name(i) : "";
        int number=i<v->matches ? i+1 : 0;
        if (changed(TOP,8+i,hs(hi(47,number),label)) || full)
            type_line(18,52+21*i,220,FONT_12,label,empty ? T->sub : T->text,
                      T->panel,empty ? CENTER : LEFT,number);
    }
}
