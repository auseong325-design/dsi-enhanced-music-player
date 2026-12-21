// Music collection pages. Uses the same theme, dirty regions and button
// renderer as the player. The lists keep one cursor for touch and keys.

static app_action_t act(action_t a, int32_t arg);
static bool library_touch, library_drag;
static int library_y, library_top;

static const char *catalog_state(void)
{
    const catalog_status_t *s = catalog_status();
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

static void draw_library_top(const app_model_t *m)
{
    const library_view_t *v = m->library;
    const catalog_status_t *s = catalog_status();
    uint32_t key = hi(hi(hi(hi(503, v->revision), s->phase), s->found), s->skipped);
    if (!changed(TOP, 1, key)) return;
    rect(TOP, 0, 16, 256, 176, T->bg);
    char detail[96];
    bool keys = v->page == LIB_KEYBOARD;
    if (v->page==LIB_LISTS) snprintf(detail,sizeof(detail),TX("%d개","%d items"),v->count);
    else snprintf(detail,sizeof(detail),TX("%d곡","%d tracks"), keys || v->page==LIB_RESULTS ? v->matches : catalog_count());
    text(TOP, FONT_16, 10, 24, 173, library_heading(), T->text);
    text_right(TOP, FONT_12, 182, 27, 64, detail, T->accent);
    rrect(TOP, 8, 49, 240, 89, T->panel);
    rect(TOP, 8, 51, 3, 85, T->accent);
    song_t song;
    if (keys)
    {
        if (!v->matches) text_center(TOP, FONT_12, 16, 86, 224,
                                     v->searching ? TX("검색 중","Searching") : TX("일치하는 곡이 없어요","No matches"), T->sub);
        for (int i = 0; i < 4 && i < v->matches; i++)
            text(TOP, FONT_12, 20, 58 + i*20, 217, library_result_name(i), i ? T->sub : T->text);
    }
    else if (v->page==LIB_LISTS)
    {
        int ignored;
        text(TOP, FONT_16, 18, 58, 218, v->count ? library_row(v->cursor,&ignored) : TX("저장한 목록이 없어요","No playlists yet"), T->text);
        text(TOP, FONT_12, 18, 85, 218, TX("대기열에서 X → M3U8 저장","Queue  X  →  Save M3U8"), T->sub);
        text(TOP, FONT_12, 18, 111, 218, TX("선택하면 순서대로 재생해요","Choose a list to play in order"), T->accent);
    }
    else if (library_song(v->cursor, &song))
    {
        int ignored;
        text(TOP, FONT_16, 18, 56, 218, library_row(v->cursor,&ignored), T->text);
        text(TOP, FONT_12, 18, 78, 220, song.artist && *song.artist ? song.artist : TX("가수 정보 없음","Unknown artist"), T->sub);
        text(TOP, FONT_12, 18, 96, 220, song.album && *song.album ? song.album : TX("앨범 정보 없음","Unknown album"), T->sub);
        snprintf(detail,sizeof(detail),"%d / %d   %s",v->cursor+1,v->count,
                 collection_contains(&song) ? TX("즐겨찾기","Favorites") : "");
        text(TOP, FONT_12, 18, 116, 220, detail, T->accent);
    }
    else
    {
        int count;
        const char *name = library_row(v->cursor,&count);
        text(TOP, FONT_16, 18, 59, 222, *name ? name : TX("아직 비어 있어요","Empty"), T->text);
        snprintf(detail,sizeof(detail),TX("가수 %d   앨범 %d   장르 %d","Artists %d  Albums %d  Genres %d"),
                 catalog_groups(SORT_ARTIST),catalog_groups(SORT_ALBUM),catalog_groups(SORT_GENRE));
        text(TOP, FONT_12, 18, 86, 222, detail, T->sub);
        const char *source = catalog_root();
        text(TOP, FONT_12, 18, 111, 222, *source ? source : TX("카트리지 · 본체 SD","Cartridge and SD"), T->accent);
    }
    if (v->page==LIB_LISTS) snprintf(detail,sizeof(detail),"M3U · M3U8 · CUE");
    else if (s->phase == CAT_IDLE) snprintf(detail,sizeof(detail),TX("아래에서 전체 다시 찾기를 선택하세요","Select Rescan all to find music."));
    else snprintf(detail,sizeof(detail),TX("%s  %u곡 · 제외 %u","%s  %u tracks  ·  skipped %u"),catalog_state(),s->found,s->skipped);
    text(TOP, FONT_12, 10, 147, 236, detail, T->sub);
    text(TOP, FONT_12, 10, 169, 236,
         keys ? TX("X 전환   Y 지움   START 결과","X Keys   Y Del   START Results") :
         v->searching ? TX("검색 중 · 잠시만 기다려 주세요","Searching. Please wait.") : TX("A 선택   B 뒤로   X 메뉴   Y 검색","A Select   B Back   X Menu   Y Find"), T->accent);
}

static void draw_library(const app_model_t *m)
{
    const library_view_t *v = m->library;
    if (!changed(BOT, 1, hi(hi(31,v->revision),catalog_status()->phase))) return;
    rect(BOT,0,22,256,170,T->bg);
    if (v->page == LIB_KEYBOARD)
    {
        button(BOT, "pill46", 3, 26, 46, 14, false, TX("◀ 뒤로","◀ Back"));
        rrect(BOT,54,23,198,21,T->panel);
        text(BOT,FONT_12,59,28,188,*v->query ? v->query : TX("초성 · 영문 · 숫자","ABC · Korean · 123"), *v->query ? T->text : T->sub);
        for (int i=0; i<36; i++)
        {
            int x=i<32 ? (i%8)*32 : (i-32)*64;
            int y=i<32 ? 48+(i/8)*28 : 160;
            int w=i<32 ? 32 : 64;
            bool sel=i==v->key, apply=i==35;
            rrect(BOT,x+2,y+1,w-4,25,T->line);
            rrect(BOT,x+2,y,w-4,24,sel ? T->accent : apply ? T->accent_dark : T->panel);
            text_center(BOT,FONT_12,x+2,y+6,w-4,library_key(i),(sel||apply) ? T->on_accent : T->text);
        }
        return;
    }
    button(BOT,"pill46",2,25,46,14,false,TX("◀ 뒤로","◀ Back"));
    text(BOT,FONT_12,54,26,94,library_heading(),T->text);
    button(BOT,"pill48",152,25,48,14,false,TX("검색 Y","Find Y"));
    button(BOT,"pill48",205,25,48,14,false,TX("메뉴 X","Menu X"));
    if (!v->count)
    {
        text_center(BOT,FONT_12,6,95,244,v->searching ? TX("검색 중","Searching") : TX("목록이 비어 있어요","Nothing here yet"),T->text);
        text_center(BOT,FONT_12,6,118,244,TX("B로 돌아가기","B Back"),T->sub);
        return;
    }
    for (int i=0; i<8 && v->top+i<v->count; i++)
    {
        int pos=v->top+i, y=42+18*i, count;
        const char *name=library_row(pos,&count);
        bool sel=pos==v->cursor;
        if (sel) rrect(BOT,4,y,241,18,T->accent);
        else if (i) rect(BOT,8,y,233,1,T->line);
        text(BOT,FONT_12,11,y+3,count<0 ? 229 : 184,name,sel ? T->on_accent : T->text);
        if (count>=0)
        {
            char size[16];
            snprintf(size,sizeof(size),"%d",count);
            text_right(BOT,FONT_12,192,y+3,46,size,sel ? T->on_accent : T->sub);
        }
    }
    if (v->count>8)
    {
        int h=144*8/v->count;
        if (h<10) h=10;
        rrect(BOT,249,42+(144-h)*v->top/(v->count-8),4,h,T->scroll);
    }
}

static app_action_t touch_library(const app_model_t *m, uint32_t down, uint32_t held,
                                  uint32_t up, int px, int py)
{
    const library_view_t *v=m->library;
    bool keyboard=v->page==LIB_KEYBOARD;
    if (down & KEY_TOUCH)
    {
        if (py<42 && px<52) return act(ACT_LIBRARY_BACK,0);
        if (keyboard)
        {
            if (py>=48 && py<160) return act(ACT_LIBRARY_SELECT, ((py-48)/28)*8+px/32);
            if (py>=160) return act(ACT_LIBRARY_SELECT,32+px/64);
            return act(ACT_NONE,0);
        }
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
