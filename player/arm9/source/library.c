#include "library.h"
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static library_view_t view;
static browser_t saved_lists;
static music_query_t query;
static uint16_t *matches;
static unsigned match_cap;
static int search_at, home_row;
static unsigned seen_catalog, seen_collection;
static const char *const home[2][8] = {
    {"모든 곡", "가수", "앨범", "장르", "즐겨찾기", "최근 재생", "저장한 목록", "전체 다시 찾기"},
    {"All tracks", "Artists", "Albums", "Genres", "Favorites", "Recently played", "Playlists", "Rescan all"}
};

static int home_count(int i)
{
    if (i >= 0 && i < 4) return catalog_groups((catalog_order_t)i);
    if (i == 4 || i == 5) return collection_count(i == 4 ? STARS : HISTORY);
    return -1;
}

void library_refresh(void)
{
    switch (view.page)
    {
    case LIB_HOME: view.count = 8; break;
    case LIB_GROUPS: view.count = catalog_groups(view.order); break;
    case LIB_ALBUM:
        view.count = catalog_boundary(view.order,view.group + 1) - catalog_boundary(view.order,view.group);
        break;
    case LIB_TITLES: view.count = catalog_count(); break;
    case LIB_STARS: view.count = collection_count(STARS); break;
    case LIB_RECENT: view.count = collection_count(HISTORY); break;
    case LIB_KEYBOARD: view.count = 36; break;
    case LIB_RESULTS: view.count = view.matches; break;
    case LIB_LISTS: view.count = saved_lists.count; break;
    }
    if (view.count < 0) view.count = 0;
    if (view.cursor >= view.count) view.cursor = view.count ? view.count - 1 : 0;
    if (view.cursor < 0) view.cursor = 0;
    if (view.top > view.count - 8) view.top = view.count - 8;
    if (view.top > view.cursor) view.top = view.cursor;
    if (view.top < 0) view.top = 0;
    if (view.cursor >= view.top + 8) view.top = view.cursor - 7;
    view.revision++;
}

static void change(library_page_t page, int cursor)
{
    if (view.page==LIB_LISTS && page!=LIB_LISTS) browser_close(&saved_lists);
    view.page = page;
    view.cursor = cursor;
    view.top = 0;
    library_refresh();
}

bool library_lists(void)
{
    char dir[48];
    snprintf(dir,sizeof(dir),"%s_dsimusic/",config_root());
    if (!browser_lists(&saved_lists,dir)) return false;
    view.searching=false;
    change(LIB_LISTS,0);
    return true;
}

void library_home(void)
{
    view.searching = false;
    change(LIB_HOME, home_row);
}

void library_init(void)
{
    catalog_init();
    collection_init();
    view = (library_view_t){0};
    home_row = 0;
    seen_catalog = catalog_status()->revision;
    seen_collection = collection_revision();
    library_home();
}

void library_free(void)
{
    browser_close(&saved_lists);
    free(matches);
    matches = NULL;
    match_cap = 0;
    collection_free();
    catalog_free();
}

const library_view_t *library_view(void) { return &view; }

const char *library_heading(void)
{
    switch (view.page)
    {
    case LIB_HOME: return TX("음악 보관함","Music library");
    case LIB_TITLES: return home[language_en][0];
    case LIB_GROUPS: return home[language_en][view.order];
    case LIB_ALBUM: return catalog_field(catalog_index(view.order,catalog_boundary(view.order,view.group)),view.order);
    case LIB_STARS: return home[language_en][4];
    case LIB_RECENT: return home[language_en][5];
    case LIB_LISTS: return home[language_en][6];
    case LIB_KEYBOARD: return TX("한글 초성 · 영문 검색","Song search");
    case LIB_RESULTS: return *view.query ? view.query : TX("검색 결과","Search results");
    }
    return "";
}

static int index_at(int pos)
{
    if (pos < 0 || pos >= view.count) return -1;
    if (view.page == LIB_RESULTS) return matches[pos];
    if (view.page == LIB_TITLES) return catalog_index(SORT_TITLE, pos);
    if (view.page == LIB_ALBUM) return catalog_index(view.order,catalog_boundary(view.order,view.group) + pos);
    if (view.page == LIB_GROUPS) return catalog_index(view.order,catalog_boundary(view.order,pos));
    return -1;
}

bool library_song(int pos, song_t *song)
{
    if (view.page == LIB_STARS || view.page == LIB_RECENT)
        return collection_get(view.page == LIB_STARS ? STARS : HISTORY,pos,song);
    return view.page != LIB_GROUPS && catalog_song(index_at(pos),song);
}

const char *library_row(int pos, int *count)
{
    *count = -1;
    if (pos < 0 || pos >= view.count) return "";
    if (view.page == LIB_LISTS) return saved_lists.entries[pos].name;
    if (view.page == LIB_HOME)
    {
        *count = home_count(pos);
        return pos == 7 && catalog_busy() ? TX("찾기 중단","Stop scan") : home[language_en][pos];
    }
    if (view.page == LIB_GROUPS)
    {
        *count = catalog_boundary(view.order,pos+1)-catalog_boundary(view.order,pos);
        return catalog_field(index_at(pos),view.order);
    }
    if (view.page == LIB_STARS || view.page == LIB_RECENT)
    {
        song_t song;
        if (!library_song(pos,&song)) return "";
        if (song.title && *song.title) return song.title;
        const char *p = strrchr(song.path,'/');
        return p ? p+1 : song.path;
    }
    return catalog_field(index_at(pos), SORT_TITLE);
}

static bool start_query(void)
{
    unsigned n = catalog_count();
    if (!music_query(&query,view.query)) return false;
    if (match_cap < n)
    {
        uint16_t *b = realloc(matches,n*sizeof(*b));
        if (!b) return false;
        matches = b;
        match_cap = n;
    }
    search_at = 0;
    view.matches = 0;
    view.searching = n != 0;
    library_refresh();
    return true;
}

void library_search(void)
{
    view.keyboard = language_en;
    view.key = 0;
    if (start_query()) change(LIB_KEYBOARD,0);
}

const char *library_result_name(int idx)
{
    return idx >= 0 && idx < view.matches ? catalog_field(matches[idx], SORT_TITLE) : "";
}

const char *library_key(int idx)
{
    static const char *ko[] = {
        "ㄱ","ㄴ","ㄷ","ㄹ","ㅁ","ㅂ","ㅅ","ㅇ",
        "ㅈ","ㅊ","ㅋ","ㅌ","ㅍ","ㅎ","ㄲ","ㄸ",
        "ㅃ","ㅆ","ㅉ","0","1","2","3","4",
        "5","6","7","8","9","-",".","&"
    };
    static const char *en[] = {
        "A","B","C","D","E","F","G","H",
        "I","J","K","L","M","N","O","P",
        "Q","R","S","T","U","V","W","X",
        "Y","Z","'","(",")","+","!","&"
    };
    if (idx < 0 || idx >= 36) return "";
    if (idx < 32) return view.keyboard ? en[idx] : ko[idx];
    if (idx == 32) return view.keyboard ? TX("한글 X","KR X") : "ABC X";
    if (idx == 33) return TX("띄우기","Space");
    if (idx == 34) return TX("지움 Y","Del Y");
    return TX("결과","Show");
}

static library_result_t press(int key)
{
    if (key < 0 || key >= 36) return LIB_ERROR;
    if (key == 32) { view.keyboard ^= 1; view.revision++; return LIB_OK; }
    if (key == 35) { change(LIB_RESULTS,0); return LIB_OK; }
    size_t n = strlen(view.query);
    if (key == 34)
    {
        if (n)
        {
            do { n--; } while (n && (view.query[n] & 0xc0) == 0x80);
            view.query[n]=0;
        }
    }
    else
    {
        const char *part = key == 33 ? " " : library_key(key);
        if (n + strlen(part) >= sizeof(view.query)) return LIB_ERROR;
        strcpy(view.query+n,part);
    }
    if (!start_query())
    {
        view.query[n] = 0;
        (void)start_query();
        return LIB_ERROR;
    }
    return LIB_OK;
}

void library_move(int dx,int dy)
{
    if (view.page == LIB_KEYBOARD)
    {
        int k = view.key;
        if (dx)
        {
            int width = k < 32 ? 8 : 4;
            k = k - k%width + (k%width + dx + width)%width;
        }
        if (dy > 0) k = k < 24 ? k+8 : k < 32 ? 32+(k-24)/2 : (k-32)*2;
        if (dy < 0) k = k >= 32 ? 24+(k-32)*2 : k >= 8 ? k-8 : 32+k/2;
        view.key = k;
    }
    else view.cursor += dx*8 + dy;
    library_refresh();
}

void library_scroll(int top)
{
    if (view.page == LIB_KEYBOARD) return;
    if (top > view.count-8) top = view.count-8;
    if (top < 0) top = 0;
    view.top = top;
    if (view.cursor < top) view.cursor = top;
    if (view.cursor >= top + 8) view.cursor = top + 7;
    library_refresh();
}

static bool view_song(const void *context, uint32_t i, song_t *item)
{
    if (!library_song((int)i,item)) return false;
    if (view.page!=LIB_STARS && view.page!=LIB_RECENT)
    {
        // The decoder supplies unmodified tags. Keep the title for queue rows.
        item->artist=item->album=NULL;
        item->track=0;
    }
    return true;
}

static void refill(void) { player_pump(); }

static bool play(int pos)
{
    if (pos<0 || pos>=view.count || (view.page==LIB_RESULTS && view.searching)) return false;
    music_queue_t q={0};
    if (!playlist_collect(&q,NULL,view.count,view_song,refill)) return false;
    bool ok=player_open_queue(&q,pos,0,false,false);
    free(q.slots);
    return ok;
}

library_result_t library_select(int pos)
{
    if (view.page == LIB_KEYBOARD) return press(pos < 0 ? view.key : pos);
    if (pos < 0) pos = view.cursor;
    if (pos < 0 || pos >= view.count) return LIB_ERROR;
    view.cursor = pos;
    if (view.page == LIB_HOME)
    {
        home_row = pos;
        switch (pos)
        {
        case 0: change(LIB_TITLES,0); break;
        case 1: case 2: case 3: view.order = (catalog_order_t)pos; change(LIB_GROUPS,0); break;
        case 4: change(LIB_STARS,0); break;
        case 5: change(LIB_RECENT,0); break;
        case 6: if (!library_lists()) return LIB_ERROR; break;
        case 7: return LIB_SCAN;
        }
        return LIB_OK;
    }
    if (view.page == LIB_LISTS)
        return player_load_list(browser_path(&saved_lists,pos)) ? LIB_PLAY : LIB_ERROR;
    if (view.page == LIB_GROUPS) { view.group = pos; change(LIB_ALBUM,0); return LIB_OK; }
    return play(pos) ? LIB_PLAY : LIB_ERROR;
}

bool library_back(void)
{
    if (view.page == LIB_HOME) return true;
    if (view.page == LIB_RESULTS) change(LIB_KEYBOARD,0);
    else if (view.page == LIB_ALBUM) change(LIB_GROUPS,view.group);
    else library_home();
    return false;
}

bool library_step(void)
{
    if (catalog_busy()) catalog_step();
    if (seen_catalog != catalog_status()->revision)
    {
        seen_catalog = catalog_status()->revision;
        if (view.page == LIB_KEYBOARD || view.page == LIB_RESULTS)
        {
            if (!start_query()) library_home();
        }
        else if (view.page != LIB_RECENT && view.page != LIB_STARS && view.page != LIB_LISTS) library_home();
    }
    if (seen_collection != collection_revision())
    {
        seen_collection = collection_revision();
        library_refresh();
    }
    if (view.searching)
    {
        int n = catalog_count();
        for (int budget=96; budget && search_at<n; budget--)
        {
            int i = catalog_index(SORT_TITLE,search_at++);
            if (!query.len || catalog_match(i,&query)) matches[view.matches++] = i;
        }
        view.searching = search_at < n;
        library_refresh();
    }
    return catalog_busy() || view.searching;
}
