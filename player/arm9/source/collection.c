// Favorites and recent play history are independent of the current index.
// Every entry owns only its strings and its CD-frame range, never a decoder.
#include "collection.h"
#include "config.h"
#include "storage.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_STARS 1024
#define MAX_RECENT 64
typedef struct {
    song_t **songs;
    int count, cap;
    bool dirty;
} shelf_data_t;

static song_t *stars[MAX_STARS], *history[MAX_RECENT];
static shelf_data_t shelves[] = { {stars,0,MAX_STARS,false}, {history,0,MAX_RECENT,false} };
static unsigned revision;

static int find(const shelf_data_t *s, const song_t *item)
{
    if (!item || !item->path) return -1;
    for (int i = 0; i < s->count; i++)
    {
        const song_t *v = s->songs[i];
        if (v->first == item->first && v->end == item->end && !strcasecmp(v->path, item->path))
            return i;
    }
    return -1;
}

static void erase(shelf_data_t *s, int i)
{
    free(s->songs[i]);
    s->count--;
    memmove(s->songs + i, s->songs + i + 1, (s->count - i) * sizeof(song_t *));
    s->dirty = true;
    revision++;
}

static bool insert(shelf_data_t *s, const song_t *item, bool newest)
{
    if (!item || !item->path || !*item->path || (!newest && s->count == s->cap)) return false;
    const char *fields[] = {item->path,item->title,item->artist,item->album};
    size_t size = 0;
    for (int i = 0; i < 4; i++)
    {
        if (!fields[i]) fields[i] = "";
        size_t n = strlen(fields[i]);
        if (n >= (i ? TAG_LEN : 512) || strpbrk(fields[i], "\r\n")) return false;
        size += n + 1;
    }
    song_t *song = malloc(sizeof(song_t) + size);
    if (!song) return false;
    *song = *item;
    char *p = (char *)(song + 1);
    const char **dst[] = {&song->path,&song->title,&song->artist,&song->album};
    for (int i = 0; i < 4; i++)
    {
        *dst[i] = p;
        strcpy(p, fields[i]);
        p += strlen(p) + 1;
    }
    if (s->count == s->cap) erase(s, s->count - 1);
    if (newest) memmove(s->songs + 1, s->songs, s->count * sizeof(song_t *));
    s->songs[newest ? 0 : s->count] = song;
    s->count++;
    s->dirty = true;
    revision++;
    return true;
}

static void path_for(int i, char path[64])
{
    snprintf(path, 64, "%s_dsimusic/%s.dat", config_root(), i == STARS ? "favorites" : "recent");
}

void collection_free(void)
{
    for (unsigned i = 0; i < 2; i++)
    {
        shelf_data_t *s = &shelves[i];
        while (s->count) free(s->songs[--s->count]);
        s->dirty = false;
    }
    revision++;
}

void collection_init(void)
{
    collection_free();
    for (int i = 0; i < 2; i++)
    {
        char file[64];
        path_for(i,file);
        size_t bytes;
        char *encoded = store_read(file, 1u << 20, &bytes, 0);
        if (!encoded) continue;
        music_queue_t q = {0};
        bool ok = playlist_parse(config_root(), encoded, bytes, 1, &q);
        free(encoded);
        if (!ok) continue;
        shelf_data_t *s = &shelves[i];
        for (int j=0; j<q.count && j<s->cap; j++)
        {
            static char path[512];
            song_t song;
            song_at(&q,j,&song,path);
            if (!insert(s,&song,false)) break;
        }
        s->dirty = false;
        free(q.slots);
    }
}

bool collection_save(void)
{
    bool ok = true;
    for (int i = 0; i < 2; i++)
    {
        shelf_data_t *s = &shelves[i];
        if (!s->dirty) continue;
        char file[64];
        path_for(i,file);
        if (playlist_save_songs(file, s->songs, s->count)) s->dirty = false;
        else ok = false;
    }
    return ok;
}

void collection_observe(const now_playing_t *np)
{
    if (!np->valid || np->state != PS_PLAYING) return;
    song_t song = {np->path, np->info.tags.title, np->info.tags.artist, np->info.tags.album,
                   np->first_cd, np->end_cd, np->info.tags.track};
    shelf_data_t *s = &shelves[HISTORY];
    int at = find(s,&song);
    if (at < 0) insert(s,&song,true);
    else if (at > 0)
    {
        song_t *entry = s->songs[at];
        memmove(s->songs + 1,s->songs,at*sizeof(song_t *));
        s->songs[0] = entry;
        s->dirty = true;
        revision++;
    }
}

bool collection_star(const song_t *item)
{
    shelf_data_t *s = &shelves[STARS];
    int at = find(s, item);
    if (at < 0) return insert(s, item, false);
    erase(s, at);
    return true;
}

bool collection_contains(const song_t *item) { return find(&shelves[STARS],item)>=0; }
int collection_count(shelf_t which) { return (unsigned)which < 2 ? shelves[which].count : 0; }
bool collection_get(shelf_t which, int i, song_t *song)
{
    if (i < 0 || i >= collection_count(which)) return false;
    *song = *shelves[which].songs[i];
    return true;
}
unsigned collection_revision(void) { return revision; }
