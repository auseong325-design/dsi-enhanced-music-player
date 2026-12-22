#include "library.h"
#include "config.h"
#include "keycaps.h"
#include "typing.h"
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
static enum { SYNC_DUE, SYNC_WANTED, SYNC_DONE } sync;
// The library as it was before a playlist name was typed over it, and the
// letter page the symbol page returns to.
static library_view_t parked;
static int letters;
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
    case LIB_KEYBOARD: view.count = CAP_COUNT; break;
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
    library_name_end();
    char dir[48];
    snprintf(dir,sizeof(dir),"%s_dsimusic/",config_root());
    if (!browser_lists(&saved_lists,dir)) return false;
    view.searching=false;
    change(LIB_LISTS,0);
    return true;
}

void library_home(void)
{
    library_name_end();
    view.searching = false;
    change(LIB_HOME, home_row);
}

void library_init(void)
{
    catalog_init();
    collection_init();
    view = (library_view_t){0};
    parked = (library_view_t){0};
    letters = KBD_KO;
    home_row = 0;
    sync = SYNC_DUE;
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

void library_sync(void)
{
    if (sync == SYNC_DUE) sync = SYNC_WANTED;
}

void library_changed(void)
{
    if (sync == SYNC_DONE && !catalog_busy()) sync = SYNC_DUE;
}

bool library_pause(void)
{
    if (!catalog_busy()) return true;
    if (!catalog_status()->automatic) return false;
    catalog_cancel();
    sync = SYNC_WANTED;
    return true;
}

bool library_scanning(void)
{
    // Neither the check behind a usable list nor loading the saved one.
    return catalog_busy() && !catalog_status()->quiet && !catalog_status()->resumed;
}

bool library_scan(const char *root)
{
    bool stop = library_scanning();
    sync = SYNC_DONE;
    catalog_cancel();
    return stop || catalog_start(root);
}

bool library_filling(void)
{
    return !catalog_count() && (catalog_busy() || sync == SYNC_WANTED);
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
    case LIB_KEYBOARD: return view.naming ? TX("재생목록 이름","Playlist name") : TX("한글 초성 · 영문 검색","Song search");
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
        return pos == 7 && library_scanning() ? TX("찾기 중단","Stop scan") : home[language_en][pos];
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
    // While a syllable is open at the end, it may still grow or split.
    bool live = view.composing && view.caret == (int)strlen(view.query);
    if (!(live ? music_query_live(&query,view.query) : music_query(&query,view.query))) return false;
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

static void keyboard_open(void)
{
    view.keyboard = letters = language_en ? KBD_EN : KBD_KO;
    view.key = 10;
    view.shifted = view.composing = false;
    view.caret = (int)strlen(view.query);
}

void library_search(void)
{
    library_name_end();
    keyboard_open();
    if (start_query()) change(LIB_KEYBOARD,0);
}

void library_name(void)
{
    if (view.naming) return;
    parked = view;
    keyboard_open();
    view.naming = true;
    view.searching = false;
    view.page = LIB_KEYBOARD;
    view.query[0] = 0;
    view.caret = 0;
    library_refresh();
}

void library_name_end(void)
{
    if (!view.naming) return;
    unsigned revision = view.revision;
    view = parked;
    view.revision = revision;
    library_refresh();
}

bool library_result_song(int idx, song_t *song)
{
    if (idx < 0 || idx >= view.matches || !catalog_song(matches[idx],song)) return false;
    song->title = catalog_field(matches[idx], SORT_TITLE);
    return true;
}

const char *library_key(int idx)
{
    return keycap_glyph(view.keyboard, view.shifted, idx);
}

static library_result_t edit(int key)
{
    library_view_t before = view;
    type_edit_t e = {view.query, sizeof(view.query), view.caret, view.composing};
    bool changed;
    if (key == CAP_DEL) changed = type_erase(&e);
    else if (key == CAP_LEFT || key == CAP_RIGHT) changed = type_step(&e, key == CAP_LEFT ? -1 : 1);
    else
    {
        changed = type_put(&e, keycap_glyph(view.keyboard, view.shifted, key));
        if (!changed) return LIB_FULL;
        view.shifted = false;  // one-shot
    }
    view.caret = e.caret;
    view.composing = e.composing;
    if (!changed) return LIB_OK;
    // The caret alone does not change the matches, an open syllable does.
    bool text = strcmp(before.query, view.query) || before.composing != view.composing;
    if (!view.naming && text && !start_query())
    {
        // More than the search can fold (48 letters): keep the last line.
        view = before;
        if (!start_query()) library_home();
        return LIB_FULL;
    }
    view.revision++;
    return LIB_OK;
}

library_result_t library_type(int key)
{
    if (view.page != LIB_KEYBOARD || key < 0 || key >= CAP_COUNT) return LIB_ERROR;
    switch (key)
    {
    case CAP_SHIFT:
        view.shifted = !view.shifted;
        break;
    case CAP_LANGUAGE:
        view.keyboard = letters = view.keyboard == KBD_KO ? KBD_EN : KBD_KO;
        view.shifted = false;
        break;
    case CAP_SYMBOL:
        view.keyboard = view.keyboard == KBD_SYMBOL ? letters : KBD_SYMBOL;
        view.shifted = false;
        break;
    case CAP_OK:
    {
        type_edit_t e = {view.query, sizeof(view.query), view.caret, view.composing};
        bool open = view.composing;
        type_commit(&e);
        view.composing = false;
        if (view.naming) { view.revision++; return LIB_NAME; }
        // The last syllable is final now: search for exactly what is shown.
        if (open && query.open && !start_query()) return LIB_ERROR;
        change(LIB_RESULTS,0);
        return LIB_OK;
    }
    default:
        return edit(key);
    }
    view.revision++;
    return LIB_OK;
}

void library_focus(int key)
{
    if (view.page != LIB_KEYBOARD || key < 0 || key >= CAP_COUNT || key == view.key) return;
    view.key = key;
    view.revision++;
}

void library_caret(int at)
{
    if (view.page != LIB_KEYBOARD) return;
    type_edit_t e = {view.query, sizeof(view.query), view.caret, view.composing};
    bool open = view.composing;
    type_seek(&e, at);
    view.caret = e.caret;
    view.composing = false;
    if (open && !view.naming) (void)start_query();
    view.revision++;
}

// Arrow keys follow the drawn rows: across a row with wrap-around, and up
// or down to the key under the centre of the current one.
static int row_of(int key)
{
    return key < CAP_SHIFT ? key / 10 : key < CAP_LANGUAGE ? 3 : 4;
}

static void keyboard_move(int dx, int dy)
{
    static const uint8_t first[] = {0, 10, 20, CAP_SHIFT, CAP_LANGUAGE, CAP_COUNT};
    int k = view.key < 0 || view.key >= CAP_COUNT ? 0 : view.key, r = row_of(k);
    if (dx)
    {
        int n = first[r+1] - first[r];
        k = first[r] + ((k - first[r] + dx) % n + n) % n;
    }
    if (dy)
    {
        keycap_box_t box = keycap_box(k);
        int x = box.x + box.w / 2, best = -1, gap = 1 << 30;
        r = (r + (dy > 0 ? 1 : 4)) % 5;
        for (int i = first[r]; i < first[r+1]; i++)
        {
            keycap_box_t b = keycap_box(i);
            int d = x < b.x ? b.x - x : x >= b.x + b.w ? x - (b.x + b.w - 1) : 0;
            if (d < gap) { gap = d; best = i; }
        }
        k = best;
    }
    view.key = k;
}

void library_move(int dx,int dy)
{
    if (view.page == LIB_KEYBOARD) keyboard_move(dx, dy);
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
    if (view.page == LIB_KEYBOARD)
    {
        if (pos >= 0) library_focus(pos);
        return library_type(view.key);
    }
    if (pos < 0) pos = view.cursor;
    // Nothing was ever indexed, so an empty page offers to look for music.
    if (!view.count && !catalog_count() && view.page != LIB_LISTS && view.page != LIB_STARS && view.page != LIB_RECENT)
        return library_filling() ? LIB_OK : LIB_SCAN;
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
    // A playlist name is cancelled as a whole, back to the queue.
    if (view.naming) { library_name_end(); return true; }
    if (view.page == LIB_HOME) return true;
    if (view.page == LIB_RESULTS) change(LIB_KEYBOARD,0);
    else if (view.page == LIB_ALBUM) change(LIB_GROUPS,view.group);
    else library_home();
    return false;
}

bool library_step(void)
{
    if (catalog_busy()) catalog_step();
    else if (sync == SYNC_WANTED)
    {
        sync = SYNC_DONE;
        catalog_refresh();
    }
    // A name is being typed: the parked search catches up afterwards.
    const bool more = catalog_busy() || sync == SYNC_WANTED;
    if (view.naming) return more;
    if (seen_catalog != catalog_status()->revision)
    {
        seen_catalog = catalog_status()->revision;
        if (view.page == LIB_KEYBOARD || view.page == LIB_RESULTS)
        {
            if (!start_query()) library_home();
        }
        // The rows moved under an open group. The other pages stay put.
        else if (view.page == LIB_ALBUM) change(LIB_GROUPS,view.group);
        else library_refresh();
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
    return more || view.searching;
}
