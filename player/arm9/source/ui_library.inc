// Music collection pages. Uses the same theme, dirty regions and button
// renderer as the player. The lists keep one cursor for touch and keys.

static app_action_t act(action_t a, int32_t arg);
static bool library_touch, library_drag;
static int library_y, library_top;

static const char *catalog_state(void)
{
    const catalog_status_t *s = catalog_status();
    if (catalog_busy() && s->quiet) return TX("새 음악 확인 중","Checking for changes");
    if (library_filling() && !catalog_busy()) return TX("음악 찾는 중","Scanning");
    switch (s->phase)
    {
    case CAT_SCAN: return TX("음악 찾는 중","Scanning");
    case CAT_SORT: return TX("곡 정리 중","Sorting");
    case CAT_CANCELLED: return TX("찾기 중단","Scan stopped");
    case CAT_ERROR: return TX("찾기 실패","Scan failed");
    case CAT_VOLATILE: return TX("저장 실패","Save failed");
    case CAT_DONE: return TX("색인 완료","Indexed");
    default: return TX("찾기 전","Not scanned");
    }
}

// These pages show the index. Favorites, history and playlists do not.
static bool page_indexed(library_page_t p)
{
    return p==LIB_TITLES || p==LIB_GROUPS || p==LIB_ALBUM || p==LIB_RESULTS;
}

#include "ui_type.inc"

// 11 x 11 LCD glyphs. Draw them with the skin's own selected/normal ink.
enum library_icon {
    IC_SONG, IC_ARTIST, IC_DISC, IC_TAG, IC_STAR, IC_CLOCK, IC_LIST, IC_SCAN,
    IC_DIR, IC_PLAY, IC_PLUS, IC_NEXT, IC_FIND, IC_SAVE, IC_MOVE, IC_REMOVE,
    IC_LOOP, IC_MUTE, IC_REWIND, IC_DRIVE, IC_METER, IC_PAUSE, IC_VOLUME,
    IC_DRAWER, IC_WRITE, IC_BIN, IC_MEMO, IC_STICKY, IC_PALETTE
};
static void lcd_icon(int x,int y,int id,uint16_t c)
{
    static const uint16_t bits[][11]={
        [IC_SONG]  ={0x003,0x03f,0x1ff,0x103,0x101,0x101,0x107,0x10f,0x707,0x780,0x300},
        [IC_ARTIST]={0x070,0x088,0x088,0x088,0x070,0,0x1fc,0x202,0x401,0x401,0x7ff},
        [IC_DISC]  ={0x0f8,0x104,0x212,0x421,0x471,0x451,0x471,0x421,0x212,0x104,0x0f8},
        [IC_TAG]   ={0x7e0,0x410,0x508,0x404,0x402,0x401,0x202,0x104,0x088,0x050,0x020},
        [IC_STAR]  ={0x020,0x020,0x070,0x070,0x7ff,0x3fe,0x1fc,0x0f8,0x1dc,0x18c,0x104},
        [IC_CLOCK] ={0x0f8,0x104,0x222,0x421,0x421,0x439,0x401,0x401,0x202,0x104,0x0f8},
        [IC_LIST]  ={0,0x5ff,0,0,0x5ff,0,0,0x5ff,0,0,0},
        [IC_SCAN]  ={0x0f0,0x10a,0x206,0x21e,0,0,0,0x3c2,0x302,0x284,0x078},
        [IC_DIR]   ={0,0x3c0,0x420,0x7ff,0x401,0x401,0x401,0x401,0x401,0x7ff,0},
        [IC_PLAY]  ={0,0x100,0x1c0,0x1f0,0x1fc,0x1ff,0x1fc,0x1f0,0x1c0,0x100,0},
        [IC_PLUS]  ={0,0x070,0x070,0x070,0x3fe,0x3fe,0x3fe,0x070,0x070,0x070,0},
        [IC_NEXT]  ={0,0x202,0x382,0x3e2,0x3fa,0x3fe,0x3fa,0x3e2,0x382,0x202,0},
        [IC_FIND]  ={0x1c0,0x220,0x410,0x410,0x410,0x220,0x1f0,0x018,0x00c,0x006,0x003},
        [IC_SAVE]  ={0x7fe,0x492,0x492,0x4f9,0x401,0x5fd,0x505,0x505,0x505,0x505,0x7ff},
        [IC_MOVE]  ={0x020,0x070,0x0f8,0x020,0x020,0x020,0x020,0x020,0x0f8,0x070,0x020},
        [IC_REMOVE]={0,0,0,0,0x3fe,0x3fe,0x3fe,0,0,0,0},
        [IC_LOOP]  ={0x008,0x1fc,0x202,0x408,0x400,0x401,0x001,0x081,0x202,0x1fc,0x080},
        [IC_MUTE]  ={0,0x040,0x0c0,0x1d1,0x7ca,0x7c4,0x7ca,0x1d1,0x0c0,0x040,0},
        [IC_REWIND]={0,0x021,0x063,0x0e7,0x1ef,0x3ff,0x1ef,0x0e7,0x063,0x021,0},
        [IC_DRIVE] ={0x1fc,0x204,0x404,0x404,0x404,0x404,0x404,0x57c,0x554,0x554,0x7fc},
        [IC_METER] ={0,0x00c,0x00c,0x00c,0x30c,0x30c,0x36c,0x36c,0x36c,0x36c,0},
        [IC_PAUSE] ={0,0x198,0x198,0x198,0x198,0x198,0x198,0x198,0x198,0x198,0},
        [IC_VOLUME]={0,0x044,0x0c2,0x1d1,0x7c9,0x7c9,0x7c9,0x1d1,0x0c2,0x044,0},
        [IC_DRAWER]={0,0x7ff,0x401,0x471,0x401,0x7ff,0x401,0x471,0x401,0x7ff,0},
        [IC_WRITE] ={0x006,0x009,0x015,0x022,0x044,0x088,0x110,0x220,0x340,0x380,0},
        [IC_BIN]   ={0x070,0x3fe,0,0x1fc,0x154,0x154,0x154,0x154,0x154,0x1fc,0},
        [IC_MEMO]  ={0x2aa,0x7ff,0x401,0x5fd,0x401,0x5fd,0x401,0x5f1,0x401,0x401,0x7ff},
        [IC_STICKY]={0x7ff,0x401,0x5f9,0x401,0x5e1,0x401,0x40f,0x409,0x40a,0x40c,0x7f8},
        [IC_PALETTE]={0x1f8,0x204,0x492,0x401,0x505,0x401,0x51e,0x420,0x490,0x210,0x1e0}
    };
    for (int j=0;j<11;j++)
        for (unsigned b=bits[id][j],k=0;b;b>>=1,k++)
            if (b&1) rect(BOT,x+10-k,y+j,1,1,c);
}

static void collection_page(const library_view_t *v)
{
    const catalog_status_t *s=catalog_status();
    bool home=v->page==LIB_HOME, groups=v->page==LIB_GROUPS, lists=v->page==LIB_LISTS;
    bool scanning=library_filling() || catalog_busy();
    bool folder=groups || lists || (home && v->cursor==6);
    if (changed(TOP,6,hi(904,folder)))
    {
        fill(TOP,0,16,256,176,T->bg);
        draw_art(NULL,false,folder);
    }
    clear_title_panel();
    fill(TOP,0,124,256,30,T->bg);
    int total;
    const char *name=library_row(v->cursor,&total);
    const char *line1="", *line2="", *foot="";
    char stats[80],pos[48],summary[96];
    song_t song;
    if (home)
    {
        if (v->cursor<4 && total>0)
        {
            catalog_order_t order=(catalog_order_t)v->cursor;
            line1=catalog_field(catalog_index(order,0),order);
            if (total>1) line2=catalog_field(catalog_index(order,catalog_boundary(order,1)),order);
        }
        else if (v->cursor==4 || v->cursor==5)
        {
            shelf_t shelf=v->cursor==4 ? STARS : HISTORY;
            if (collection_get(shelf,0,&song))
            {
                line1=song.title && *song.title ? song.title : song.path;
                line2=song.artist ? song.artist : "";
            }
            else line1=v->cursor==4 ? TX("별표를 붙인 곡","Starred tracks") : TX("재생 기록 없음","No history");
        }
        else if (v->cursor==6)
        {
            line1="M3U / WPL / PLS / CUE";
            line2="_dsimusic";
        }
        else
        {
            snprintf(stats,sizeof(stats),TX("%d곡   앨범 %d",catalog_count()==1 ? "%d track   Albums %d" : "%d tracks   Albums %d"),
                     catalog_count(),catalog_groups(SORT_ALBUM));
            line1=stats;
            line2=*catalog_root() ? catalog_root() : TX("카트리지 · 본체 SD","Cartridge + SD");
        }
        foot=v->cursor==7 ? TX("A 음악 찾기    X 메뉴","A Scan    X Menu") :
                            TX("A 열기    Y 검색    X 메뉴","A Open    Y Find    X Menu");
    }
    else if (groups && v->count && total>0)
    {
        int start=catalog_boundary(v->order,v->cursor);
        line1=catalog_field(catalog_index(v->order,start),SORT_TITLE);
        if (total>1) line2=catalog_field(catalog_index(v->order,start+1),SORT_TITLE);
        snprintf(summary,sizeof(summary),TX("%d곡    A 곡 목록",total==1 ? "%d track    A Open" : "%d tracks    A Open"),total);
        foot=summary;
    }
    else if (lists)
    {
        line1=v->count ? "M3U / WPL / PLS / CUE" : TX("저장된 목록 없음","No playlists");
        foot=v->count ? TX("A 재생    B 뒤로","A Play    B Back") :
                        TX("대기열  X 메뉴  M3U8 저장","Queue   X Menu   Save M3U8");
    }
    else if (library_song(v->cursor,&song))
    {
        line1=song.artist ? song.artist : "";
        line2=song.album ? song.album : "";
        foot=collection_contains(&song) ? TX("★ 즐겨찾기    A 재생","★ Favorite    A Play") :
                                         TX("A 재생    X 메뉴    Y 검색","A Play    X Menu    Y Find");
    }
    else if (v->page==LIB_STARS)
    {
        line1=TX("즐겨찾기 없음","No favorites");
        foot=TX("곡 선택 후 X  즐겨찾기 전환","Select a song   X   Favorite +/-");
    }
    else if (v->page==LIB_RECENT)
    {
        line1=TX("재생 기록 없음","No history");
        foot=TX("재생한 곡을 64곡까지 표시","Last 64 tracks played");
    }
    else
    {
        line1=scanning ? catalog_state() : TX("등록된 음악 없음","No tracks");
        foot=TX("A 음악 찾기    Y 검색","A Scan    Y Find");
    }
    draw_title(116,25,132,*name ? name : library_heading());
    stext(TOP,FONT_12,116,61,132,line1,T->text);
    stext(TOP,FONT_12,116,75,132,line2,T->sub);
    if (v->count)
    {
        snprintf(pos,sizeof(pos),"%d / %d",v->cursor+1,v->count);
        stext(TOP,FONT_12,116,89,132,pos,T->accent);
    }
    int w=v->count ? (240*(v->cursor+1)+v->count-1)/v->count : 0;
    if (w && !put_bar(TOP,"prog_fill",8,128,w)) rect(TOP,8,128,w,6,T->accent);
    str(TOP,FONT_12,8,138,240,library_heading(),T->text,CENTER,true);
    if (scanning || s->unread || s->skipped || s->phase==CAT_ERROR ||
        s->phase==CAT_CANCELLED || s->phase==CAT_VOLATILE)
    {
        snprintf(summary,sizeof(summary),TX("%s  %u곡  제외 %u  오류 %u","%s  %u  Skip %u  Errors %u"),
                 catalog_state(),s->found,s->skipped,s->unread);
        foot=summary;
    }
    fill(TOP,0,154,256,38,T->bg);
    skin_stamp(TOP,16,167,T->accent);
    stext(TOP,FONT_12,36,166,205,foot,T->text);
}

static void draw_library_top(const app_model_t *m)
{
    const library_view_t *v = m->library;
    const catalog_status_t *s = catalog_status();
    const bool filling = library_filling();
    uint32_t key = hi(hi(hi(hi(503, v->revision), s->phase), s->found), s->skipped);
    key = hi(hi(hi(key, s->unread), s->quiet), filling);
    key = hi(key,collection_revision());
    if (v->page==LIB_KEYBOARD && v->naming) key=hi(key,player_queue_revision());
    if (!changed(TOP, 1, key)) return;
    bool one=v->page==LIB_KEYBOARD && !v->naming && v->matches==1;
    if (one || (v->page==LIB_RESULTS && v->count))
    {
        // Keep the theme's own sleeve here. The playing song's cover
        // may belong to another record entirely.
        song_t match;
        int pos=one ? 0 : v->cursor;
        if (library_result_song(pos,&match))
        {
            region_set(TOP,2,false);
            if (changed(TOP,6,hi(517,one)))
            {
                fill(TOP,0,16,256,176,T->bg);
                draw_art(NULL,false,false);
                if (one) search_shortcuts();
            }
            clear_title_panel();
            draw_title(116,25,132,match.title);
            stext(TOP,FONT_12,116,61,132,match.artist,T->text);
            stext(TOP,FONT_12,116,75,132,match.album,T->sub);
            char position[40];
            snprintf(position,sizeof(position),"%d / %d",pos+1,v->matches);
            stext(TOP,FONT_12,116,89,132,v->searching ? TX("검색 중","Searching...") :
                  one ? TX("검색 결과  1곡","1 song") : position,T->accent);
            fill(TOP,0,124,256,30,T->bg);
            int w=240*(pos+1)/v->matches;
            if (!put_bar(TOP,"prog_fill",8,128,w)) rect(TOP,8,128,w,6,T->accent);
            const char *file=strrchr(match.path,'/');
            str(TOP,FONT_12,8,138,240,one ? (file ? file+1 : match.path) :
                library_heading(),T->text,CENTER,true);
            if (!one) draw_info_panel(match.path,v->searching ? TX("검색 중","Searching...") :
                TX("A 재생    B 검색어 수정    X 메뉴","A Play    B Edit search    X Menu"));
            return;
        }
    }
    if (v->page==LIB_KEYBOARD || (v->page==LIB_RESULTS && !v->count))
    {
        region_set(TOP,6,false);
        type_top(m);
        return;
    }
    region_set(TOP,2,false);
    collection_page(v);
}

static void draw_library(const app_model_t *m)
{
    const library_view_t *v = m->library;
    if (v->page==LIB_KEYBOARD) { type_deck(m); return; }
    const catalog_status_t *s = catalog_status();
    const bool filling = library_filling(), indexed = page_indexed(v->page);
    uint32_t key = hi(hi(hi(hi(31,v->revision),s->phase),s->quiet),filling);
    if (!v->count && filling && indexed) key = hi(key,s->found);
    if (!changed(BOT, 1, key)) return;
    fill(BOT,0,22,256,170,T->bg);
    button(BOT,"pill46",2,25,46,14,false,TX("◀ 뒤로","◀ Back"));
    text(BOT,FONT_12,54,26,94,library_heading(),T->text);
    button(BOT,"pill48",152,25,48,14,false,TX("검색 Y","Find Y"));
    button(BOT,"pill48",205,25,48,14,false,TX("메뉴 X","Menu X"));
    if (!v->count)
    {
        char line[64];
        if (indexed && filling) snprintf(line,sizeof(line),TX("음악 검색 중  %u곡","Looking for music: %u"),s->found);
        else snprintf(line,sizeof(line),"%s",v->searching ? TX("검색 중","Searching") :
                      indexed && !catalog_count() ? TX("등록된 음악 없음","No music found yet") :
                      v->page==LIB_RESULTS ? TX("일치하는 곡 없음","No matches") : TX("빈 목록","Nothing here yet"));
        if (!indexed)
        {
            int icon=v->page==LIB_STARS ? IC_STAR : v->page==LIB_RECENT ? IC_CLOCK : IC_LIST;
            lcd_icon(8,46,icon,T->sub);
            text(BOT,FONT_12,26,46,210,v->page==LIB_LISTS ? TX("저장한 목록 없음","No playlists") :
                 v->page==LIB_STARS ? TX("즐겨찾기 없음","No favorites") : TX("재생 기록 없음","No history"),T->sub);
        }
        else text_center(BOT,FONT_12,6,95,244,line,T->text);
        return;
    }
    const char *id=use_skin ? skin_id(cur_theme) : "";
    bool striped=!strcmp(id,"itunes"), diner=!strcmp(id,"diner"), amp=!strcmp(id,"classicamp");
    bool numbered=diner || amp || motif==REELS;
    bool categories=v->page==LIB_HOME || v->page==LIB_GROUPS || v->page==LIB_LISTS;
    for (int i=0; i<8 && v->top+i<v->count; i++)
    {
        int pos=v->top+i, y=42+18*i, count;
        const char *name=library_row(pos,&count);
        bool sel=pos==v->cursor;
        uint16_t ink=T->text, color=T->accent;
        if (sel)
        {
            gfx_clip(0,y,246,18);
            if (put(BOT,"row_sel20",0,y-1)) ink=T->sel_text;
            else { rect(BOT,0,y,246,18,T->accent); ink=T->on_accent; }
            gfx_noclip();
            color=ink;
        }
        else if (striped && (i&1)) rect(BOT,0,y,246,18,blend(T->panel,T->accent,23));
        else if (diner || motif==REELS) rect(BOT,5,y+17,235,1,T->line);
        int x=25;
        if (numbered && pos<99)
        {
            char mark[16];
            if (diner) snprintf(mark,sizeof(mark),"%c%d",'A'+pos/9,1+pos%9);
            else snprintf(mark,sizeof(mark),"%02d",pos+1);
            text(BOT,FONT_12,7,y+3,19,mark,color);
            x=28;
        }
        else
        {
            int icon=v->page==LIB_HOME ? pos : v->page==LIB_LISTS ? IC_LIST :
                     v->page==LIB_GROUPS ? (int)v->order : v->page==LIB_STARS ? IC_STAR : IC_SONG;
            lcd_icon(8,y+3,icon,color);
        }
        text(BOT,FONT_12,x,y+3,(count>=0 ? 183 : categories ? 223 : 241)-x,name,ink);
        if (count>=0)
        {
            char size[16];
            if (filling && v->page==LIB_HOME && pos<4) strcpy(size,"...");
            else snprintf(size,sizeof(size),"%d",count);
            text_right(BOT,FONT_12,184,y+3,43,size,sel ? ink : T->sub);
        }
        if (categories && !(v->page==LIB_HOME && pos==7))
            triangle(BOT,233,y+5,5,8,1,color);
    }
    if (v->count>8)
    {
        int h=144*8/v->count;
        if (h<10) h=10;
        rrect(BOT,249,42+(144-h)*v->top/(v->count-8),4,h,T->scroll);
    }
}

// The keyboard is modal. Back sits at the left of the header; the rest of
// the header is inert and nothing reaches the tabs below it.
enum { HIT_NONE = -1, HIT_BACK = -2, HIT_LINE = -3 };

static int keyboard_hit(int px, int py)
{
    if (py < CAP_HEADER) return px < CAP_BACK_WIDTH ? HIT_BACK : HIT_NONE;
    if (py < CAP_INPUT_BOTTOM) return px >= 4 && px < 252 ? HIT_LINE : HIT_NONE;
    for (int i = 0; i < CAP_COUNT; i++)
    {
        keycap_box_t b = keycap_box(i);
        if (px >= b.x && px < b.x + b.w && py >= b.y && py < b.y + b.h) return i;
    }
    return HIT_NONE;
}

static int keyboard_width(const char *s, int from, int to)
{
    char part[sizeof(((library_view_t *)0)->query)];
    memcpy(part, s + from, to - from);
    part[to - from] = 0;
    return utext_width_font(FONT_16, part);
}

// The boundary nearest to a tap, laid out as type_input draws the line:
// the text ends at the caret, the rest follows the caret 4 px later.
static int keyboard_caret_at(const library_view_t *v, int px)
{
    const int x = 31, w = 207;
    int n = (int)strlen(v->query), caret = v->caret < 0 ? 0 : v->caret > n ? n : v->caret;
    while (caret > 0 && ((uint8_t)v->query[caret] & 0xc0) == 0x80) --caret;
    int first = 0;
    if (keyboard_width(v->query, 0, caret) > w - 5)
    {
        while (first < caret && keyboard_width(v->query, first, caret) > w - 5)
        {
            first++;
            while (((uint8_t)v->query[first] & 0xc0) == 0x80) first++;
        }
    }
    int width = keyboard_width(v->query, first, caret);
    int best = caret, gap = abs(px - (x + width + 1));
    for (int i = first; i <= n;)
    {
        int edge = i < caret ? x + keyboard_width(v->query, first, i) :
                   i > caret ? x + width + 4 + keyboard_width(v->query, caret, i) : -1000;
        if (edge > -1000 && abs(px - edge) < gap) { gap = abs(px - edge); best = i; }
        if (i == n) break;
        i++;
        while (((uint8_t)v->query[i] & 0xc0) == 0x80) i++;
    }
    return best;
}

// A key is pressed when the stylus lifts. Sliding moves the focus to the
// key underneath; leaving the keys, or starting elsewhere, presses nothing.
static app_action_t touch_keyboard(const app_model_t *m, uint32_t down, uint32_t held,
                                   uint32_t up, int px, int py)
{
    int hit = keyboard_hit(px, py);
    if (down & KEY_TOUCH)
    {
        library_touch = true;
        library_drag = hit == HIT_NONE;
        library_y = hit;
        return hit >= 0 ? act(ACT_LIBRARY_FOCUS, hit) : act(ACT_NONE, 0);
    }
    if (!library_touch) return act(ACT_NONE, 0);
    if (up & KEY_TOUCH)
    {
        library_touch = false;
        if (library_drag || hit != library_y) return act(ACT_NONE, 0);
        if (hit == HIT_BACK) return act(ACT_LIBRARY_BACK, 0);
        if (hit == HIT_LINE) return act(ACT_LIBRARY_CARET, keyboard_caret_at(m->library, px));
        return act(ACT_LIBRARY_SELECT, hit);
    }
    if ((held & KEY_TOUCH) && !library_drag && hit != library_y)
    {
        if (hit < 0 || library_y < 0) { library_drag = true; return act(ACT_NONE, 0); }
        library_y = hit;
        return act(ACT_LIBRARY_FOCUS, hit);
    }
    return act(ACT_NONE, 0);
}

static app_action_t touch_library(const app_model_t *m, uint32_t down, uint32_t held,
                                  uint32_t up, int px, int py)
{
    const library_view_t *v=m->library;
    if (v->page==LIB_KEYBOARD) return touch_keyboard(m, down, held, up, px, py);
    if (down & KEY_TOUCH)
    {
        if (py<42 && px<52) return act(ACT_LIBRARY_BACK,0);
        if (py<42) return px>=203 ? act(ACT_MENU,1) : px>=150 ? act(ACT_SEARCH,0) : act(ACT_LIBRARY_HOME,0);
        library_touch=true;
        library_drag=false;
        library_y=py;
        library_top=v->top;
    }
    if (library_touch && (up & KEY_TOUCH))
    {
        library_touch=false;
        int pos=library_top+(library_y-42)/18;
        if (!library_drag && !v->count && library_y<186 && page_indexed(v->page) && !catalog_count())
            return act(ACT_LIBRARY_SELECT,-1);
        if (!library_drag && pos<v->count && library_y<186) return act(ACT_LIBRARY_SELECT,pos);
    }
    if (library_touch && (held & KEY_TOUCH))
    {
        int dy=py-library_y;
        if (dy>6 || dy< -6) library_drag=true;
        if (library_drag) return act(ACT_LIBRARY_TOP,library_top-dy/18);
    }
    return act(ACT_NONE,0);
}
