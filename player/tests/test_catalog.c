#include "catalog.h"
#include "library.h"
#include "config.h"
#include "storage.h"
#include "keycaps.h"
#include "browser.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
extern unsigned heap_requests, refuse_realloc;

// Storage faults: a folder that cannot be opened, one that breaks off while
// it is read, and a card that left ("fat:").
static const char *no_open = "", *no_read = "", *gone = "";
static char listing[512];
static bool is_gone(const char *path) { return *gone && !strncmp(path, gone, strlen(gone)); }

DIR *__real_opendir(const char *path);
DIR *__wrap_opendir(const char *path)
{
    if (!strcmp(path, no_open) || is_gone(path)) { errno = EIO; return NULL; }
    snprintf(listing, sizeof(listing), "%s", path);
    return __real_opendir(path);
}

struct dirent *__real_readdir(DIR *dir);
struct dirent *__wrap_readdir(DIR *dir)
{
    if (!strcmp(listing, no_read) || is_gone(listing)) { errno = EIO; return NULL; }
    return __real_readdir(dir);
}

FILE *__real_fopen(const char *path, const char *how);
FILE *__wrap_fopen(const char *path, const char *how)
{
    if (is_gone(path)) { errno = EIO; return NULL; }
    return __real_fopen(path, how);
}

static unsigned run(void)
{
    unsigned steps = 0;
    while (catalog_busy()) { catalog_step(); assert(++steps < 50000); }
    assert(catalog_status()->phase == CAT_DONE);
    return steps;
}

static void order_check(void)
{
    int n = catalog_count();
    unsigned char *seen = malloc(n);
    for (int kind = 0; kind < 4; kind++)
    {
        memset(seen,0,n);
        const char *last = "";
        for (int p=0; p<n; p++)
        {
            int index=catalog_index(kind,p);
            assert(index>=0 && index<n && !seen[index]);
            seen[index]=1;
            const char *field = catalog_field(index,kind);
            assert(strcasecmp(last,field)<=0);
            last=field;
        }
        int groups = catalog_groups(kind);
        assert(groups > 0 && groups <= n);
        for (int i = 0; i < groups; i++) assert(catalog_boundary(kind,i) < catalog_boundary(kind,i+1));
        assert(catalog_boundary(kind,groups) == n);
    }
    free(seen);
}

static unsigned callbacks;
static void count_pump(void) { callbacks++; }
static bool sorted_item(const void *ctx,uint32_t i,song_t *item)
{
    if (!catalog_song(catalog_index(SORT_TITLE,(int)i),item)) return false;
    item->artist=item->album=NULL;
    item->track=0;
    return true;
}

static void compare_queues(int count)
{
    song_list_t legacy={0};
    music_queue_t before={0},after={0};
    for (int i=0;i<count;i++)
    {
        song_t song;
        assert(sorted_item(NULL,(uint32_t)i,&song) && song_add(&legacy,&song));
    }
    // Reconstruct the pre-v0.35 requested bytes, excluding allocator
    // bookkeeping and transient copies inside realloc.
    size_t staging=legacy.size+legacy.cap*(sizeof(music_clip_t)+sizeof(uint32_t));
    assert(song_finish(&legacy,&before) && !legacy.rows && !legacy.text);
    song_free(&legacy);
    callbacks=0;
    assert(playlist_collect(&after,NULL,count,sorted_item,count_pump));
    assert(callbacks==2*(unsigned)(count/128));
    assert(before.count==after.count && before.bytes==after.bytes &&
           !memcmp(before.slots,after.slots,before.bytes));
    fprintf(stderr,"Queue %d records: staging plus queue %zu -> %u bytes, byte-identical, pumps=%u\n",
            count,staging+before.bytes,after.bytes,callbacks);
    const char *path="sd:/_dsimusic/large.m3u8";
    unlink(path);
    callbacks=0;
    store_set_pump(count_pump);
    unsigned initial=heap_requests;
    assert(playlist_export(path,&after));
    unsigned requests=heap_requests-initial;
    struct stat st;
    assert(!requests && !stat(path,&st) && st.st_size>900000);
    assert(callbacks==2*((st.st_size+8191)/8192));
    store_set_pump(NULL);
    free(before.slots);
    before=(music_queue_t){0};
    assert(playlist_load(path,&before,NULL));
    assert(before.count==after.count && before.bytes==after.bytes &&
           !memcmp(before.slots,after.slots,before.bytes));
    fprintf(stderr,"Playlist %d records: %lu bytes, %u heap requests, %u pumps, byte-identical round trip\n",
            count,(unsigned long)st.st_size,requests,callbacks);
    free(before.slots);
    assert(!unlink(path));
    free(after.slots);
}

static void big(void)
{
    enum { COUNT = 20000 };
    size_t base=16+24*COUNT;
    uint32_t *h=calloc(1,base+COUNT*80);
    assert(h);
    memcpy(h,"MUS1",4);
    h[1]=COUNT;
    char *pool=(char *)h+base;
    unsigned at=1;
    for (unsigned i=0; i<COUNT; i++)
    {
        uint32_t *r=h+4+i*6;
        r[0]=at;
        at+=sprintf(pool+at,"sd:/Music/song-%05u.mp3",COUNT-i)+1;
        r[1]=at;
        at+=sprintf(pool+at,"Title %05u",COUNT-i)+1;
        r[2]=at;
        at+=sprintf(pool+at,"Artist %02u",i%37)+1;
        r[3]=at;
        at+=sprintf(pool+at,"Album %03u",i%200)+1;
        r[4]=at;
        at+=sprintf(pool+at,"Genre %u",i%7)+1;
        r[5]=(i%100)<<16;
    }
    assert(at<COUNT*80);
    h[2]=at;
    assert(music_index_valid(h,base+at));
    uint32_t first=h[4]; h[4]=at+1;
    assert(!music_index_valid(h,base+at));
    h[4]=first;
    assert(store_save("sd:/_dsimusic/library.dat",h,base+at));
    free(h);
    catalog_init();
    unsigned steps=run();
    assert(catalog_count()==COUNT && catalog_status()->resumed && catalog_groups(SORT_ARTIST)==37 &&
           catalog_groups(SORT_ALBUM)==200 && catalog_groups(SORT_GENRE)==7);
    order_check();
    music_query_t q={0};
    assert(music_query(&q,"title 10000"));
    int found=0;
    for(int i=0;i<COUNT;i++) if(catalog_match(i,&q)) found++;
    assert(found==1);
    compare_queues(COUNT);
    fprintf(stderr,"Library: %u staged sort steps, %u serialized bytes for 20000 generated records\n",
            steps,catalog_status()->bytes);
    // Create a fully independent large cache from the four public views.
    // Exercise the on-disk layout, including the required odd-byte pad.
    const char *file="sd:/_dsimusic/library.dat";
    size_t data_n;
    char *index=store_read(file,4u<<20,&data_n,0);
    assert(index && data_n==base+at && (data_n&1) && !catalog_status()->cached_order);
    size_t total=data_n+1+4+8*COUNT;
    index=realloc(index,total);
    assert(index);
    index[data_n]=0;
    memcpy(index+data_n+1,"ORD1",4);
    uint16_t *orders=(uint16_t *)(index+data_n+5);
    for (int key=0;key<4;key++)
        for (int j=0;j<COUNT;j++) orders[key*COUNT+j]=catalog_index(key,j);
    assert(store_save(file,index,total));
    catalog_init();
    assert(catalog_step() && !catalog_count());
    catalog_cancel();
    assert(!catalog_busy() && !catalog_count());
    catalog_init();
    unsigned fast=run();
    assert(fast*10<steps && catalog_status()->cached_order && catalog_status()->bytes==total);
    order_check();
    assert(catalog_groups(SORT_ARTIST)==37 && catalog_groups(SORT_ALBUM)==200 && catalog_groups(SORT_GENRE)==7);
    for (int key=0;key<4;key++)
        for (int j=0;j<COUNT;j++) assert(orders[key*COUNT+j]==catalog_index(key,j));
    // A good file checksum is insufficient proof of valid order or indexes.
    for (int bad=0;bad<3;bad++)
    {
        int k=bad ? 4*COUNT-2 : 0;
        unsigned a=orders[k], b=orders[k+1];
        orders[k]=bad==0 ? COUNT : b;
        if (bad==1) orders[k+1]=a;
        assert(store_save(file,index,total));
        orders[k]=a; orders[k+1]=b;
        catalog_init();
        assert(run()>=steps && !catalog_status()->cached_order);
        order_check();
        assert(catalog_count()==COUNT && catalog_groups(SORT_ARTIST)==37 &&
               catalog_groups(SORT_ALBUM)==200 && catalog_groups(SORT_GENRE)==7);
        for (int key=0;key<4;key++)
            for (int j=0;j<COUNT;j++) assert(orders[key*COUNT+j]==catalog_index(key,j));
    }
    for (int bad=0;bad<3;bad++)
    {
        index[data_n]=bad==0?1:0;
        index[data_n+1]=bad==1?'X':'O';
        assert(store_save(file,index,bad==2?total-1:total));
        catalog_init();
        assert(!catalog_busy() && !catalog_count() && catalog_status()->phase==CAT_ERROR);
    }
    fprintf(stderr,"Cached order: %u -> %u steps, %zu -> %zu bytes, 4 views matched, 6 corrupt inputs handled\n",
            steps,fast,data_n,total);
    free(index);
    catalog_free();
}

// Keys, caret and the live search on the real catalog ("MP3 제목", 2 songs).
static void keyboard_flow(int *budget)
{
    const library_view_t *v=library_view();
    char saved[sizeof(v->query)];
    snprintf(saved,sizeof(saved),"%s",v->query);
    assert(library_type(CAP_LEFT)==LIB_OK && v->caret==3 && !v->composing);
    assert(library_type(CAP_RIGHT)==LIB_OK && v->caret==6);
    assert(library_type(CAP_RIGHT)==LIB_OK && v->caret==6);
    // Dpad focus follows the drawn rows and wraps.
    library_focus(0);
    library_move(-1,0);
    assert(v->key==9);
    library_move(0,-1);
    assert(v->key==CAP_OK);
    library_move(0,1);
    assert(v->key==8);  // the key under the centre of OK
    library_focus(CAP_SHIFT);
    library_move(0,1);
    assert(v->key==CAP_LANGUAGE);
    library_move(1,0);
    assert(v->key==CAP_SYMBOL);
    library_move(0,-1);
    assert(v->key==32);
    library_focus(CAP_SPACE);
    library_move(0,-1);
    assert(v->key==34);
    library_move(0,-1);
    assert(v->key==24);
    library_move(0,-1);
    library_move(0,-1);
    assert(v->key==4);
    library_move(0,-1);
    assert(v->key==CAP_SPACE);
    // Mixed text, symbols and shift: one-shot, then back to the letters.
    assert(library_type(CAP_SYMBOL)==LIB_OK && v->keyboard==KBD_SYMBOL);
    assert(library_type(CAP_SHIFT)==LIB_OK && library_type(14)==LIB_OK && !v->shifted);
    assert(library_type(14)==LIB_OK && !strcmp(v->query,"ㅈㅁ<["));
    assert(library_type(CAP_SYMBOL)==LIB_OK && v->keyboard==KBD_KO);
    while(library_step()) assert((*budget)--);
    assert(v->matches==0);
    assert(library_type(CAP_DEL)==LIB_OK && library_type(CAP_DEL)==LIB_OK && !strcmp(v->query,"ㅈㅁ"));
    // Compose 제 → 젬 → 제모: every state keeps "MP3 제목".
    library_caret(3);
    assert(v->caret==3 && !v->composing);
    assert(library_type(CAP_DEL)==LIB_OK && !strcmp(v->query,"ㅁ") && !v->caret);
    assert(library_type(CAP_DEL)==LIB_OK && !strcmp(v->query,"ㅁ"));
    library_caret(99);
    assert(v->caret==3 && library_type(CAP_DEL)==LIB_OK && !*v->query);
    static const int jamo[]={11,19,20,25};    // ㅈ ㅔ ㅁ ㅗ
    static const char *const shown[]={"ㅈ","제","젬","제모"};
    for (int i=0;i<4;i++)
    {
        assert(library_type(jamo[i])==LIB_OK && !strcmp(v->query,shown[i]) && v->composing);
        while(library_step()) assert((*budget)--);
        assert(v->matches==1);
    }
    assert(library_type(CAP_SPACE)==LIB_OK && !v->composing);
    while(library_step()) assert((*budget)--);
    assert(v->matches==0);
    for (int i=0;i<5;i++) assert(library_type(CAP_DEL)==LIB_OK);
    assert(!*v->query);
    // The search folds at most 48 letters: the 49th is refused, kept as is.
    assert(library_type(CAP_LANGUAGE)==LIB_OK);
    for (int i=0;i<48;i++) assert(library_type(20)==LIB_OK);
    assert(library_type(20)==LIB_FULL && strlen(v->query)==48 && v->caret==48);
    while(library_step()) assert((*budget)--);
    while (*v->query) assert(library_type(CAP_DEL)==LIB_OK);
    assert(library_type(CAP_LANGUAGE)==LIB_OK && v->keyboard==KBD_KO);
    for (const char *p=saved; *p; p+=3)
        for (int i=10;i<38;i++)
            if (!strncmp(library_key(i),p,3)) { assert(library_type(i)==LIB_OK); break; }
    assert(!strcmp(v->query,saved));
    while(library_step()) assert((*budget)--);
    assert(v->matches==1);
}

static void user_flow(void)
{
    unlink("sd:/_dsimusic/favorites.dat");
    unlink("sd:/_dsimusic/favorites.dat.bak");
    unlink("sd:/_dsimusic/recent.dat");
    unlink("sd:/_dsimusic/recent.dat.bak");
    library_init();
    int budget=1000;
    while (library_step()) assert(budget--);
    assert(library_view()->page==LIB_HOME && library_view()->count==8 && catalog_count()==2);
    assert(library_select(1)==LIB_OK && library_view()->page==LIB_GROUPS);
    assert(library_select(0)==LIB_OK && library_view()->page==LIB_ALBUM);
    assert(library_view()->count==2 && !library_back() && !library_back());
    library_search();
    assert(library_view()->page==LIB_KEYBOARD && library_view()->keyboard==KBD_KO && !library_view()->naming);
    assert(library_select(11)==LIB_OK && library_select(20)==LIB_OK); // ㅈㅁ
    assert(!strcmp(library_view()->query,"ㅈㅁ") && library_view()->caret==6 && library_view()->composing);
    assert(library_view()->key==20);
    while(library_step()) assert(budget--);
    assert(library_view()->matches==1);
    keyboard_flow(&budget);
    assert(library_type(CAP_OK)==LIB_OK && library_view()->count==1 && !library_view()->composing);
    int count=0;
    assert(!strcmp(library_row(0,&count),"MP3 제목"));
    song_t selected;
    assert(library_song(0,&selected));
    assert(collection_star(&selected) && collection_contains(&selected));
    assert(library_select(0)==LIB_PLAY && player_queue_len()==1);
    now_playing_t np;
    player_now(&np);
    assert(np.state==PS_PLAYING && !strcmp(np.info.tags.title,"MP3 제목"));
    collection_observe(&np);
    collection_observe(&np);
    assert(collection_count(HISTORY)==1 && collection_count(STARS)==1);
    player_toggle_pause();
    player_now(&np);
    np.first_cd=35;
    collection_observe(&np);
    assert(collection_count(HISTORY)==1);
    np.state=PS_PLAYING;
    collection_observe(&np);
    assert(collection_count(HISTORY)==2 && collection_save());
    assert(!library_back() && library_view()->page==LIB_KEYBOARD);
    assert(library_type(CAP_DEL)==LIB_OK && !strcmp(library_view()->query,"ㅈ"));
    assert(library_type(CAP_DEL)==LIB_OK && !*library_view()->query && !library_view()->caret);
    assert(library_type(CAP_LANGUAGE)==LIB_OK && library_view()->keyboard==KBD_EN && !strcmp(library_key(10),"q"));
    assert(library_select(20)==LIB_OK && !strcmp(library_view()->query,"a"));
    while(library_step()) assert(budget--);
    assert(library_view()->matches==2);
    // A playlist name is typed over the search and leaves it as it was.
    library_name();
    const library_view_t *v=library_view();
    assert(v->naming && v->page==LIB_KEYBOARD && !*v->query && !v->caret && !v->searching);
    assert(library_type(10)==LIB_OK && library_type(CAP_SHIFT)==LIB_OK && v->shifted);
    assert(library_type(11)==LIB_OK && !v->shifted && !strcmp(v->query,"ㅂㅉ"));
    assert(library_type(CAP_OK)==LIB_NAME && v->naming && !v->composing);
    while(library_step()) assert(budget--);
    assert(v->naming && v->matches==2);
    assert(library_back() && !v->naming && v->page==LIB_KEYBOARD && !strcmp(v->query,"a") && v->matches==2);
    library_name();
    library_home();
    assert(!v->naming && v->page==LIB_HOME && !strcmp(v->query,"a"));
    library_search();
    assert(v->page==LIB_KEYBOARD && v->caret==1);
    while(library_step()) assert(budget--);
    library_free();
    library_init();
    while(library_step()) assert(budget--);
    assert(collection_count(HISTORY)==2 && collection_count(STARS)==1);
    assert(library_select(4)==LIB_OK && library_view()->count==1);
    assert(library_song(0,&selected) && collection_star(&selected));
    library_refresh();
    assert(library_view()->count==0 && collection_save());
    assert(player_remove(0));
    library_free();
    library_init();
    assert(!collection_count(STARS));
    library_free();
}

// A DS and a DSi build sharing one card: the DS build writes <drive>/_dsmusic.
// The DSi build hides it only at sd:/ and fat:/ roots, in any letter case, and
// keeps a user's nested _dsmusic folders. The DS data itself is left alone.
static const char *const ds_files[] = {
    "sd:/_DSMusic/favorites.txt", "sd:/_DSMusic/held.flac", "fat:/_dsmusic/held.mp3",
    "fat:/Music/_dsmusic/kept.flac", "sd:/Keep/_DSMUSIC/kept.mp3",
};
static const char *const ds_dirs[] = {
    "sd:/_DSMusic", "fat:/_dsmusic", "fat:/Music/_dsmusic", "sd:/Keep/_DSMUSIC", "sd:/Keep",
};

static void ds_clean(void)
{
    for (unsigned i = 0; i < sizeof(ds_files) / sizeof(*ds_files); i++) unlink(ds_files[i]);
    for (unsigned i = 0; i < sizeof(ds_dirs) / sizeof(*ds_dirs); i++) rmdir(ds_dirs[i]);
}

static void ds_copy(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb"), *out = fopen(to, "wb");
    assert(in && out);
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) assert(fwrite(buf, 1, n, out) == n);
    assert(!fclose(in) && !fclose(out));
}

static int ds_listed(browser_t *b, const char *path, const char *name, bool dir)
{
    assert(browser_open(b, path));
    int hits = 0;
    for (int i = 0; i < b->count; i++)
        if (!strcasecmp(b->entries[i].name, name)) { assert(b->entries[i].dir == dir); hits++; }
    return hits;
}

static int ds_indexed(const char *part)
{
    int hits = 0;
    for (int i = 0; i < catalog_count(); i++)
        if (strstr(catalog_path(i), part)) hits++;
    return hits;
}

static void ds_shared_card(void)
{
    ds_clean();
    const char *dirs[] = { "sd:/_DSMusic", "fat:/_dsmusic", "fat:/Music/_dsmusic", "sd:/Keep", "sd:/Keep/_DSMUSIC" };
    for (unsigned i = 0; i < sizeof(dirs) / sizeof(*dirs); i++) assert(!mkdir(dirs[i], 0777));
    FILE *f = fopen("sd:/_DSMusic/favorites.txt", "wb");
    assert(f && fputs("fat:/Music/2.mp3\n", f) >= 0 && !fclose(f));
    ds_copy("sd:/a.flac", "sd:/_DSMusic/held.flac");
    ds_copy("fat:/Music/2.mp3", "fat:/_dsmusic/held.mp3");
    ds_copy("sd:/a.flac", "fat:/Music/_dsmusic/kept.flac");
    ds_copy("sd:/b.mp3", "sd:/Keep/_DSMUSIC/kept.mp3");

    browser_t b = {0};
    assert(!ds_listed(&b, "sd:/", "_dsmusic", true) && !ds_listed(&b, "fat:/", "_dsmusic", true));
    assert(!ds_listed(&b, "sd:/", "_dsimusic", true));
    assert(ds_listed(&b, "sd:/", "Keep", true) == 1 && ds_listed(&b, "sd:/", "a.flac", false) == 1);
    assert(ds_listed(&b, "fat:/", "Music", true) == 1);
    assert(ds_listed(&b, "fat:/Music/", "_dsmusic", true) == 1);
    assert(ds_listed(&b, "sd:/Keep", "_dsmusic", true) == 1);
    // Opening the DS folder by path still works; it is only kept off the root list.
    assert(ds_listed(&b, "sd:/_DSMusic", "held.flac", false) == 1);
    browser_close(&b);

    assert(catalog_start(""));
    run();
    assert(catalog_count() == 6 && catalog_status()->skipped == 1);
    assert(!ds_indexed("held.") && ds_indexed("kept.") == 2);
    assert(ds_indexed("fat:/Music/_dsmusic/kept.flac") == 1 && ds_indexed("sd:/Keep/_DSMUSIC/kept.mp3") == 1);
    order_check();
    assert(catalog_start("sd:/"));
    run();
    assert(catalog_count() == 3 && !ds_indexed("held.") && ds_indexed("kept.") == 1);
    assert(catalog_start("fat:/"));
    run();
    assert(catalog_count() == 3 && !ds_indexed("held.") && ds_indexed("kept.") == 1);
    // A scan rooted inside the DS folder is the user's explicit choice.
    assert(catalog_start("fat:/_dsmusic/"));
    run();
    assert(catalog_count() == 1 && ds_indexed("held.mp3") == 1);
    catalog_free();

    struct stat st;
    assert(!stat("sd:/_DSMusic/favorites.txt", &st) && st.st_size == 17);
    assert(!stat("sd:/_DSMusic/held.flac", &st) && !stat("fat:/_dsmusic/held.mp3", &st));
    ds_clean();
    assert(stat("sd:/_DSMusic", &st) && stat("fat:/_dsmusic", &st) && stat("sd:/Keep", &st));
}

static void settle(void)
{
    int budget = 60000;
    while (library_step()) assert(budget--);
    assert(!catalog_busy() && !library_filling());
}

// Close and open the library as one more run of the program would.
static void again(void)
{
    library_free();
    library_init();
    library_sync();
    settle();
}

static void check_again(void)
{
    library_changed();
    library_sync();
    settle();
}

static int hits_of(const char *text)
{
    music_query_t q = {0};
    assert(music_query(&q, text));
    int n = 0;
    for (int i = 0; i < catalog_count(); i++) if (catalog_match(i, &q)) n++;
    return n;
}

static ino_t index_file(void)
{
    struct stat st;
    return stat("sd:/_dsimusic/library.dat", &st) ? 0 : st.st_ino;
}

// Nobody has to ask for the first scan, and later changes are picked up.
static void automatic_scan(void)
{
    const catalog_status_t *s = catalog_status();
    const library_view_t *v = library_view();
    unlink("sd:/_dsimusic/library.dat");
    unlink("sd:/_dsimusic/library.dat.bak");
    library_init();
    int count;
    assert(!library_step() && !catalog_count() && s->phase == CAT_IDLE && !library_filling());
    // Search opened first: the matches arrive with the list.
    library_sync();
    library_search();
    assert(library_filling() && !library_scanning());
    assert(library_type(11) == LIB_OK && library_type(20) == LIB_OK && !v->matches);
    assert(library_step() && library_scanning() && s->automatic && !s->quiet);
    settle();
    assert(catalog_count() == 4 && s->phase == CAT_DONE && !s->unread && !s->partial && s->skipped == 1);
    assert(v->page == LIB_KEYBOARD && v->matches == 1 && index_file());
    library_home();
    assert(!strcmp(library_row(7, &count), "전체 다시 찾기"));

    // The next run loads the list, finds nothing new and leaves the file alone.
    ino_t file = index_file();
    again();
    assert(catalog_count() == 4 && s->revision == 1 && s->quiet && s->phase == CAT_DONE && s->found == 4);
    assert(index_file() == file);
    // Once per run.
    library_sync();
    assert(!library_step());

    // One new file: only that one is read, the open page stays.
    ds_copy("sd:/a.flac", "sd:/새 노래.flac");
    assert(library_select(0) == LIB_OK && v->page == LIB_TITLES);
    library_move(0, 2);
    check_again();
    assert(catalog_count() == 5 && s->revision == 2 && s->quiet && s->phase == CAT_DONE);
    assert(v->page == LIB_TITLES && v->count == 5 && v->cursor == 2);
    assert(hits_of("ㅅㄴㄹ") == 1 && hits_of("ㅎㄱ") == 3 && hits_of("ㅈㅁ") == 1);
    order_check();
    file = index_file();
    again();
    assert(catalog_count() == 5 && s->revision == 1 && index_file() == file);
    // A removed file leaves the list. An open group returns to its list.
    assert(!unlink("sd:/새 노래.flac"));
    assert(library_select(1) == LIB_OK && library_select(0) == LIB_OK && v->page == LIB_ALBUM);
    check_again();
    assert(catalog_count() == 4 && v->page == LIB_GROUPS && hits_of("ㅎㄱ") == 2);
    order_check();

    // A folder that cannot be read never removes its tracks behind the user's back.
    no_open = "fat:/Music/가나다/";
    check_again();
    assert(catalog_count() == 4 && s->unread == 1 && s->phase == CAT_DONE);
    ds_copy("sd:/a.flac", "sd:/new.flac");
    check_again();
    assert(catalog_count() == 5 && s->unread == 1 && ds_indexed("한글.flac") == 1);
    // The user's own scan lists what can be read, and says what is missing.
    assert(library_scan(""));
    settle();
    assert(catalog_count() == 4 && s->unread == 1 && !s->automatic && s->phase == CAT_DONE && !ds_indexed("한글.flac"));
    no_open = "";
    no_read = "fat:/Music/가나다/";
    assert(library_scan(""));
    settle();
    assert(catalog_count() == 4 && s->unread == 1 && s->phase == CAT_DONE);
    no_read = "";
    check_again();
    assert(catalog_count() == 5 && !s->unread && ds_indexed("한글.flac") == 1);

    // Without the cartridge its tracks keep their place, deleted ones do not.
    assert(!unlink("sd:/new.flac"));
    gone = "fat:";
    check_again();
    assert(catalog_count() == 4 && ds_indexed("fat:/") == 2 && !ds_indexed("new.flac"));
    gone = "";
    // The cartridge leaves in the middle of a scan: the old list stays.
    assert(library_scan(""));
    while (!s->found) assert(library_step());
    gone = "fat:";
    settle();
    assert(s->phase == CAT_ERROR && s->unread && catalog_count() == 4 && ds_indexed("fat:/") == 2);
    gone = "";
    // Before anything on it was found.
    assert(library_scan(""));
    assert(library_step());
    no_read = "fat:/";
    settle();
    assert(s->phase == CAT_ERROR && catalog_count() == 4);
    no_read = "";
    check_again();
    assert(s->phase == CAT_DONE && catalog_count() == 4);

    // Large folders that never hold the user's music.
    assert(!mkdir("sd:/Nintendo 3DS", 0777) && !mkdir("sd:/$RECYCLE.BIN", 0777));
    ds_copy("sd:/b.mp3", "sd:/Nintendo 3DS/x.mp3");
    ds_copy("sd:/b.mp3", "sd:/$RECYCLE.BIN/x.mp3");
    check_again();
    assert(catalog_count() == 4 && !ds_indexed("x.mp3"));
    assert(!unlink("sd:/Nintendo 3DS/x.mp3") && !unlink("sd:/$RECYCLE.BIN/x.mp3"));
    assert(!rmdir("sd:/Nintendo 3DS") && !rmdir("sd:/$RECYCLE.BIN"));

    // No memory: part of the list for a first scan, never less than before.
    assert(!mkdir("sd:/many", 0777));
    char name[40];
    for (int i = 0; i < 70; i++)
    {
        snprintf(name, sizeof(name), "sd:/many/%02d.flac", i);
        assert(!link("sd:/a.flac", name));
    }
    for (int late = 0; late < 2; late++)
    {
        library_free();
        assert(!unlink("sd:/_dsimusic/library.dat"));
        unlink("sd:/_dsimusic/library.dat.bak");
        library_init();
        library_sync();
        unsigned stop = late ? 74 : 64;
        while (s->found < stop) assert(library_step());
        refuse_realloc = 1;
        settle();
        assert(s->phase == CAT_DONE && s->partial && catalog_count() >= 32 && catalog_count() < 74);
        refuse_realloc = 0;
        order_check();
    }
    assert(library_scan(""));
    settle();
    assert(catalog_count() == 74 && !s->partial);
    assert(library_scan(""));
    while (s->found < 64) assert(library_step());
    refuse_realloc = 1;
    settle();
    refuse_realloc = 0;
    assert(s->phase == CAT_ERROR && catalog_count() == 74);
    for (int i = 0; i < 70; i++)
    {
        snprintf(name, sizeof(name), "sd:/many/%02d.flac", i);
        assert(!unlink(name));
    }
    assert(!rmdir("sd:/many"));
    // A check behind the list fails without a word.
    library_changed();
    library_sync();
    assert(library_step() && s->quiet);
    while (s->found < 4) assert(library_step());
    for (int i = 0; i < 100 && library_step(); i++) refuse_realloc = 1000;
    refuse_realloc = 0;
    assert(s->phase == CAT_DONE && catalog_count() == 74);
    check_again();
    assert(catalog_count() == 4);

    // Stop, pause and the user's own scan.
    library_changed();
    library_sync();
    assert(library_step() && s->quiet && !library_scanning());
    assert(!strcmp(library_row(0, &count), library_row(0, &count)) && catalog_count() == 4);
    assert(library_scan("") && library_scanning() && !s->quiet);    // not a stop
    assert(!library_pause() && library_scanning());
    assert(library_scan("") && !catalog_busy() && s->phase == CAT_CANCELLED && catalog_count() == 4);
    library_changed();
    library_sync();
    assert(library_step() && library_pause() && !catalog_busy() && s->phase == CAT_DONE);
    assert(library_step() && catalog_busy() && s->quiet);           // taken up again
    settle();
    library_free();

    // A damaged index is replaced, and an empty page can start a scan.
    assert(store_save("sd:/_dsimusic/library.dat", "MUS1 damaged, not an index", 26));
    library_init();
    assert(s->phase == CAT_ERROR && !catalog_count());
    assert(library_select(0) == LIB_OK && v->page == LIB_TITLES && !v->count);
    assert(library_select(-1) == LIB_SCAN);
    library_sync();
    assert(library_select(-1) == LIB_OK && library_step() && library_scanning());
    assert(library_scan("") && !catalog_busy() && !library_filling() && library_select(-1) == LIB_SCAN);
    assert(library_scan(""));
    settle();
    assert(v->page == LIB_TITLES && v->count == 4 && s->phase == CAT_DONE);
    library_free();
}

void catalog_tests(void)
{
    assert(!chdir("build"));
    ds_clean();
    config_set_root("sd:/");
    assert(catalog_start(""));
    run();
    assert(catalog_count()==4 && catalog_status()->skipped==1);
    order_check();
    assert(catalog_groups(SORT_ARTIST)==2 && catalog_groups(SORT_GENRE)==2);
    music_query_t q={0};
    assert(music_query(&q,"ㅎㄱ"));
    int hits=0;
    for(int i=0;i<4;i++) if(catalog_match(i,&q)) hits++;
    assert(hits==2);
    assert(music_query(&q,"ㅈㅁ"));
    hits=0;
    for(int i=0;i<4;i++) if(catalog_match(i,&q)) hits++;
    assert(hits==1);
    assert(catalog_start("fat:/Music/"));
    assert(catalog_step());
    catalog_cancel();
    assert(!catalog_busy() && catalog_count()==4 && catalog_status()->phase==CAT_CANCELLED);
    assert(catalog_start("sd:/missing"));
    assert(!catalog_step() && catalog_count()==4 && catalog_status()->phase==CAT_ERROR);
    assert(catalog_start("fat:/Music"));
    run();
    assert(catalog_count()==2 && !strcmp(catalog_root(),"fat:/Music"));
    catalog_free();
    catalog_init();
    assert(catalog_busy());
    run();
    assert(catalog_count()==2 && catalog_status()->resumed && catalog_status()->cached_order);
    order_check();
    catalog_free();
    user_flow();
    automatic_scan();
    ds_shared_card();
    big();
    assert(!chdir(".."));
}
