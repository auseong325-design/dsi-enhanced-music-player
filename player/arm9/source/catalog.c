// Two-phase music index: build and sort away from the live collection,
// then swap. One directory handle at a time. No recursion on the ARM9 stack.
#include "catalog.h"
#include "config.h"
#include "decoder.h"
#include "storage.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_TRACKS 20000u
#define MAX_TEXT (3u << 20)
#define MAX_DIRS (256u << 10)
#define HASH_SIZE 16384u
#define SORT_BATCH 768u

typedef struct {
    uint32_t path, tag[4];
    uint16_t disc, track;
} record_t;
typedef struct { char magic[4]; uint32_t count, bytes, root; } header_t;
_Static_assert(sizeof(record_t) == 24 && sizeof(header_t) == 16, "library index layout");

typedef struct {
    header_t *head;
    record_t *records;
    char *text;
    uint16_t *arrays;
    uint16_t *order[4], *groups[4], *work;
    unsigned counts[4];
} catalog_t;

static catalog_t current, pending;
static catalog_status_t status;
static struct {
    DIR *dir;
    char dir_path[512], file[512];
    char *dirs, *text;
    uint32_t at, tail, dir_cap, text_cap, rec_cap;
    uint32_t *hash;
    header_t head;
    record_t *records;
    unsigned order, width, left, i, j, end, mid, k, grouped;
    bool merging, verifying, dual;
    unsigned opened;
    size_t file_bytes;
} job;

static void release(catalog_t *c)
{
    free(c->arrays);
    free(c->head);
    *c = (catalog_t){0};
}

static void clear_job(void)
{
    if (job.dir) closedir(job.dir);
    free(job.dirs);
    free(job.text);
    free(job.records);
    free(job.hash);
    memset(&job, 0, sizeof(job));
    release(&pending);
}

static void failed(void)
{
    clear_job();
    status.phase = CAT_ERROR;
}

static void cache_name(char out[64])
{
    snprintf(out, 64, "%s_dsimusic/library.dat", config_root());
}

static bool grow(char **p, uint32_t *cap, uint32_t need, uint32_t limit)
{
    if (need > limit) return false;
    if (need <= *cap) return true;
    uint32_t n = *cap ? *cap : 2048;
    while (n < need) n = n < limit / 2 ? n * 2 : limit;
    char *next = realloc(*p, n);
    if (!next) return false;
    *p = next;
    *cap = n;
    return true;
}

static bool add_dir(const char *dir)
{
    size_t n = strlen(dir);
    if (!n || n + 2 > sizeof(job.dir_path)) return false;
    if (job.at && job.tail + n + 2 > job.dir_cap)
    {
        memmove(job.dirs, job.dirs + job.at, job.tail - job.at);
        job.tail -= job.at;
        job.at = 0;
    }
    if (!grow(&job.dirs, &job.dir_cap, job.tail + n + 2, MAX_DIRS)) return false;
    memcpy(job.dirs + job.tail, dir, n);
    job.tail += n;
    if (dir[n-1] != '/') job.dirs[job.tail++] = '/';
    job.dirs[job.tail++] = 0;
    return true;
}

// Share repeated artist, album and genre strings. A full hash is harmless,
// falling back to a regular string copy after a bounded number of probes.
static bool put(const char *s, uint32_t *pos, bool intern)
{
    if (!*s) { *pos = 0; return true; }
    uint32_t *slot = NULL;
    if (intern)
    {
        uint32_t h = 2166136261u;
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) h = (h ^ *p) * 16777619u;
        for (int n = 0; n < 16; n++, h++)
        {
            uint32_t *v = job.hash + (h & (HASH_SIZE-1));
            if (!*v) { slot = v; break; }
            if (!strcmp(s, job.text + *v)) { *pos = *v; return true; }
        }
    }
    size_t n = strlen(s) + 1;
    if (!grow(&job.text, &job.text_cap, job.head.bytes + n, MAX_TEXT)) return false;
    *pos = job.head.bytes;
    memcpy(job.text + *pos, s, n);
    job.head.bytes += n;
    if (slot) *slot = *pos;
    return true;
}

static bool read_track(void)
{
    static track_info_t info;
    if (!decoder_probe(job.file, &info))
    {
        status.skipped++;
        return true;
    }
    uint32_t count = job.head.count;
    if (count >= MAX_TRACKS) return false;
    if (count == job.rec_cap)
    {
        uint32_t n = count ? count * 2 : 64;
        if (n > MAX_TRACKS) n = MAX_TRACKS;
        record_t *p = realloc(job.records, n * sizeof(*p));
        if (!p) return false;
        job.records = p;
        job.rec_cap = n;
    }
    record_t *r = job.records + count;
    const music_tags_t *t = &info.tags;
    if (!put(job.file, &r->path, false) || !put(t->title, r->tag, false) ||
        !put(t->artist, r->tag + 1, true) || !put(t->album, r->tag + 2, true) ||
        !put(t->genre, r->tag + 3, true)) return false;
    r->disc = t->disc;
    r->track = t->track;
    status.found = ++job.head.count;
    return true;
}

static const char *label(const catalog_t *c, int i, int key)
{
    const record_t *r = c->records + i;
    if (r->tag[key]) return c->text + r->tag[key];
    if (key) return "알 수 없음";
    const char *path = c->text + r->path;
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static int compare(int x, int y, unsigned key)
{
    const record_t *a = pending.records + x, *b = pending.records + y;
    int cmp = strcasecmp(label(&pending,x,key), label(&pending,y,key));
    if (cmp) return cmp;
    if (key == SORT_ARTIST || key == SORT_GENRE)
    {
        cmp = strcasecmp(pending.text + a->tag[SORT_ALBUM], pending.text + b->tag[SORT_ALBUM]);
        if (cmp) return cmp;
    }
    if (key)
    {
        if (a->disc != b->disc) return (int)a->disc - b->disc;
        if (a->track != b->track) return (int)a->track - b->track;
        cmp = strcasecmp(label(&pending,x,0), label(&pending,y,0));
        if (cmp) return cmp;
    }
    return strcmp(pending.text + a->path, pending.text + b->path);
}

static size_t index_bytes(const header_t *h)
{
    return sizeof(*h) + h->count * sizeof(record_t) + h->bytes;
}

static void reset_orders(void)
{
    for (int i = 0; i < 4; ++i)
    {
        for (unsigned j = 0; j < pending.head->count; ++j) pending.order[i][j] = j;
        pending.counts[i] = i ? 0 : pending.head->count;
    }
    job.order = job.grouped = job.left = 0;
    job.merging = job.verifying = false;
    job.width = 1;
}

static bool begin_sort(header_t *h, uint16_t *orders)
{
    unsigned count = h->count;
    pending.head = h;
    pending.records = (record_t *)(h + 1);
    pending.text = (char *)(pending.records + count);
    // Cached orders live in the same allocation as the text. Allocate only
    // group boundaries and a scratch array for verification or merge sort.
    size_t n = count + 1;
    pending.arrays = malloc(n * (orders ? 4 : 8) * sizeof(uint16_t));
    if (!pending.arrays) return false;
    for (int i = 0; i < 4; i++)
    {
        pending.order[i] = orders ? orders + count * i : pending.arrays + n * (4 + i);
        if (i) pending.groups[i] = pending.arrays + n * (i - 1);
    }
    pending.work = pending.arrays + n * 3;
    if (orders)
    {
        job.verifying = true;
        pending.counts[0] = count;
        memset(pending.work, 0, count * sizeof(uint16_t));
    }
    else reset_orders();
    status.found = count;
    status.phase = CAT_SORT;
    return true;
}

// Retain the validated MUS1 payload. Pad only the optional ORD1 table to
// a halfword boundary. Never serialize pointers, scratch or uninitialized bytes.
static bool write_index(store_stream_t *stream, const void *context)
{
    const catalog_t *c = context;
    size_t core = index_bytes(c->head);
    if (!store_append(stream,c->head,core) ||
        ((core & 1) && !store_append(stream,"\0",1)) ||
        !store_append(stream,"ORD1",4)) return false;
    for (int i=0; i<4; i++)
        if (!store_append(stream,c->order[i],c->head->count*sizeof(uint16_t))) return false;
    return true;
}

static bool finish_scan(void)
{
    if (!job.opened) return false;
    size_t hdr = sizeof(header_t) + sizeof(record_t) * job.head.count;
    size_t bytes = hdr + job.head.bytes;
    free(job.dirs); job.dirs = NULL;
    free(job.hash); job.hash = NULL;
    char *buf = realloc(job.text, bytes);
    if (!buf) return false;
    job.text = NULL;
    memmove(buf + hdr, buf, job.head.bytes);
    memcpy(buf, &job.head, sizeof(header_t));
    if (job.head.count) memcpy(buf + sizeof(header_t), job.records, hdr - sizeof(header_t));
    free(job.records); job.records = NULL;
    if (!music_index_valid(buf, bytes)) { free(buf); return false; }
    return begin_sort((header_t *)buf, NULL);
}

static void commit_index(void)
{
    char path[64];
    cache_name(path);
    size_t n = index_bytes(pending.head);
    bool saved = status.resumed || store_save_generated(path, write_index, &pending);
    if (status.resumed) n = job.file_bytes;
    else if (saved)
        n += (n & 1) + 4 + pending.head->count * 8;
    release(&current);
    current = pending;
    pending = (catalog_t){0};
    clear_job();
    status.revision++;
    status.bytes = n;
    status.phase = saved ? CAT_DONE : CAT_VOLATILE;
}

static void verify_step(void)
{
    // The CRC protects the file transfer. Validate permutations, comparison
    // order and group boundaries as well, before publishing any cached view.
    unsigned n = pending.head->count;
    for (unsigned budget = SORT_BATCH; budget; )
    {
        unsigned key = job.order;
        if (key == 4)
        {
            status.cached_order = true;
            commit_index();
            return;
        }
        unsigned g = job.grouped;
        if (g == n)
        {
            if (key) pending.groups[key][pending.counts[key]] = n;
            job.order++;
            job.grouped = 0;
            continue;
        }
        uint16_t *ids = pending.order[key];
        unsigned id = ids[g];
        if (id >= n || pending.work[id] == key + 1 ||
            (g && compare(ids[g-1],id,key) > 0))
        {
            // Reuse the suffix storage for fresh identity arrays. The valid
            // song data stays in memory and the file is not rewritten at boot.
            reset_orders();
            return;
        }
        pending.work[id] = key + 1;
        if (key && (!g || strcasecmp(label(&pending,ids[g-1],key), label(&pending,id,key))))
            pending.groups[key][pending.counts[key]++] = g;
        job.grouped++;
        budget--;
    }
}

static void sort_step(void)
{
    unsigned n = pending.head->count;
    for (unsigned budget = SORT_BATCH; budget; )
    {
        if (job.order == 4) { commit_index(); return; }
        uint16_t *ids = pending.order[job.order];
        if (job.width >= n)
        {
            if (job.order && job.grouped < n)
            {
                unsigned g = job.grouped++;
                if (!g || strcasecmp(label(&pending, ids[g-1], job.order), label(&pending, ids[g], job.order)))
                    pending.groups[job.order][pending.counts[job.order]++] = g;
                budget--;
                continue;
            }
            if (job.order) pending.groups[job.order][pending.counts[job.order]] = n;
            job.order++;
            job.width = 1;
            job.grouped = 0;
            continue;
        }
        if (job.left >= n)
        {
            pending.order[job.order] = pending.work;
            pending.work = ids;
            job.left = 0;
            job.width *= 2;
            continue;
        }
        if (!job.merging)
        {
            job.k = job.i = job.left;
            job.mid = job.left + job.width;
            if (job.mid > n) job.mid = n;
            job.j = job.mid;
            job.end = job.left + job.width * 2;
            if (job.end > n) job.end = n;
            job.merging = true;
        }
        while (job.k < job.end && budget)
        {
            bool first = job.i < job.mid &&
                (job.j == job.end || compare(ids[job.i], ids[job.j], job.order) <= 0);
            pending.work[job.k++] = first ? ids[job.i++] : ids[job.j++];
            budget--;
        }
        if (job.k == job.end)
        {
            job.left = job.end;
            job.merging = false;
        }
    }
}

static bool read_step(void)
{
    if (!job.dir)
    {
        if (job.at == job.tail) return finish_scan();
        strcpy(job.dir_path, job.dirs + job.at);
        job.at += strlen(job.dir_path) + 1;
        job.dir = opendir(job.dir_path);
        if (job.dir) { job.opened++; return true; }
        // A missing second drive is normal. Other directory failures leave
        // the previous index intact instead of replacing it with a partial one.
        if (job.dual && (!strcmp(job.dir_path,"sd:/") || !strcmp(job.dir_path,"fat:/"))) return true;
        return false;
    }
    errno = 0;
    struct dirent *e = readdir(job.dir);
    if (!e)
    {
        int error = errno;
        int ok = closedir(job.dir);
        job.dir = NULL;
        return !error && !ok;
    }
    if (e->d_name[0]=='.' || !strcasecmp(e->d_name, "_dsimusic") ||
        !strcasecmp(e->d_name, "_dsiplayer") || !strcasecmp(e->d_name, "System Volume Information")) return true;
    // The DS build keeps its data in <drive>/_dsmusic on a shared card. Skip
    // it only at a drive root, so a user's Music/_dsmusic is still indexed.
    if (!strcasecmp(e->d_name, "_dsmusic") && (!strcmp(job.dir_path, "sd:/") || !strcmp(job.dir_path, "fat:/")))
        return true;
    int n = snprintf(job.file, sizeof(job.file), "%s%s", job.dir_path, e->d_name);
    if (n < 0 || (size_t)n >= sizeof(job.file)) { status.skipped++; return true; }
    bool dir = e->d_type == DT_DIR;
    if (e->d_type == DT_UNKNOWN)
    {
        struct stat st;
        if (stat(job.file, &st)) { status.skipped++; return true; }
        dir = S_ISDIR(st.st_mode);
        if (!dir && !S_ISREG(st.st_mode)) return true;
    }
    else if (!dir && e->d_type != DT_REG) return true;
    if (dir) return add_dir(job.file);
    return !decoder_supported(job.file) || read_track();
}

const catalog_status_t *catalog_status(void) { return &status; }
bool catalog_busy(void) { return status.phase == CAT_SCAN || status.phase == CAT_SORT; }
void catalog_cancel(void)
{
    if (!catalog_busy()) return;
    clear_job();
    status.phase = CAT_CANCELLED;
}

void catalog_free(void)
{
    release(&current);
    clear_job();
    status = (catalog_status_t){0};
}

void catalog_init(void)
{
    catalog_free();
    char path[64];
    cache_name(path);
    size_t n;
    header_t *h = store_read(path, 4u << 20, &n, 0);
    if (!h) return;
    if (n < sizeof(*h) || h->count > MAX_TRACKS || h->bytes > MAX_TEXT) goto invalid;
    size_t core = index_bytes(h), tail = core + (core & 1);
    if (core > n || !music_index_valid(h,core)) goto invalid;
    uint16_t *orders = NULL;
    if (n != core)
    {
        const uint8_t *raw = (const uint8_t *)h;
        if (n != tail + 4 + 8 * h->count || ((core & 1) && raw[core]) ||
            memcmp(raw + tail, "ORD1", 4)) goto invalid;
        orders = (uint16_t *)((uint8_t *)h + tail + 4);
    }
    status.resumed = true;
    job.file_bytes = n;
    if (!begin_sort(h,orders)) failed();
    return;
invalid:
    free(h);
    failed();
}

bool catalog_start(const char *root)
{
    if (catalog_busy() || !root || strlen(root) >= 511 ||
        (*root && strncmp(root, "sd:/", 4) && strncmp(root, "fat:/", 5))) return false;
    clear_job();
    status.found = status.skipped = 0;
    status.resumed = status.cached_order = false;
    job.head = (header_t){{'M','U','S','1'},0,1,0};
    job.dual = !*root;
    job.hash = calloc(HASH_SIZE, sizeof(*job.hash));
    if (!job.hash || !grow(&job.text, &job.text_cap, 1, MAX_TEXT) || !put(root, &job.head.root, false) ||
        (job.dual ? !add_dir("fat:/") || !add_dir("sd:/") : !add_dir(root)))
    {
        failed();
        return false;
    }
    job.text[0] = 0;
    status.phase = CAT_SCAN;
    return true;
}

bool catalog_step(void)
{
    if (status.phase == CAT_SORT && job.verifying) verify_step();
    else if (status.phase == CAT_SORT) sort_step();
    else if (status.phase == CAT_SCAN && !read_step()) failed();
    return catalog_busy();
}

int catalog_count(void) { return current.head ? (int)current.head->count : 0; }
const char *catalog_root(void) { return current.head ? current.text + current.head->root : ""; }
int catalog_groups(catalog_order_t key) { return (unsigned)key < 4 ? (int)current.counts[key] : 0; }
int catalog_boundary(catalog_order_t key, int group)
{
    if (!current.head || (unsigned)key >= 4 || group < 0 || group > catalog_groups(key)) return -1;
    return key == SORT_TITLE ? group : current.groups[key][group];
}
int catalog_index(catalog_order_t key, int pos)
{
    if ((unsigned)key >= 4 || pos < 0 || pos >= catalog_count()) return -1;
    return current.order[key][pos];
}
const char *catalog_field(int index, catalog_order_t key)
{
    if (index < 0 || index >= catalog_count() || (unsigned)key >= 4) return "";
    // Persisted ordering must never depend on the current UI language.
    if (key && !current.records[index].tag[key]) return TX("알 수 없음","Unknown");
    return label(&current,index,key);
}
const char *catalog_path(int index)
{
    return index >= 0 && index < catalog_count() ? current.text + current.records[index].path : "";
}
bool catalog_song(int index, song_t *song)
{
    if (index < 0 || index >= catalog_count()) return false;
    const record_t *r = current.records + index;
    *song = (song_t){.path=current.text+r->path, .title=current.text+r->tag[0],
                     .artist=current.text+r->tag[1], .album=current.text+r->tag[2], .track=r->track};
    return true;
}
bool catalog_match(int index, const music_query_t *q)
{
    if (index < 0 || index >= catalog_count()) return false;
    const record_t *r = current.records + index;
    for (int i = 0; i < 4; i++)
        if (r->tag[i] && music_match(q, current.text + r->tag[i])) return true;
    const char *path = current.text + r->path;
    const char *name = strrchr(path, '/');
    return music_match(q, name ? name + 1 : path);
}
