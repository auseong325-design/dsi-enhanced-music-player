#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "decoder.h"
#include "formats.h"
#include "lang.h"
#include "library.h"
#include "pocket.h"
#include "settings.h"
#include "util.h"

#ifndef NTR_VERSION
#define NTR_VERSION "0.0.0"
#endif

extern int music_sort_entries(entry_t *, size_t, void (*)(void));
extern int skin_palette_count(void);

typedef struct lib_block {
    struct lib_block *next;
    uint16_t used, cap;
    char data[];
} lib_block_t;

list_t lib;
bool lib_card_ok;
char lib_info_cpu[64], lib_info_memory[64];

static void (*pump)(void);
static void (*progress)(uint32_t);
static uint32_t scan_seen;      // entries visited by the folder read in progress
static char *favs[LIB_MAX_FAVORITES];
static int nfavs;

static void free_names(list_t *l);

void lib_init(void (*p)(void), void (*scan)(uint32_t))
{
    pump = p;
    progress = scan;
    // A valid list from the start: the root with its virtual rows.
    free_names(&lib);
    lib = (list_t){ .kind = LIST_FOLDER, .cwd = LIB_ROOT, .virt = ROOT_ROWS };
}

// Called every few entries of a folder read and from the sort: keeps the
// audio fed, then reports how far the read is.
static void scan_tick(void)
{
    if (pump)
        pump();
    if (progress)
        progress(scan_seen);
}

static void free_names(list_t *l)
{
    while (l->names)
    {
        lib_block_t *n = l->names->next;
        free(l->names);
        l->names = n;
    }
    free(l->entries);
    l->entries = NULL;
    l->count = 0;
}

static void list_replace(list_t *next)
{
    uint32_t serial = lib.serial + 1;
    free_names(&lib);
    lib = *next;
    lib.serial = serial;
}

// Frees the entries of the current list and keeps it valid (same kind and
// folder, no entries), for a folder read that needs the memory.
static void release_current(void)
{
    free_names(&lib);
    lib.cursor = lib.top = 0;
    lib.truncated = false;
    lib.serial++;
}

// True while the heap still has one free block for what has to follow this
// list: its play queue (a copy of the names plus 8 bytes per entry) and the
// decoders of the current and the next track.
static bool heap_spare(const list_t *l, size_t bytes)
{
    // Volatile: the compiler may not drop the allocation as a dead pair.
    void *volatile spare = malloc(bytes + (size_t)l->count * sizeof(entry_t) + LIB_HEAP_RESERVE);
    bool ok = spare != NULL;
    free(spare);
    return ok;
}

typedef enum { ADD_OK, ADD_LIMIT, ADD_MEMORY } add_t;

static add_t add(list_t *l, int *cap, size_t *bytes, const char *name, bool dir)
{
    size_t n = strlen(name) + 1;
    if (n < 2 || strlen(l->cwd) + n > 512)
        return ADD_OK;   // unplayable path length: skip, keep listing
    if (l->count >= LIB_MAX_ENTRIES)
        return ADD_LIMIT;
    if (l->count == *cap)
    {
        int ncap = *cap ? *cap * 2 : 64;
        if (ncap > LIB_MAX_ENTRIES) ncap = LIB_MAX_ENTRIES;
        entry_t *e = realloc(l->entries, ncap * sizeof(entry_t));
        if (!e)
            return ADD_MEMORY;
        l->entries = e;
        *cap = ncap;
    }
    // Names never move once stored (the Rust queue builder reads them).
    lib_block_t *b = l->names;
    if (!b || b->used + n > b->cap)
    {
        unsigned size = n > 4096 ? (unsigned)n : 4096;
        b = malloc(sizeof(*b) + size);
        if (!b)
            return ADD_MEMORY;
        if (!heap_spare(l, *bytes + size))
        {
            free(b);
            return ADD_MEMORY;
        }
        b->next = l->names;
        b->used = 0;
        b->cap = size;
        l->names = b;
        *bytes += size;
    }
    memcpy(b->data + b->used, name, n);
    l->entries[l->count++] = (entry_t){ b->data + b->used, dir };
    b->used += n;
    return ADD_OK;
}

static bool hidden_root(const char *name)
{
    return !strcasecmp(name, "_dsmusic") || !strcasecmp(name, "_dsimusic") ||
           !strcasecmp(name, "_dsiplayer") || !strcasecmp(name, "System Volume Information") ||
           !strcasecmp(name, "Drawer");     // its own row opens it
}

int lib_total(void)
{
    return lib.virt + lib.count;
}

// Also true for a numbered song of the listed file, but not for its neighbours.
static bool same_entry(const char *listed, const char *name)
{
    size_t n = song_split(name, strlen(name), NULL);
    return !strcmp(listed, name) || (!strncmp(listed, name, n) && !listed[n]);
}

static void select_name(const char *name)
{
    if (!name || !name[0])
        return;
    int found = -1;
    for (int i = 0; i < lib.count; i++)
    {
        const char *listed = lib.entries[i].name;
        if (!same_entry(listed, name)) continue;
        found = i;
        if (!strcmp(listed, name)) break;
    }
    if (found >= 0) lib_set_cursor(lib.virt + found);
}

#define DECLARE(e, o, f) extern const decoder_ops_t o __attribute__((weak));
MUSIC_FORMATS(DECLARE)
static ui_row_kind_t file_kind(const char *name)
{
    const char *ext=strrchr(name,'.');
    if (!ext) return UI_ROW_INFO;
    if (!strcasecmp(ext,".dpg")) return UI_ROW_FILM;
    const music_format_t *f = format_find(name);
    if (f)
    {
        static const decoder_ops_t *const lossless[] = {&flac_ops, &tta_ops, &wv_ops, &ape_ops},
            *const played[] = {&midi_ops, &xmp_ops, &gme_ops, &vgm_ops, &sdat_ops, &gsf_ops};
        for (unsigned i = 0; i < sizeof(lossless) / sizeof(*lossless); i++) if (f->ops == lossless[i]) return UI_ROW_FLAC;
        for (unsigned i = 0; i < sizeof(played) / sizeof(*played); i++) if (f->ops == played[i]) return UI_ROW_RETRO;
        return f->ops == &pcm_ops ? UI_ROW_WAV : UI_ROW_MP3;
    }
    if (!strcasecmp(ext,".m3u") || !strcasecmp(ext,".m3u8")) return UI_ROW_LIST;
    if (!strcasecmp(ext,".txt") || !strcasecmp(ext,".md")) return UI_ROW_TEXT;
    if (!strcasecmp(ext,".jpg") || !strcasecmp(ext,".jpeg") || !strcasecmp(ext,".bmp") ||
        !strcasecmp(ext,".png") || !strcasecmp(ext,".gif"))
        return UI_ROW_PHOTO;
    return UI_ROW_INFO;
}

// Paths in an M3U can span folders. Store them relative to the card root
// like favourites, but preserve duplicates and the original line order.
static char playlist_path[512];
const char *lib_playlist_name(void) { return strrchr(playlist_path,'/')+1; }

typedef struct { char text[512]; uint32_t a,b; } parsed_line_t;
extern int music_playlist_line(parsed_line_t *,const void *,size_t,const char *,int,int,
                               const uint16_t *,char *);
extern const uint16_t cp949_table[];

bool lib_playlist(const char *path,char *text)
{
    static parsed_line_t line;
    static char scratch[4097];
    list_t next={.kind=LIST_PLAYLIST,.cwd=LIB_ROOT};
    size_t bytes=0;
    int cap=0;
    for (unsigned i=0;*text;i++)
    {
        if (!(i%16) && pump) pump();
        char *end=strchr(text,'\n');
        size_t n=end ? (size_t)(end-text) : strlen(text);
        int kind=music_playlist_line(&line,text,n,lib.cwd,1,0,cp949_table,scratch);
        text+=n+(end!=NULL);
        if (kind==7 || kind==-2) { free_names(&next); return false; } // no CUE boundaries
        if (kind<0 || (kind==1 && strncmp(line.text,LIB_ROOT,sizeof(LIB_ROOT)-1)))
        {
            next.truncated=true;
            continue;
        }
        if (kind==1 && add(&next,&cap,&bytes,line.text+sizeof(LIB_ROOT)-1,false)!=ADD_OK)
        {
            next.truncated=true;
            break;
        }
    }
    if (!next.count) { free_names(&next); return false; }
    strcpy(playlist_path,path);
    list_replace(&next);
    return true;
}

bool lib_open_folder(const char *path, const char *select)
{
    list_t next = { .kind = LIST_FOLDER };
    size_t len = strlen(path);
    if (!len || len + 1 >= sizeof(next.cwd))
        return false;
    snprintf(next.cwd, sizeof(next.cwd), "%s%s", path, path[len - 1] == '/' ? "" : "/");
    bool root = !strcmp(next.cwd, LIB_ROOT);
    next.virt = root ? ROOT_ROWS : 0;

    DIR *d = lib_card_ok ? opendir(next.cwd) : NULL;
    if (!d && !root)
        return false;
    int cap = 0;
    size_t bytes = 0;
    bool ok = true, released = false;
    scan_seen = 0;
    while (d)
    {
        // The first call only starts the clock of the progress display.
        if (++scan_seen == 1 || scan_seen % 16 == 0)
            scan_tick();
        errno = 0;
        struct dirent *e = readdir(d);
        if (!e)
        {
            // The end of the folder leaves errno alone, or sets ENOENT with
            // some FAT drivers. Anything else is a failed read: the entries
            // so far stay listed and playable, marked as partial.
            if (errno && errno != ENOENT)
                next.truncated = true;
            break;
        }
        if (e->d_name[0] == '.' || (root && hidden_root(e->d_name)))
            continue;
        bool dir;
        if (e->d_type == DT_DIR)
            dir = true;
        else if (e->d_type == DT_REG)
            dir = false;
        else
        {
            static char full[512];
            struct stat st;
            int n = snprintf(full, sizeof(full), "%s%s", next.cwd, e->d_name);
            if (n < 0 || (size_t)n >= sizeof(full) || stat(full, &st))
                continue;
            dir = S_ISDIR(st.st_mode);
            if (!dir && !S_ISREG(st.st_mode))
                continue;
        }
        if (!dir && file_kind(e->d_name)==UI_ROW_INFO)
            continue;
        add_t r = add(&next, &cap, &bytes, e->d_name, dir);
        if (r == ADD_OK)
            continue;
        if (r == ADD_MEMORY && !released && lib.count)
        {
            // No room for the old and the new list together: let the old
            // one go and read this folder again from its start.
            released = true;
            release_current();
            free_names(&next);
            cap = 0;
            bytes = 0;
            scan_seen = 0;
            closedir(d);
            d = opendir(next.cwd);
            ok = d != NULL;
            continue;
        }
        // Entry limit or memory: show what fits, marked as partial.
        next.truncated = true;
        break;
    }
    if (d)
        closedir(d);
    ok = ok && (!next.count || music_sort_entries(next.entries, next.count, scan_tick));
    scan_seen = 0;
    if (progress)
        progress(0);
    if (!ok)
    {
        free_names(&next);
        return false;
    }
    list_replace(&next);
    select_name(select);
    return true;
}

void lib_open_favorites(const char *select)
{
    list_t next = { .kind = LIST_FAVORITES };
    snprintf(next.cwd, sizeof(next.cwd), "%s", LIB_ROOT);
    if (nfavs)
    {
        next.entries = malloc(nfavs * sizeof(entry_t));
        if (next.entries)
        {
            for (int i = 0; i < nfavs; i++)
                next.entries[i] = (entry_t){ favs[i], false };
            next.count = nfavs;
        }
    }
    list_replace(&next);
    select_name(select);
}

void lib_open_settings(void)
{
    list_t next = { .kind = LIST_SETTINGS };
    list_replace(&next);
}

bool lib_open_at(const char *dir, const char *name, bool favorites)
{
    if (favorites)
        lib_open_favorites(name);
    else if (!lib_open_folder(dir, name))
        return false;
    // The cursor is on the entry only if the list still has it: a removed
    // favourite or an emptied folder leaves it on another row or on none.
    int i = lib.cursor - lib.virt;
    return i >= 0 && i < lib.count && !lib.entries[i].dir && same_entry(lib.entries[i].name, name);
}

static void parent(const char *cwd, char *out, size_t n, char *child, size_t cn)
{
    snprintf(out, n, "%s", cwd);
    size_t len = strlen(out);
    if (len && out[len - 1] == '/')
        out[--len] = 0;
    char *slash = strrchr(out, '/');
    child[0] = 0;
    if (!slash)
        return;
    snprintf(child, cn, "%s", slash + 1);
    slash[1] = 0;
}

void lib_up(void)
{
    if (lib.kind==LIST_PLAYLIST)
    {
        static char dir[512];
        const char *name=lib_playlist_name();
        size_t n=name-playlist_path;
        memcpy(dir,playlist_path,n);
        dir[n]=0;
        if (!lib_open_folder(dir,name)) lib_open_folder(LIB_ROOT,NULL);
        return;
    }
    if (lib.kind != LIST_FOLDER)
    {
        int row = lib.kind == LIST_FAVORITES ? ROOT_FAVORITES : ROOT_SETTINGS;
        if (lib_open_folder(LIB_ROOT, NULL))
            lib_set_cursor(row);
        return;
    }
    if (!strcmp(lib.cwd, LIB_ROOT))
        return;
    static char up[512], child[512];
    parent(lib.cwd, up, sizeof(up), child, sizeof(child));
    if (!up[0] || !lib_open_folder(up, child))
        lib_open_folder(LIB_ROOT, NULL);
}

static int total_rows(void)
{
    return lib.kind == LIST_SETTINGS ? SET_ROWS : lib_total();
}

void lib_set_cursor(int index)
{
    int total = total_rows();
    if (total <= 0)
    {
        lib.cursor = lib.top = 0;
        lib.serial++;
        return;
    }
    if (index < 0) index = 0;
    if (index >= total) index = total - 1;
    lib.cursor = index;
    if (lib.cursor < lib.top)
        lib.top = lib.cursor;
    if (lib.cursor >= lib.top + UI_ROWS)
        lib.top = lib.cursor - UI_ROWS + 1;
    lib.serial++;
}

void lib_move(int delta, bool wrap)
{
    int total = total_rows();
    if (total <= 0)
        return;
    int c = lib.cursor + delta;
    if (wrap && (delta == 1 || delta == -1))
        c = (c % total + total) % total;
    lib_set_cursor(c);
}

void lib_scroll_to(int top)
{
    int total = total_rows();
    int max = total > UI_ROWS ? total - UI_ROWS : 0;
    if (top < 0) top = 0;
    if (top > max) top = max;
    if (top == lib.top)
        return;
    lib.top = top;
    if (lib.cursor < top) lib.cursor = top;
    if (lib.cursor >= top + UI_ROWS) lib.cursor = top + UI_ROWS - 1;
    lib.serial++;
}

ui_row_kind_t lib_row_kind(int i)
{
    if (lib.kind == LIST_SETTINGS)
        return i >= SET_INFO_CPU ? UI_ROW_INFO : UI_ROW_SETTING;
    if (i < lib.virt)
        return i == ROOT_FAVORITES ? UI_ROW_FAVORITES : i == ROOT_SETTINGS ? UI_ROW_SETTINGS : UI_ROW_DRAWER;
    i -= lib.virt;
    if (i < 0 || i >= lib.count)
        return UI_ROW_INFO;
    if (lib.entries[i].dir)
        return UI_ROW_FOLDER;
    return file_kind(lib.entries[i].name);
}

static void setting_text(int i, char *buf)
{
    const char *k = "", *v = "";
#ifndef MUSIC_NTR
    char num[16];
#endif
    switch (i)
    {
    case SET_LANGUAGE: k = T(T_SET_LANGUAGE); v = T(T_V_LANGUAGE); break;
    case SET_RESUME:
        k = T(T_SET_RESUME);
        v = settings.resume == RESUME_OFF ? T(T_V_OFF) :
            settings.resume == RESUME_PAUSED ? T(T_V_RESUME_PAUSED) : T(T_V_RESUME_PLAY);
        break;
    case SET_LID:
        k = T(T_SET_LID);
        v = settings.lid == LID_KEEP_PLAYING ? T(T_V_LID_KEEP) : T(T_V_LID_SLEEP);
        break;
    case SET_SOUND:
        k = T(T_SET_SOUND);
        v = settings.sound == SOUND_RESAMPLE ? T(T_V_SOUND_SRC) : T(T_V_SOUND_DIRECT);
        break;
    case SET_SCREEN:
    {
        static const text_id_t ids[] = { T_V_NEVER, T_V_30S, T_V_1M, T_V_3M };
        k = T(T_SET_SCREEN);
        v = T(ids[settings.screen_off % SCREEN_OFF_MODES]);
        break;
    }
    case SET_PALETTE:
        k = T(T_SET_PALETTE);
#ifdef MUSIC_NTR
        v = theme_title();
#else
        snprintf(num, sizeof(num), "%u / %d", settings.palette + 1, skin_palette_count());
        v = num;
#endif
        break;
    case SET_SHUFFLE: k = T(T_SET_SHUFFLE); v = settings.shuffle ? T(T_V_ON) : T(T_V_OFF); break;
    case SET_REPEAT:
        k = T(T_SET_REPEAT);
        v = settings.repeat == UI_REPEAT_ALL ? T(T_V_REPEAT_ALL) :
            settings.repeat == UI_REPEAT_ONE ? T(T_V_REPEAT_ONE) : T(T_V_OFF);
        break;
#ifdef MUSIC_NTR
    case SET_SAVER:
        k=settings.english ? "Screen saver" : "화면 보호기";
        v=settings.english ? (const char *[]){"Off","Station clock","Vinyl","Starlight"}[saver] :
                             (const char *[]){"끔","벽시계","레코드","별밤"}[saver];
        break;
    case SET_VISUAL:
        k=settings.english ? "Visualizer" : "시각화";
        v=visual ? (settings.english ? "Spectrum" : "스펙트럼") : (settings.english ? "Stereo" : "좌우 레벨");
        break;
    case SET_START: k=settings.english ? "Start sound" : "시작 소리"; v=start_quiet ? T(T_V_OFF) : T(T_V_ON); break;
    case SET_FIND: k=settings.english ? "Find in folder" : "폴더 검색"; v="SELECT + UP"; break;
#endif
    case SET_INFO_CPU: snprintf(buf, 128, "%s", lib_info_cpu); return;
    case SET_INFO_MEMORY: snprintf(buf, 128, "%s", lib_info_memory); return;
    case SET_INFO_VERSION: snprintf(buf, 128, "%s %s (DS)", T(T_INFO_VERSION), NTR_VERSION); return;
    }
    snprintf(buf, 128, "%s: %s", k, v);
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

void lib_row(int i, ui_row_t *row, char *buf, const char *audible)
{
    row->kind = lib_row_kind(i);
    row->flags = i == lib.cursor ? UI_ROWF_CURSOR : 0;
    row->name = buf;
    buf[0] = 0;
    if (lib.kind == LIST_SETTINGS)
    {
        setting_text(i, buf);
        return;
    }
    if (i < lib.virt)
    {
        snprintf(buf, 128, "%s", T(i == ROOT_FAVORITES ? T_FAVORITES : i == ROOT_SETTINGS ? T_SETTINGS : T_DRAWER));
        return;
    }
    if (i - lib.virt >= lib.count)
        return;
    const entry_t *e = &lib.entries[i - lib.virt];
    row->name = lib.kind != LIST_FOLDER ? base_name(e->name) : e->name;
    if (e->dir)
        return;
    unsigned song;
    size_t length = song_split(row->name, strlen(row->name), &song);
    if (song)
    {
        utf8_copy(buf, 120, row->name, length);
        sprintf(buf + strlen(buf), " #%u", song);
        row->name = buf;
    }
    if (audible && audible[0])
    {
        size_t n = strlen(lib.cwd);
        if (!strncmp(audible, lib.cwd, n) && same_entry(e->name, audible + n))
            row->flags |= UI_ROWF_PLAYING;
    }
    // The star does not depend on anything being played.
    if (lib.kind == LIST_FAVORITES || fav_contains_rel(e->name, lib.cwd))
        row->flags |= UI_ROWF_FAVORITE;
}

// --- Favourites -----------------------------------------------------------

static const char *relative(const char *full)
{
    size_t n = strlen(LIB_ROOT);
    return strncmp(full, LIB_ROOT, n) ? NULL : full + n;
}

static int fav_find(const char *rel)
{
    for (int i = 0; i < nfavs; i++)
        if (!strcmp(favs[i], rel))
            return i;
    return -1;
}

bool fav_contains(const char *full)
{
    const char *rel = full ? relative(full) : NULL;
    return rel && fav_find(rel) >= 0;
}

bool fav_contains_rel(const char *name, const char *cwd)
{
    if (!nfavs)
        return false;
    const char *dir = relative(cwd);
    if (!dir)
        return false;
    size_t dn = strlen(dir);
    for (int i = 0; i < nfavs; i++)
        if (!strncmp(favs[i], dir, dn) && same_entry(name, favs[i] + dn))
            return true;
    return false;
}

int fav_count(void)
{
    return nfavs;
}

// favorites.txt is the committed list. FAV_NEW is the next list while it is
// written and FAV_OLD the previous one while the two are swapped (FAT cannot
// rename over an existing file). A complete list exists at every step.
#define FAV_NEW SETTINGS_DIR "/favorites.new"
#define FAV_OLD SETTINGS_DIR "/favorites.bak"
// Longest path the browser lists (511 bytes with the root prefix).
#define FAV_PATH_MAX (511 - (sizeof(LIB_ROOT) - 1))

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

void fav_load(void)
{
    while (nfavs)
        free(favs[--nfavs]);
    // Without favorites.txt a save stopped between its two renames: take
    // the finished new list, else the previous one.
    static const char *const sources[] = { FAVORITES_FILE, FAV_NEW, FAV_OLD };
    FILE *f = NULL;
    for (unsigned i = 0; i < sizeof(sources) / sizeof(sources[0]) && !f; i++)
        f = fopen(sources[i], "rb");
    if (!f)
        return;
    static char line[600];
    bool first = true, skip = false;
    while (nfavs < LIB_MAX_FAVORITES && fgets(line, sizeof(line), f))
    {
        size_t n = strlen(line);
        // A line longer than the buffer arrives in pieces: drop all of them.
        bool cut = n == sizeof(line) - 1 && line[n - 1] != '\n';
        bool rest = skip, start = first;
        skip = cut;
        first = false;
        if (rest || cut)
            continue;
        char *p = line;
        if (start && !strncmp(p, "\xEF\xBB\xBF", 3))
            p += 3;     // byte order mark left by a text editor
        n = strcspn(p, "\r\n");
        p[n] = 0;
        if (!n || n > FAV_PATH_MAX || !fav_path_ok(p) || !decoder_supported(p) || fav_find(p) >= 0)
            continue;
        char *copy = strdup(p);
        if (!copy)
            break;
        favs[nfavs++] = copy;
    }
    fclose(f);
}

bool fav_save(void)
{
    if (!lib_card_ok || !settings_dir())
        return false;
    // An earlier save stopped between its renames: commit its list first, so
    // the file written below is never the only complete copy.
    bool had = exists(FAVORITES_FILE);
    if (!had && exists(FAV_NEW))
    {
        if (rename(FAV_NEW, FAVORITES_FILE))
            return false;
        had = true;
    }
    FILE *f = fopen(FAV_NEW, "wb");
    if (!f)
        return false;
    bool ok = true;
    for (int i = 0; i < nfavs && ok; i++)
        ok = fputs(favs[i], f) >= 0 && fputc('\n', f) != EOF;
    ok = fclose(f) == 0 && ok;
    if (pump)
        pump();
    if (!ok)
    {
        remove(FAV_NEW);
        return false;
    }
    if (had)
    {
        remove(FAV_OLD);
        if (rename(FAVORITES_FILE, FAV_OLD))
        {
            remove(FAV_NEW);
            return false;
        }
    }
    if (rename(FAV_NEW, FAVORITES_FILE))
    {
        // Put the previous list back. If that fails too, both copies stay
        // on the card and fav_load() finds the new one.
        if (had && rename(FAV_OLD, FAVORITES_FILE) == 0)
            remove(FAV_NEW);
        return false;
    }
    remove(FAV_OLD);
    if (pump)
        pump();
    return true;
}

int fav_toggle(const char *full)
{
    const char *rel = full ? relative(full) : NULL;
    if (!rel || !rel[0])
        return -1;
    int i = fav_find(rel);
    if (i >= 0)
    {
        free(favs[i]);
        memmove(&favs[i], &favs[i + 1], (nfavs - i - 1) * sizeof(favs[0]));
        nfavs--;
        return 0;
    }
    // Only what fav_load() takes back after a restart.
    if (nfavs >= LIB_MAX_FAVORITES || strlen(rel) > FAV_PATH_MAX || !fav_path_ok(rel))
        return -1;
    char *copy = strdup(rel);
    if (!copy)
        return -1;
    favs[nfavs++] = copy;
    return 1;
}
