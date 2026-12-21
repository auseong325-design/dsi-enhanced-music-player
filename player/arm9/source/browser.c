#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "browser.h"
#include "decoder.h"

static const char *drives[] = { "fat:/", "sd:/" };

extern int music_sort_entries(entry_t *, size_t, void (*)(void));
static void (*refill)(void);

void browser_set_pump(void (*pump)(void)) { refill = pump; }

typedef struct browser_block {
    struct browser_block *next;
    uint16_t used, cap;
    char data[];
} browser_block_t;

void browser_close(browser_t *b)
{
    while (b->names)
    {
        browser_block_t *next = b->names->next;
        free(b->names);
        b->names = next;
    }
    free(b->entries);
    *b = (browser_t){0};
}

static bool add(browser_t *b, int *cap, const char *name, bool dir)
{
    size_t n = strlen(name) + 1;
    if (b->count >= UINT16_MAX || n + strlen(b->cwd) > 512) return false;
    if (b->count == *cap)
    {
        int ncap = *cap ? *cap * 2 : 32;
        entry_t *e = realloc(b->entries, ncap * sizeof(entry_t));
        if (e == NULL) return false;
        b->entries = e;
        *cap = ncap;
    }
    // Names never move, even when growing the entry array. Small directories
    // use a single 512-byte payload. Large ones use 4 KiB chunks.
    browser_block_t *p = b->names;
    if (!p || p->used + n > p->cap)
    {
        unsigned size = p ? 4096 : 512;
        p = calloc(1, sizeof(*p) + size);
        if (!p) return false;
        p->next = b->names;
        p->cap = size;
        b->names = p;
    }
    memcpy(p->data + p->used, name, n);
    b->entries[b->count++] = (entry_t){ p->data + p->used, dir };
    p->used += n;
    return true;
}

static bool list_folder(browser_t *b, const char *path, bool lists_only)
{
    int cap = 0;

    if (path[0] == '\0')
    {
        b->cwd[0] = '\0';
        for (unsigned i = 0; i < sizeof(drives) / sizeof(drives[0]); i++)
        {
            DIR *d = opendir(drives[i]);
            if (d)
            {
                closedir(d);
                if (!add(b, &cap, drives[i], true))
                    return false;
            }
        }
        return b->count > 0;
    }

    size_t len = strlen(path);
    if (len + (path[len - 1] != '/') >= sizeof(b->cwd))
        return false;
    DIR *d = opendir(path);
    if (d == NULL)
        return false;
    snprintf(b->cwd, sizeof(b->cwd), "%s", path);
    if (b->cwd[len - 1] != '/')
        strcat(b->cwd, "/");

    unsigned visited = 0;
    for (;;)
    {
        if (++visited % 32 == 0 && refill) refill();
        errno = 0;
        struct dirent *e = readdir(d);
        if (!e) break;
        if (e->d_name[0] == '.') continue;
        // _dsmusic is the DS build's data folder on a shared card. Only the
        // drive root is reserved; a user's Music/_dsmusic still lists.
        if (strchr(b->cwd,'/')==b->cwd+strlen(b->cwd)-1 &&
            (!strcasecmp(e->d_name,"_dsimusic") || !strcasecmp(e->d_name,"_dsiplayer") ||
             !strcasecmp(e->d_name,"_dsmusic") ||
             !strcasecmp(e->d_name,"System Volume Information"))) continue;
        if (lists_only && music_list_format(e->d_name)<0) continue;
        bool dir;
        if (e->d_type == DT_DIR)
            dir = true;
        else if (e->d_type == DT_REG)
            dir = false;
        else
        {
            static char full[512];
            struct stat st;
            int n = snprintf(full, sizeof(full), "%s%s", b->cwd, e->d_name);
            if (n < 0 || (size_t)n >= sizeof(full) || stat(full, &st))
            {
                closedir(d);
                return false;
            }
            dir = S_ISDIR(st.st_mode);
            if (!dir && !S_ISREG(st.st_mode)) continue;
        }
        if (lists_only && dir) continue;
        if (dir || decoder_supported(e->d_name) || music_list_format(e->d_name) >= 0 || music_view_kind(e->d_name))
        {
            if (!add(b, &cap, e->d_name, dir))
            {
                closedir(d);
                return false;
            }
        }
    }
    int error = errno;
    if (closedir(d) || error) return false;
    if (b->count && b->count < cap)
    {
        entry_t *exact = realloc(b->entries, b->count * sizeof(entry_t));
        if (exact) b->entries = exact;
    }
    return music_sort_entries(b->entries, b->count, refill) != 0;
}

static bool open_folder(browser_t *b, const char *path, bool lists_only)
{
    browser_t next = {0};
    if (!list_folder(&next, path, lists_only))
    {
        browser_close(&next);
        return false;
    }
    next.revision = b->revision + 1;
    browser_close(b);
    *b = next;
    return true;
}

bool browser_open(browser_t *b, const char *path)
{
    return open_folder(b,path,false);
}

bool browser_lists(browser_t *b, const char *path)
{
    return open_folder(b,path,true);
}

const char *browser_path(const browser_t *b, int index)
{
    static char full[512];
    snprintf(full, sizeof(full), "%s%s", b->cwd, b->entries[index].name);
    return full;
}

bool browser_enter(browser_t *b)
{
    if (b->count == 0 || !b->entries[b->cursor].dir)
        return false;
    return browser_open(b, browser_path(b, b->cursor));
}

void browser_up(browser_t *b)
{
    if (b->cwd[0] == '\0')
        return;
    char path[256];
    snprintf(path, sizeof(path), "%s", b->cwd);
    size_t len = strlen(path);
    // "fat:/" -> drive list
    if (len > 0 && path[len - 1] == '/' && strchr(path, '/') == path + len - 1)
    {
        browser_open(b, "");
        return;
    }
    // Strip trailing slash, then the last component; remember it to re-select.
    path[len - 1] = '\0';
    char *slash = strrchr(path, '/');
    if (!slash)
        return;
    char child[256];
    snprintf(child, sizeof(child), "%s", slash + 1);
    slash[1] = '\0';
    if (!browser_open(b, path))
        return;
    for (int i = 0; i < b->count; i++)
    {
        if (b->entries[i].dir && strcmp(b->entries[i].name, child) == 0)
        {
            b->cursor = i;
            break;
        }
    }
}
