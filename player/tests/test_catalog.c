#include "catalog.h"
#include "library.h"
#include "config.h"
#include "storage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
extern unsigned heap_requests;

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
    assert(library_view()->page==LIB_KEYBOARD);
    assert(library_select(8)==LIB_OK && library_select(4)==LIB_OK); // ㅈㅁ
    while(library_step()) assert(budget--);
    assert(library_view()->matches==1);
    assert(library_select(35)==LIB_OK && library_view()->count==1);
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
    assert(library_select(34)==LIB_OK && !strcmp(library_view()->query,"ㅈ"));
    assert(library_select(34)==LIB_OK && !*library_view()->query);
    assert(library_select(32)==LIB_OK && !strcmp(library_key(0),"A"));
    assert(library_select(0)==LIB_OK);
    while(library_step()) assert(budget--);
    assert(library_view()->matches==2);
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

void catalog_tests(void)
{
    assert(!chdir("build"));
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
    big();
    assert(!chdir(".."));
}
