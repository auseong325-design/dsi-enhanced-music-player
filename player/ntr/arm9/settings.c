#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "library.h"
#include "settings.h"
#include "util.h"

#define MAGIC 0x4D53444Eu   // "NDSM"
#define VERSION 1
#define SLOT_STEP 1024      // distance between the two copies (whole sectors)

#define ROOT_LEN (sizeof(LIB_ROOT) - 1)

_Static_assert(sizeof(settings_t) == 540 && offsetof(settings_t, sequence) == 18 &&
               sizeof(settings_t) <= SLOT_STEP, "settings record layout");
// The joined path lies exactly over the two split fields.
_Static_assert(offsetof(settings_t, resume_list) == 17 && offsetof(settings_t, resume_dir) == 24 &&
               offsetof(settings_t, resume_name) == 280 && offsetof(settings_t, resume_path) == 24 &&
               sizeof(((settings_t *)0)->resume_path) == RESUME_PATH_MAX + 1 &&
               offsetof(settings_t, check) == 536, "resume point layout");

settings_t settings;
static settings_t saved;
static int slot = -1;       // copy that holds 'saved' on the card, -1 = none

static uint32_t checksum(const settings_t *s)
{
    // FNV-1a over everything but the check word.
    const uint8_t *p = (const uint8_t *)s;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < offsetof(settings_t, check); i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static void defaults(settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->magic = MAGIC;
    s->version = VERSION;
    s->size = sizeof(*s);
    s->volume = 24;
    s->resume = RESUME_PAUSED;
}

static bool valid(const settings_t *s)
{
    return s->magic == MAGIC && s->version == VERSION && s->size == sizeof(*s) &&
           s->check == checksum(s) && s->volume <= 31 && s->repeat <= 2 && s->shuffle <= 1 &&
           s->english <= 1 && s->resume < RESUME_MODES && s->lid < LID_MODES &&
           s->sound < SOUND_MODES && s->screen_off < SCREEN_OFF_MODES && s->resume_list < RESUME_LISTS &&
           (s->resume_list >= RESUME_LIST_FOLDER_LONG ?
                memchr(s->resume_path, 0, sizeof(s->resume_path)) != NULL :
                memchr(s->resume_dir, 0, sizeof(s->resume_dir)) &&
                memchr(s->resume_name, 0, sizeof(s->resume_name)));
}

// --- Resume point ---------------------------------------------------------------
// One rule for what is stored and for what is taken back: 'dir' ('dn'
// bytes) is the card root or a folder below it with its trailing '/',
// 'name' ('nn' bytes) is one entry of that folder, or for favourites a path
// below the root. Both are whole UTF-8 text, hold no "." or ".." component
// and nothing a FAT name cannot (but the number of a song in its file after
// the name), and are one path of at most
// RESUME_PATH_MAX bytes together.
static bool resume_ok(const char *dir, size_t dn, const char *name, size_t nn, bool favorites)
{
    if (!nn || dn < ROOT_LEN || dn + nn > RESUME_PATH_MAX || memcmp(dir, LIB_ROOT, ROOT_LEN) ||
        dir[dn - 1] != '/' || !utf8_ok(dir, dn) || !utf8_ok(name, nn) || !path_ok(name, song_split(name, nn, NULL)))
        return false;
    if (favorites)
        return dn == ROOT_LEN;
    return !memchr(name, '/', nn) && (dn == ROOT_LEN || path_ok(dir + ROOT_LEN, dn - ROOT_LEN - 1));
}

void settings_resume_clear(void)
{
    memset(settings.resume_path, 0, sizeof(settings.resume_path));
    settings.resume_list = RESUME_LIST_FOLDER;
    settings.resume_ms = 0;
}

bool settings_resume_set(const char *dir, const char *name, uint32_t ms)
{
    size_t dn = strlen(dir), nn = strlen(name);
    bool favorites = memchr(name, '/', nn) != NULL;
    // The old point goes in every case: 'dir' and 'name' are the track that
    // is audible now.
    settings_resume_clear();
    if (!resume_ok(dir, dn, name, nn, favorites))
        return false;
    if (dn < sizeof(settings.resume_dir) && nn < sizeof(settings.resume_name))
    {
        memcpy(settings.resume_dir, dir, dn);
        memcpy(settings.resume_name, name, nn);
        settings.resume_list = favorites ? RESUME_LIST_FAVORITES : RESUME_LIST_FOLDER;
    }
    else
    {
        // dn + nn <= RESUME_PATH_MAX: the terminator is in the field.
        memcpy(settings.resume_path, dir, dn);
        memcpy(settings.resume_path + dn, name, nn);
        settings.resume_list = favorites ? RESUME_LIST_FAVORITES_LONG : RESUME_LIST_FOLDER_LONG;
    }
    settings.resume_ms = ms;
    return true;
}

bool settings_resume_get(const char **dir, const char **name, bool *favorites)
{
    static char folder[RESUME_PATH_MAX + 1];    // not on the ARM9 stack
    const settings_t *s = &settings;
    const char *d, *n;
    size_t dn, nn;
    bool fav = s->resume_list == RESUME_LIST_FAVORITES || s->resume_list == RESUME_LIST_FAVORITES_LONG;
    if (s->resume_list >= RESUME_LISTS)
        return false;
    if (s->resume_list >= RESUME_LIST_FOLDER_LONG)
    {
        // One path: a favourite is everything below the root, a folder
        // entry is what follows the last '/'. A '/' is never part of a
        // longer UTF-8 sequence, so neither half is cut inside a character.
        const char *end = memchr(s->resume_path, 0, sizeof(s->resume_path));
        if (!end)
            return false;
        size_t len = (size_t)(end - s->resume_path);
        dn = len;
        if (fav)
            dn = len < ROOT_LEN ? len : ROOT_LEN;
        else
            while (dn && s->resume_path[dn - 1] != '/')
                dn--;
        d = s->resume_path;
        n = d + dn;
        nn = len - dn;
    }
    else
    {
        const char *de = memchr(s->resume_dir, 0, sizeof(s->resume_dir));
        const char *ne = memchr(s->resume_name, 0, sizeof(s->resume_name));
        if (!de || !ne)
            return false;
        d = s->resume_dir;
        dn = (size_t)(de - d);
        n = s->resume_name;
        nn = (size_t)(ne - n);
    }
    if (!resume_ok(d, dn, n, nn, fav))
        return false;
    memcpy(folder, d, dn);      // dn < RESUME_PATH_MAX: resume_ok() saw a name behind it
    folder[dn] = 0;
    *dir = folder;
    *name = n;
    *favorites = fav;
    return true;
}

void settings_load(void)
{
    defaults(&settings);
    slot = -1;
    FILE *f = fopen(SETTINGS_FILE, "rb");
    if (f)
    {
        for (int i = 0; i < 2; i++)
        {
            settings_t s;
            if (fseek(f, (long)i * SLOT_STEP, SEEK_SET) || fread(&s, 1, sizeof(s), f) != sizeof(s) ||
                !valid(&s))
                continue;
            // The counter wraps: compare as a signed distance.
            if (slot < 0 || (int16_t)(uint16_t)(s.sequence - settings.sequence) > 0)
            {
                settings = s;
                slot = i;
            }
        }
        fclose(f);
    }
    saved = settings;
}

bool settings_dirty(void)
{
    return memcmp(&saved, &settings, offsetof(settings_t, check)) != 0;
}

bool settings_dir(void)
{
    struct stat st;
    if (stat(SETTINGS_DIR, &st) == 0)
        return S_ISDIR(st.st_mode);
    return mkdir(SETTINGS_DIR, 0777) == 0;
}

bool settings_save(void)
{
    if (!settings_dirty())
        return true;
    if (!settings_dir())
        return false;
    settings_t s = settings;
    s.magic = MAGIC;
    s.version = VERSION;
    s.size = sizeof(s);
    s.sequence = (uint16_t)(saved.sequence + 1);
    s.check = checksum(&s);
    // The copy that is not the current one; a new file starts with the first.
    int target = slot == 0 ? 1 : 0;
    FILE *f = fopen(SETTINGS_FILE, "r+b");
    if (!f)
    {
        f = fopen(SETTINGS_FILE, "wb");
        target = 0;
    }
    if (!f)
        return false;
    bool ok = true;
    if (target)
    {
        // First use of the second copy: grow the file with zeros instead of
        // seeking past its end.
        static const char zero[64];
        long size = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
        ok = size >= 0;
        while (ok && size < SLOT_STEP)
        {
            size_t n = (size_t)(SLOT_STEP - size) < sizeof(zero) ? (size_t)(SLOT_STEP - size) : sizeof(zero);
            ok = fwrite(zero, 1, n, f) == n;
            size += (long)n;
        }
    }
    ok = ok && fseek(f, (long)target * SLOT_STEP, SEEK_SET) == 0 &&
         fwrite(&s, 1, sizeof(s), f) == sizeof(s);
    ok = fclose(f) == 0 && ok;
    if (ok)
    {
        settings = s;
        saved = s;
        slot = target;
    }
    return ok;
}
