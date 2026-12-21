#include "music_queue.h"
#include "playlist.h"
#include <stdlib.h>
#include <string.h>
#ifndef ARM_QUEUE_TEST
#include <stdio.h>
#endif

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
static int fail, allocs, frees;
static uint32_t pool[2][65536];
static int active[2];
void *__wrap_calloc(size_t n, size_t size)
{
    if (fail || n != 1 || size > sizeof(pool[0])) return NULL;
    for (int i = 0; i < 2; i++)
        if (!active[i])
        {
            active[i] = 1;
            allocs++;
            return memset(pool[i], 0, size);
        }
    return NULL;
}

void __wrap_free(void *p)
{
    for (int i = 0; i < 2; i++)
        if (p == pool[i] && active[i]) { active[i] = 0; frees++; }
}

static int visits, bad_row;
static bool get_row(const void *ctx,uint32_t i,song_t *item)
{
    visits++;
    if (bad_row && visits==bad_row) return false;
    *item=(song_t){.path=(i&1)?"sd:/album/02.mp3":"sd:/album/01.mp3"};
    if (ctx)
    {
        item->title=i==0?"첫 곡":"노래";
        item->album="여름";
        item->artist="가수";
        item->track=i+1;
        item->first=i*75;
        item->end=(i+1)*75;
    }
    return true;
}
extern int test_components(void);
static int test(void)
{
    int status = test_components();
    if (status) return status;
    music_queue_t q = {0};
    char name[] = "여름.mp3", path[512];
    entry_t entries[] = { {"dir",true}, {name,false}, {"x.flac",false}, {"\xff.mp3",false} };
    browser_t b = {.cwd="sd:/음악/", .entries=entries};
    CHECK(music_queue_replace(&q, &b, 0, 0) == -1);
    b.count = 4;
    CHECK(music_queue_replace(&q, &b, 0, 0) == -1);
    CHECK(music_queue_replace(&q, &b, -1, 0) == -1);
    CHECK(music_queue_replace(&q, &b, 4, 0) == -1);
    CHECK(music_queue_replace(&q, &b, 2, 1234) == 1);
    CHECK(q.count == 3 && q.slots[0].order == 1);
    name[0] = 'q';
    strcpy(b.cwd, "fat:/");
    music_queue_path(&q, 0, path);
    CHECK(!strcmp(path, "sd:/음악/여름.mp3"));
    music_queue_path(&q, 2, path);
    CHECK(!strcmp(path, "sd:/음악/\xff.mp3"));
    fail = 1;
    CHECK(music_queue_replace(&q, &b, 1, 0) == -1);
    fail = 0;
    CHECK(q.count == 3 && allocs == 1 && frees == 0);
    music_queue_path(&q, 0, path);
    CHECK(!strcmp(path, "sd:/음악/여름.mp3"));
    char longname[508];
    memset(longname, 'a', 507);
    longname[507] = 0;
    entries[1].name = longname;
    b.count = 2;
    CHECK(music_queue_replace(&q, &b, 1, 0) == -1);
    CHECK(q.count == 3 && frees == 0);
    longname[506] = 0;
    CHECK(music_queue_replace(&q, &b, 1, 42) == 0);
    music_queue_path(&q, 0, path);
    CHECK(strlen(path) == 511 && q.count == 1 && frees == 1);

    static entry_t large[10000];
    static char names[10000][sizeof("track-0001.mp3")];
    for (int i = 0; i < 10000; i++)
    {
        memcpy(names[i], "track-0000.mp3", sizeof names[i]);
        int v=i;
        for (int digit=9; digit>=6; --digit) { names[i][digit]='0'+v%10; v/=10; }
        large[i].name = names[i];
    }
    b.entries = large;
    b.count = 10000;
    strcpy(b.cwd, "fat:/Music/Collection/Album/");
    CHECK(music_queue_replace(&q, &b, 9999, 0) == 9999);
    CHECK(q.bytes == 10000 * (8 + sizeof("track-0001.mp3")) + strlen(b.cwd) + 1);
    for (int i = 0; i < q.count; i++) CHECK(q.slots[i].order == i);
    for (int s = 1; s <= 40; s++)
    {
        int first = (s * 1709) % q.count;
        mq_order(q.slots, q.count, first, s);
        CHECK(q.slots[0].order == first);
        for (int i = 0; i < q.count; i++)
            CHECK(q.slots[i].order < q.count && q.slots[q.slots[i].order].pos == i);
    }
    mq_order(q.slots, q.count, 0, 0);
    for (int i = 0; i < q.count; i++) CHECK(q.slots[i].order == i && q.slots[i].pos == i);
    CHECK(allocs == 3 && frees == 2);
    music_queue_t edited = {0};
    song_t added = {.path="fat:/Music/Collection/Album/new.mp3"};
    fail=1;
    CHECK(!playlist_edit(&q,&edited,&added,7,false,NULL) && !edited.count);
    fail=0;
    mq_order(q.slots,q.count,54,4567);
    CHECK(playlist_edit(&q,&edited,&added,7,true,NULL));
    CHECK(allocs==4 && edited.count==10001 && edited.bytes==q.bytes+8+sizeof("new.mp3"));
    CHECK(edited.slots[7].order==10000 && edited.slots[10000].pos==7);
    for (int i=0;i<q.count;++i)
    {
        CHECK(edited.slots[i+(i>=7)].order==q.slots[i].order);
        CHECK(edited.slots[edited.slots[i].pos].order==i);
    }
    music_queue_path(&edited,10000,path);
    CHECK(!strcmp(path,added.path));
    free(q.slots); q=(music_queue_t){0};
    CHECK(playlist_edit(&edited,&q,NULL,7,true,NULL));
    CHECK(allocs==5 && frees==3 && q.count==10000);
    for(int i=0;i<q.count;++i)
    {
        music_queue_path(&q,i,path);
        CHECK(!strcmp(path+strlen(b.cwd),names[i]));
        CHECK(q.slots[q.slots[i].order].pos==i);
    }
    free(edited.slots);
    edited=(music_queue_t){0};
    CHECK(playlist_collect(&edited,NULL,1000,get_row,NULL));
    CHECK(allocs==6 && visits==2000 && !edited.clips && edited.count==1000);
    music_slot_t *original=edited.slots;
    free(q.slots); q.slots=NULL;
    fail=1;
    CHECK(!playlist_collect(&edited,&q,2000,get_row,NULL) && edited.slots==original);
    fail=0;
    for (int i=1;i<=2;i++)
    {
        visits=0; bad_row=1500+(i-1)*2000;
        CHECK(!playlist_collect(&edited,&q,2000,get_row,NULL));
        CHECK(edited.slots==original && edited.count==1000 && edited.clips==NULL);
    }
    bad_row=0;
    CHECK(playlist_collect(&edited,&q,2000,get_row,NULL) && edited.clips);
    CHECK(allocs==8 && frees==7 && edited.count==2000);
    song_t last;
    song_at(&edited,1999,&last,path);
    CHECK(last.first==1999*75 && last.end==2000*75 && last.track==2000);
    CHECK(!strcmp(last.path,"sd:/album/02.mp3") && !strcmp(last.title,"노래") &&
          !strcmp(last.album,"여름") && !strcmp(last.artist,"가수"));
    free(edited.slots);
    CHECK(allocs==frees);
#ifndef ARM_QUEUE_TEST
    printf("10000 shuffled tracks: one allocation per edit, %u bytes after removal\n",q.bytes);
    printf("10000 tracks: %u bytes, 1 allocation per replacement, 0 per shuffle\n", q.bytes);
#endif
    return 0;
}

#ifdef ARM_QUEUE_TEST
void _start(void)
{
    register uint32_t status __asm__("r0") = test();
    register uint32_t syscall __asm__("r7") = 1;
    __asm__ volatile("svc 0" : : "r"(status), "r"(syscall) : "memory");
    __builtin_unreachable();
}
#else
int main(void) { return test(); }
#endif
