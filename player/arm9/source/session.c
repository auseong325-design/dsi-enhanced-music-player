#include "session.h"
#include "storage.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static uint32_t saved_revision, saved_crc;
extern int music_snapshot_valid(const void *data, size_t len, int shuffle);

typedef struct {
    char magic[4];
    uint32_t count, bytes, clips;
} snapshot_t;

_Static_assert(sizeof(snapshot_t) == 16 && sizeof(music_slot_t) == 8 && sizeof(music_clip_t) == 24 &&
               offsetof(music_clip_t, title) == 8 && offsetof(music_clip_t, track) == 20, "DSQ2 layout");
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error DSQ2 requires a little-endian target
#endif


static void path_for(char path[96], const char *filename)
{
    snprintf(path, 96, "%s_dsimusic/%s", config_root(), filename);
}

bool session_restore(const config_t *cfg)
{
    if (!cfg->queue_crc) return false;
    char file[96];
    path_for(file, "queue.dat");
    size_t size;
    char *data = store_read(file, (4u << 20) + sizeof(snapshot_t), &size, cfg->queue_crc);
    if (!data) return false;
    music_queue_t candidate = {0};
    bool ok;
    if (size >= 4 && !memcmp(data, "DSQ2", 4))
    {
        ok = music_snapshot_valid(data, size, cfg->shuffle);
        if (ok)
        {
            snapshot_t h;
            memcpy(&h, data, sizeof(h));
            // Reuse the file allocation. No second 4 MiB queue during boot.
            memmove(data, data + sizeof(h), h.bytes);
            candidate.slots = (music_slot_t *)data;
            candidate.count = h.count;
            candidate.bytes = h.bytes;
            char *after = data + h.count * sizeof(music_slot_t);
            candidate.clips = h.clips ? (music_clip_t *)after : NULL;
            candidate.text = after + h.clips * h.count * sizeof(music_clip_t);
            data = NULL;
        }
    }
    else
        ok = playlist_parse(config_root(), data, size, 1, &candidate); // v0.28–30
    free(data);
    if (cfg->queue_track >= (uint32_t)candidate.count) ok = false;
    if (ok)
    {
        static char path[512];
        int index = candidate.slots[cfg->queue_track].order;
        music_queue_path(&candidate, index, path);
        ok = !strcmp(path, cfg->path) &&
             player_resume_queue(&candidate, index, cfg->pos_ms, &cfg->point);
    }
    free(candidate.slots);
    if (ok)
    {
        saved_revision = player_queue_revision();
        saved_crc = cfg->queue_crc;
    }
    return ok;
}

bool session_snapshot(config_t *cfg)
{
    if (!player_custom_queue() || !player_queue_len())
    {
        cfg->queue_crc = cfg->queue_track = 0;
        return true;
    }
    int pos = player_queue_pos();
    if (pos < 0) return false;
    if (saved_revision != player_queue_revision())
    {
        char path[96];
        path_for(path, "queue.dat");
        const music_queue_t *q = player_queue_snapshot();
        snapshot_t header = { {'D','S','Q','2'}, q->count, q->bytes, q->clips != NULL };
        if (!store_save_record(path, &header, sizeof(header), q->slots, q->bytes,
                               cfg->queue_crc, &saved_crc)) return false;
        saved_revision = player_queue_revision();
    }
    cfg->queue_crc = saved_crc;
    cfg->queue_track = pos;
    return true;
}

bool session_export(char *name, size_t cap)
{
    const music_queue_t *q = player_queue_snapshot();
    if (!name || !cap || !q->count) return false;
    char path[96];
    bool ok = false;
    // Never overwrite an existing playlist, including one created on a PC.
    path_for(path, "");
    int first = store_first_number(path, "DSi-", ".m3u8");
    for (int i = first; i > 0 && i <= 9999; i++)
    {
        int n = snprintf(name, cap, "DSi-%04d.m3u8", i);
        if (n < 1 || (size_t)n >= cap) break;
        path_for(path, name);
        if (playlist_export(path, q))
        {
            ok = true;
            break;
        }
        if (errno != EEXIST) break;
    }
    return ok;
}

static bool reserved(const char *base, size_t n)
{
    // Windows reserves these with any extension and with trailing spaces.
    static const char *const names[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
    static const char *const digits[] = {"0","1","2","3","4","5","6","7","8","9","\xc2\xb9","\xc2\xb2","\xc2\xb3"};
    while (n && base[n - 1] == ' ') n--;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); i++)
        if (n == strlen(names[i]) && !strncasecmp(base, names[i], n)) return true;
    if (n < 4 || (strncasecmp(base, "COM", 3) && strncasecmp(base, "LPT", 3))) return false;
    for (size_t i = 0; i < sizeof(digits) / sizeof(*digits); i++)
        if (n == 3 + strlen(digits[i]) && !memcmp(base + 3, digits[i], n - 3)) return true;
    return false;
}

static bool utf8_ok(const unsigned char *s, size_t n)
{
    for (size_t i = 0; i < n;)
    {
        unsigned c = s[i], more = c < 0x80 ? 0 : (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 :
                                  (c & 0xf8) == 0xf0 ? 3 : 4;
        if (more > 3 || (more && c < 0xc2) || c > 0xf4 || i + more >= n) return false;
        for (unsigned k = 1; k <= more; k++)
            if ((s[i + k] & 0xc0) != 0x80) return false;
        i += more + 1;
    }
    return true;
}

bool session_name(const char *typed, char *file, size_t cap)
{
    if (!typed || !file || !cap) return false;
    const char *b = typed;
    size_t n = strlen(b);
    while (n && *b == ' ') { b++; n--; }
    while (n && b[n - 1] == ' ') n--;
    // "Mix.m3u8" means "Mix", never "Mix.m3u8.m3u8".
    if (n >= 5 && !strncasecmp(b + n - 5, ".m3u8", 5)) n -= 5;
    if (!n || b[n - 1] == '.' || b[n - 1] == ' ' || !utf8_ok((const unsigned char *)b, n)) return false;
    for (size_t i = 0; i < n; i++)
    {
        unsigned char c = (unsigned char)b[i];
        if (c < 0x20 || c == 0x7f || strchr("<>:\"/\\|?*", c)) return false;
    }
    const char *dot = memchr(b, '.', n);
    if (reserved(b, dot ? (size_t)(dot - b) : n)) return false;
    int w = snprintf(file, cap, "%.*s.m3u8", (int)n, b);
    return w > 0 && (size_t)w < cap;
}

export_result_t session_export_as(const char *typed, char *name, size_t cap)
{
    const music_queue_t *q = player_queue_snapshot();
    if (!name || !cap) return EXPORT_FAILED;
    name[0] = 0;
    if (!q->count) return EXPORT_EMPTY;
    if (!typed || !*typed) return session_export(name, cap) ? EXPORT_SAVED : EXPORT_FAILED;
    char path[192];
    if (!session_name(typed, name, cap)) return EXPORT_NAME;
    int n = snprintf(path, sizeof(path), "%s_dsimusic/%s", config_root(), name);
    if (n < 1 || (size_t)n >= sizeof(path)) return EXPORT_NAME;
    // store_create looks the name up before any open: an existing file, in
    // any letter case on FAT, stays untouched and the caller gets EEXIST.
    if (playlist_export(path, q)) return EXPORT_SAVED;
    int error = errno;
    name[0] = 0;
    return error == EEXIST ? EXPORT_EXISTS : EXPORT_FAILED;
}
