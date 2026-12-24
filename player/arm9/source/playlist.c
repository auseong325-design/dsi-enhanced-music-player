#include "playlist.h"
#include "storage.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_BYTES (4u * 1024 * 1024)
#define MAX_LINE 2048
#define FIELD 96

struct list_row {
    uint32_t path;
    music_clip_t clip;
};

typedef struct {
    const void *old;
    uint32_t bytes, count, clips;
    const song_t *add;
    uint32_t position, shuffled;
    void (*pump)(void);
} edit_t;
typedef struct { uint32_t count, bytes, clips; } edit_plan_t;
extern int music_queue_edit(const edit_t *, edit_plan_t *, void *, size_t);

typedef struct {
    const void *context;
    uint32_t count;
    playlist_item_t get;
    void (*pump)(void);
} source_t;
extern int music_collect(const source_t *, edit_plan_t *, void *, size_t);

static void install(music_queue_t *dst, music_slot_t *slots, edit_plan_t plan)
{
    music_clip_t *clips = plan.clips ? (music_clip_t *)(slots + plan.count) : NULL;
    const char *text = clips ? (char *)(clips + plan.count) : (char *)(slots + plan.count);
    free(dst->slots);
    *dst = (music_queue_t){slots, text, (int)plan.count, plan.bytes, clips};
}

bool playlist_collect(music_queue_t *dst,const void *context,int count,
                      playlist_item_t get,void (*pump)(void))
{
    if (!dst || !get || count<1 || count>UINT16_MAX) return false;
    source_t src={context,(uint32_t)count,get,pump};
    edit_plan_t plan={0};
    if (!music_collect(&src,&plan,NULL,0)) return false;
    music_slot_t *slots=calloc(1,plan.bytes);
    if (!slots) return false;
    if (!music_collect(&src,&plan,slots,plan.bytes))
    {
        free(slots);
        return false;
    }
    install(dst,slots,plan);
    return true;
}

bool playlist_edit(const music_queue_t *src, music_queue_t *dst, const song_t *add,
                   int position, bool shuffled, void (*pump)(void))
{
    if (position < 0 || src == dst) return false;
    edit_t edit = {src->slots, src->bytes, src->count, src->clips != NULL,
                   add, position, shuffled, pump};
    edit_plan_t plan, done;
    if (!music_queue_edit(&edit, &plan, NULL, 0)) return false;
    music_slot_t *slots = calloc(1, plan.bytes);
    if (!slots) return false;
    if (!music_queue_edit(&edit, &done, slots, plan.bytes) ||
        done.bytes != plan.bytes || done.count != plan.count || done.clips != plan.clips)
    {
        free(slots);
        return false;
    }
    install(dst,slots,plan);
    return true;
}

static bool reserve(char **text, uint32_t *size, uint32_t need)
{
    if (need > MAX_BYTES) return false;
    if (need <= *size) return true;
    uint32_t cap = *size ? *size : 1024;
    while (cap < need) cap *= 2;
    char *next = realloc(*text, cap);
    if (!next) return false;
    *text = next;
    *size = cap;
    return true;
}

static uint32_t field(song_list_t *l, const char *value, size_t max)
{
    if (!value || !*value) return 0;
    size_t n = strlen(value);
    if (n >= max || strpbrk(value, "\n\r") || !reserve(&l->text, &l->size, l->used + n + 1))
    {
        l->failed = true;
        return 0;
    }
    uint32_t pos = l->used;
    memcpy(l->text + pos, value, n + 1);
    l->used += n + 1;
    return pos;
}

bool song_add(song_list_t *l, const song_t *song)
{
    if (l->failed || l->count >= UINT16_MAX || !song || !song->path || !song->path[0]
        || (song->end && song->first >= song->end)) goto bad;
    if (l->count == l->cap)
    {
        uint32_t n = l->cap ? l->cap * 2 : 32;
        list_row_t *next = realloc(l->rows, n * sizeof(list_row_t));
        if (!next) goto bad;
        l->rows = next;
        l->cap = n;
    }
    if (!l->used) l->used = 1; // Empty common prefix, offset 0 = no override
    list_row_t *r = &l->rows[l->count];
    list_row_t *prev = l->count ? r - 1 : NULL;
    r->path = prev && !strcmp(song->path, l->text + prev->path) ?
              prev->path : field(l, song->path, 512);
    if (!r->path) goto bad;
    music_clip_t *c = &r->clip;
    c->first = song->first;
    c->end = song->end;
    c->track = song->track;
    c->title = field(l, song->title, FIELD);
    c->artist = prev && song->artist && !strcmp(song->artist, l->text + prev->clip.artist) ?
                prev->clip.artist : field(l, song->artist, FIELD);
    c->album = prev && song->album && !strcmp(song->album, l->text + prev->clip.album) ?
               prev->clip.album : field(l, song->album, FIELD);
    if (l->failed) goto bad;
    l->clips |= c->first || c->end || c->track || c->title || c->artist || c->album;
    l->text[0] = 0;
    l->count++;
    return true;
bad:
    l->failed = true;
    return false;
}

void song_free(song_list_t *l)
{
    free(l->text);
    free(l->rows);
    *l = (song_list_t){0};
}

bool song_finish(song_list_t *l, music_queue_t *out)
{
    uint32_t n = l->count;
    if (l->failed || !n) return false;
    uint32_t bytes = n * (sizeof(music_slot_t) + (l->clips ? sizeof(music_clip_t) : 0)) + l->used;
    if (bytes > MAX_BYTES) return false;
    // Move the accumulated text into its final allocation. Offsets in the
    // staging rows remain valid even when realloc has to move the block.
    music_slot_t *slots = realloc(l->text, bytes);
    if (!slots) return false;
    l->text = NULL;
    music_clip_t *clips = l->clips ? (music_clip_t *)(slots + n) : NULL;
    char *text = clips ? (char *)(clips + n) : (char *)(slots + n);
    memmove(text, slots, l->used);
    for (uint32_t i = 0; i < n; i++)
    {
        slots[i] = (music_slot_t){l->rows[i].path, i, i};
        if (clips) clips[i] = l->rows[i].clip;
    }
    song_free(l);
    free(out->slots);
    *out = (music_queue_t){slots, text, (int)n, bytes, clips};
    return true;
}

void song_at(const music_queue_t *q, int index, song_t *s, char path[512])
{
    music_queue_path(q, index, path);
    *s = (song_t){.path = path};
    if (q->clips)
    {
        const music_clip_t *c = q->clips + index;
        s->first = c->first;
        s->end = c->end;
        s->track = c->track;
        s->title = q->text + c->title;
        s->artist = q->text + c->artist;
        s->album = q->text + c->album;
    }
}

typedef struct { char text[512]; uint32_t a, b; } parsed_line_t;
extern int music_playlist_line(parsed_line_t *, const void *, size_t, const char *, int, int,
                               const uint16_t *, char *);
extern const uint16_t cp949_table[126 * 190];
// As music_list_format counts them.
enum { LIST_M3U, LIST_M3U8, LIST_CUE, LIST_WPL, LIST_ASX, LIST_PLS };
typedef struct {
    int format, utf16;
    bool encoding_known;
    song_list_t list;
    char dir[512], path[512], artist[FIELD], album[FIELD], title[FIELD], performer[FIELD];
    char raw[MAX_LINE], scratch[4097];
    parsed_line_t line;
    uint32_t first, end, track, number;
    unsigned used;
    bool in_track, indexed, same_file;
} parser_t;

static void clear_track(parser_t *s)
{
    s->first = s->end = s->track = 0;
    s->title[0] = s->performer[0] = 0;
    s->indexed = s->in_track = false;
}

static bool apply(parser_t *s, int kind)
{
    parsed_line_t *r = &s->line;
    bool cue = s->format == LIST_CUE;
    if (kind < 0)
    {
        // A malformed CUE boundary must not silently widen the previous track.
        if (cue || kind == -2) return false;
        clear_track(s);
        s->artist[0] = s->album[0] = 0;
        s->number = 0;
        return true;
    }
    switch (kind)
    {
    case 0: return true;
    case 1:
        if (cue)
        {
            if (s->in_track && !s->indexed) return false;
            clear_track(s);
            s->same_file = false;
        }
        strcpy(s->path, r->text);
        if (cue) return true;
        break;
    case 2:
        strcpy(cue && !s->in_track ? s->album : s->title, r->text);
        return true;
    case 3:
        strcpy(cue && s->in_track ? s->performer : s->artist, r->text);
        return true;
    case 4: strcpy(s->album, r->text); return true;
    case 5:
        if (!s->path[0] || (s->in_track && !s->indexed)) return false;
        clear_track(s);
        s->track = r->a;
        s->in_track = true;
        return true;
    case 6:
        if (!s->in_track || s->indexed) return false;
        s->first = r->a;
        if (s->same_file && s->list.count)
        {
            music_clip_t *prev = &s->list.rows[s->list.count - 1].clip;
            if (s->first <= prev->first) return false;
            prev->end = s->first;
        }
        s->indexed = s->same_file = true;
        break;
    case 7: s->first = r->a; s->end = r->b; return true;
    case 8: s->track = r->a; return true;
    case 9: // PLS: the name follows its file
        if (s->number && s->number == r->a && r->text[0])
        {
            s->list.rows[s->list.count - 1].clip.title = field(&s->list, r->text, FIELD);
            s->list.clips = true;
        }
        return !s->list.failed;
    case 10:
        clear_track(s);
        s->artist[0] = s->album[0] = 0;
        return true;
    default: return false;
    }
    song_t song = { s->path, s->title, s->performer[0] ? s->performer : s->artist, s->album,
                    s->first, s->end, s->track };
    if (!song_add(&s->list, &song)) return false;
    s->number = r->a;
    if (!cue)
    {
        clear_track(s);
        s->artist[0] = s->album[0] = 0;
    }
    return true;
}

// The attributes of one WPL element come one by one, the path last.
static bool consume(parser_t *s)
{
    bool ok = true;
    for (int part = s->format == LIST_WPL ? 3 : 0; ok && part >= 0; part--)
    {
        int kind = music_playlist_line(&s->line, s->raw, s->used, s->dir, s->format | part * 16,
                                       s->utf16, cp949_table, s->scratch);
        if (kind == 11) break;
        ok = apply(s, kind);
    }
    s->used = 0;
    return ok;
}

static bool feed(parser_t *s, const char *p, size_t len)
{
    // Tags take the place of lines in a WPL or ASX file.
    bool tags = s->format == LIST_WPL || s->format == LIST_ASX;
    if (!s->encoding_known)
    {
        s->encoding_known = true;
        if (len >= 2 && s->format != LIST_M3U8)
        {
            if (!memcmp(p, "\xff\xfe", 2)) s->utf16 = 1;
            if (!memcmp(p, "\xfe\xff", 2)) s->utf16 = 2;
            if (s->utf16) { p += 2; len -= 2; }
        }
    }
    // All non-final reads are sector multiples. A partial UTF-16 code
    // unit can therefore occur only in a truncated file.
    unsigned width = s->utf16 ? 2 : 1;
    if (len % width) return false;
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < len; i += width)
    {
        unsigned ch = b[i];
        if (s->utf16 == 1) ch |= b[i+1] << 8;
        if (s->utf16 == 2) ch = ch * 256 + b[i+1];
        if (tags ? ch == '>' : ch == '\r' || ch == '\n')
        {
            if (s->used && !consume(s)) return false;
        }
        else
        {
            if (s->used + width > sizeof(s->raw))
            {
                if (!tags) return false;
                continue; // A cut element is not a song
            }
            s->raw[s->used++] = p[i];
            if (width == 2) s->raw[s->used++] = p[i+1];
        }
    }
    return true;
}

static parser_t *new_parser(const char *dir, size_t n, int format)
{
    if (n >= 512 || !n || dir[n-1] != '/' || format < 0 || format > LIST_PLS) return NULL;
    parser_t *s = calloc(1, sizeof(*s));
    if (s)
    {
        memcpy(s->dir, dir, n);
        s->format = format;
    }
    return s;
}

static bool finish(parser_t *s, bool ok, music_queue_t *out)
{
    bool result = ok && (!s->used || consume(s)) && (!s->in_track || s->indexed) &&
                  song_finish(&s->list, out);
    song_free(&s->list);
    free(s);
    return result;
}

bool playlist_parse(const char *base, const void *data, size_t size, int format, music_queue_t *out)
{
    if (!data || size > MAX_BYTES) return false;
    parser_t *s = new_parser(base, strlen(base), format);
    return s && finish(s, feed(s, data, size), out);
}

bool playlist_load(const char *path, music_queue_t *out, void (*pump)(void))
{
    const char *slash = strrchr(path, '/');
    if (!slash) return false;
    parser_t *s = new_parser(path, slash - path + 1, music_list_format(path));
    if (!s) return false;
    int fd = open(path, O_RDONLY);
    off_t size = fd < 0 ? -1 : lseek(fd, 0, SEEK_END);
    bool ok = size > 0 && size <= (off_t)MAX_BYTES && lseek(fd, 0, SEEK_SET) == 0;
    static char block[8192] __attribute__((aligned(32)));
    while (ok && size)
    {
        ssize_t got = read(fd, block, sizeof(block));
        ok = got > 0 && got == (size < (off_t)sizeof(block) ? size : (off_t)sizeof(block))
             && feed(s, block, got);
        if (!ok) break;
        size -= got;
        if (pump) pump();
    }
    if (fd >= 0 && close(fd)) ok = false;
    return finish(s, ok, out);
}

typedef struct {
    const music_queue_t *queue;
    song_t *const *songs;
    int count;
} export_t;

static bool line(store_stream_t *stream, const char *label, const char *value)
{
    if (!value || !*value) return true;
    if (strpbrk(value, "\r\n")) return false;
    return store_append(stream, label, strlen(label)) &&
           store_append(stream, value, strlen(value)) && store_append(stream, "\n", 1);
}

static bool emit_m3u(store_stream_t *stream, const void *context)
{
    const export_t *list = context;
    if (!store_append(stream, "#EXTM3U\n", 8)) return false;
    for (int i = 0; i < list->count; i++)
    {
        // The storage pump may refill the decoder. It never re-enters
        // the UI or changes the order of the borrowed rows.
        static char path[512];
        song_t s;
        if (list->queue)
            song_at(list->queue, list->queue->slots[i].order, &s, path);
        else
            s = *list->songs[i];
        if (!s.path || !*s.path || !line(stream, "#EXTINF:-1,", s.title) ||
            !line(stream, "#EXTART:", s.artist) || !line(stream, "#EXTALB:", s.album))
            return false;
        if (s.track)
        {
            char track[16];
            snprintf(track, sizeof(track), "%lu", (unsigned long)s.track);
            if (!line(stream, "#DSI-TRACK:", track)) return false;
        }
        if (s.first || s.end)
        {
            char range[32];
            snprintf(range, sizeof(range), "%lu,%lu", (unsigned long)s.first, (unsigned long)s.end);
            if (!line(stream, "#DSI-CUE:", range)) return false;
        }
        if (!line(stream, "", s.path)) return false;
    }
    return true;
}

bool playlist_export(const char *path, const music_queue_t *q)
{
    if (!q || q->count < 1) { errno = EINVAL; return false; }
    export_t list = {q, NULL, q->count};
    return store_create_generated(path, emit_m3u, &list);
}

bool playlist_save_songs(const char *path, song_t *const *songs, int count)
{
    if (count < 0 || (count && !songs)) return false;
    export_t list = {NULL, songs, count};
    return store_save_generated(path, emit_m3u, &list);
}
