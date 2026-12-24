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
static void theme_mark(int screen, int x, int y, uint16_t c, const char *id, motif_t shape)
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
    // The five later skins share key shapes but have their own emblems.
    static const uint16_t wheel[]={0x01f0,0x060c,0x0802,0x11f1,0x1111,0x1b1b,0x1111,0x11f1,0x0802,0x060c,0x01f0};
    static const uint16_t disc_mark[]={496,1548,2066,4241,4369,4545,4225,4225,2050,1548,496};
    static const uint16_t panes[]={0,0xffe,0x842,0x842,0x842,0xffe,0x842,0x842,0x842,0xffe,0};
    static const uint16_t jukebox[]={496,1548,2290,1290,1170,1170,1170,2046,1290,1290,2046};
    static const uint16_t bolt[]={124,248,496,992,2044,504,240,224,192,128,256};
    const uint16_t *mark=!strcmp(id,"ipod") ? wheel : !strcmp(id,"itunes") ? disc_mark :
        !strcmp(id,"luna") ? panes : !strcmp(id,"diner") ? jukebox :
        !strcmp(id,"classicamp") ? bolt : stamp[shape];
    for (int r=0;r<11;r++)
    {
        unsigned v=mark[r];
        for (int i=0; i<13 && v; i++, v>>=1)
            if (v&1) rect(screen,x+12-i,y+r,1,1,c);
    }
}

static void skin_stamp(int screen,int x,int y,uint16_t c)
{
    theme_mark(screen,x,y,c,use_skin ? skin_id(cur_theme) : "",motif);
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
    skin_stamp(BOT,64,5,T->accent);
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

static uint16_t type_cap(int id, int x, int y, int w, int h, bool mark, bool focus, bool control, bool soft)
{
    uint16_t cap=mark ? T->accent : control ? T->button : soft ? blend(T->panel,T->button,152) : T->panel;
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
    return cap;
}

static void type_key(int id, const library_view_t *v)
{
    const keycap_box_t box=keycap_box(id);
    const int x=box.x+1,y=box.y+1,w=box.w-2,h=box.h-2;
    bool focus=id==v->key, active=id==CAP_SHIFT && v->shifted;
    bool control=id==CAP_SHIFT || id>=CAP_DEL;
    bool mark=focus || active || id==CAP_OK;
    uint16_t cap=type_cap(id,x,y,w,h,mark,focus,control,id<10);
    uint16_t label=mark ? type_ink(cap) : T->text;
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
        if (id==CAP_OK) glyph=v->enter ? v->enter : v->naming ? TX("저장","Save") : TX("검색","Find");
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

// The keyboard and the reader never need this strip at the same time.
// Restore the actual skin pixels under the text, even on a textured LCD.
static void type_present(int x,int y,int w)
{
    gfx_noclip();
    gfx_bind(TOP,NULL);
    gfx_dirty(TOP,x,y,w,16);
    uint16_t *lcd=utext_fb(TOP)+y*256+x;
    for (int j=0;j<16;j++) memcpy(lcd+j*256,strip+j*256+x,(size_t)w*2);
}

static void type_line(int x, int y, int w, int font, const char *label,
                      uint16_t ink, uint16_t paper, int align, bool themed)
{
    const uint16_t *ch=themed ? gfx_chrome(TOP) : NULL;
    gfx_surface_t row={.px=strip,.chrome=ch ? ch+y*256 : NULL};
    gfx_bind(TOP,&row);
    gfx_clip(x,0,w,16);
    fill(TOP,x,0,w,16,paper);
    str(TOP,font,x,font==FONT_16 ? 0 : 2,w,label,ink,align,themed);
    type_present(x,y,w);
}

static void search_key(int x, int w, const char *key, const char *label)
{
    uint16_t cap=blend(T->panel,T->text,185);
    rrect(TOP,x,165,w,15,cap);
    text_center(TOP,FONT_12,x,166,w,key,type_ink(cap));
    stext(TOP,FONT_12,x+w+3,166,46,label,T->text);
}

static void search_shortcuts(void)
{
    search_key(14,15,"X",TX("한영","ABC"));
    search_key(63,15,"Y",TX("지움","Del"));
    search_key(111,22,"LR",TX("커서","Move"));
    search_key(167,39,"START",TX("전체","List"));
}

static void search_note(int x,int y)
{
    // A pair of eighth notes, drawn on the same grid as the 12px type.
    static const uint8_t note[]={0x03,0x3f,0xff,0xc1,0x81,0x81,0x87,0x87,0x86,0xe0,0xe0,0xc0};
    for(int j=0;j<12;j++)
        for(int i=0;i<8;i++)
            if(note[j] & (128>>i)) rect(TOP,x+2+i,y+j,1,1,T->accent);
}

static void search_preview(const library_view_t *v)
{
    const bool keyboard=v->page==LIB_KEYBOARD;
    const bool filling=library_filling();
    const bool spacious=v->matches<=3;
    const uint16_t heading=gfx_chrome(TOP) ? type_ink(gfx_chrome(TOP)[26*256+15]) : T->text;
    bool full=changed(TOP,2,hi(hi(hi(811,keyboard),spacious),!!v->query[0]));
    if (full)
    {
        fill(TOP,0,16,256,176,T->bg);
        if (!gfx_chrome(TOP)) rrect(TOP,6,40,244,148,T->panel);
        stext(TOP,FONT_12,10,20,145,*v->query ? TX("검색 결과","Search results") :
                                              TX("모든 곡","All songs"),heading);
        rect(TOP,14,159,228,1,blend(T->panel,T->text,66));
        if (keyboard) search_shortcuts();
        else str(TOP,FONT_12,12,166,232,TX("B  검색어 수정","B  Edit search"),T->text,CENTER,true);
    }
    char buf[64];
    snprintf(buf,sizeof(buf),TX("%d곡",v->matches==1 ? "%d song" : "%d songs"),v->matches);
    const char *count=filling ? TX("음악 찾는 중","Scanning") : v->searching ? TX("검색 중","Searching") : buf;
    if (changed(TOP,3,hs(43,count)) || full)
        type_line(156,18,90,FONT_12,count,heading,T->bg,RIGHT,true);

    // No per-keystroke file access. The catalog already holds every label.
    // Two short lines for up to three matches, six compact rows otherwise.
    for(int i=0;i<6;i++)
    {
        int y=46+19*i;
        song_t song;
        bool found=library_result_song(spacious ? i/2 : i,&song);
        bool detail=spacious && (i&1);
        const char *label="";
        if (found)
        {
            label=song.title;
            if (detail)
            {
                const char *file=strrchr(song.path,'/');
                label=*song.artist ? song.artist : *song.album ? song.album :
                      file ? file+1 : song.path;
                if (!strcmp(label,song.title)) label=song.path;
            }
        }
        else if (!v->matches && i==2)
        {
            if (filling) snprintf(buf,sizeof(buf),TX("%u곡 찾음","Found %u songs"),catalog_status()->found);
            label=filling ? buf : v->searching ? TX("검색 중","Searching...") :
                  !catalog_count() ? TX("보관함이 비어 있습니다","Library is empty") :
                  TX("일치하는 곡이 없습니다","No matches");
        }
        bool empty=!v->matches;
        const char *artist=found && !spacious ? song.artist : "";
        if (!changed(TOP,8+i,hs(hs(hi(hi(71,found),empty),label),artist)) && !full) continue;
        // Compose off-screen to avoid exposing half-painted rows to scanout.
        const uint16_t *ch=gfx_chrome(TOP);
        gfx_surface_t row={.px=strip,.chrome=ch ? ch+y*256 : NULL};
        gfx_bind(TOP,&row);
        gfx_clip(12,0,232,16);
        fill(TOP,12,0,232,16,T->panel);
        int w=211;
        if (*artist && utext_width_font(FONT_12,label)<127)
        {
            str(TOP,FONT_12,167,2,76,artist,T->sub,RIGHT,true);
            w=129;
        }
        if (found && !detail) search_note(14,2);
        str(TOP,found && spacious && !detail ? FONT_16 : FONT_12,empty ? 12 : 32,
            found && spacious && !detail ? 0 : 2,empty ? 232 : w,label,
            detail ? T->sub : T->text,empty ? CENTER : LEFT,true);
        type_present(12,y,232);
    }
}

static void type_top(const app_model_t *m)
{
    const library_view_t *v=m->library;
    if (!v->naming) { search_preview(v); return; }
    char buf[sizeof(v->query)+16];
    // Show the actual queue in export order, with no file opens on a keypress.
    int count=player_queue_len();
    bool full=changed(TOP,2,hi(587,player_queue_revision()));
    if (full)
    {
        fill(TOP,0,16,256,176,T->bg);
        if (!gfx_chrome(TOP)) rrect(TOP,6,40,244,148,T->panel);
        uint16_t ink=gfx_chrome(TOP) ? type_ink(gfx_chrome(TOP)[26*256+15]) : T->text;
        skin_stamp(TOP,10,21,ink);
        stext(TOP,FONT_12,29,20,136,TX("재생목록 저장","Save playlist"),ink);
        snprintf(buf,sizeof(buf),TX("%d곡",count==1 ? "%d song" : "%d songs"),count);
        text_right(TOP,FONT_12,168,20,78,buf,ink);
        rect(TOP,15,84,226,1,blend(T->panel,T->text,65));
        for (int i=0;i<count && i<4;i++)
        {
            char number[]={'0',(char)('1'+i),0};
            stext(TOP,FONT_12,17,89+i*17,18,number,T->accent);
            stext(TOP,FONT_12,40,89+i*17,199,player_queue_name(i),T->text);
        }
        rect(TOP,15,159,226,1,blend(T->panel,T->text,65));
        search_key(14,15,"X",TX("한영","ABC"));
        search_key(63,15,"Y",TX("지움","Del"));
        search_key(111,22,"LR",TX("커서","Move"));
        search_key(167,39,"START",TX("저장","Save"));
    }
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
    type_line(18,47,220,FONT_16,buf,T->text,T->panel,LEFT,true);
    if (changed(TOP,5,hi(valid,!!v->query[0])) || full)
        type_line(18,65,220,FONT_12,!valid ? TX("파일 이름 확인","Check file name") :
            *v->query ? "_dsimusic/" : TX("자동 번호","Auto number"),T->sub,T->panel,LEFT,true);
}
