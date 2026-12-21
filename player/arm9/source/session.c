#include "session.h"
#include "storage.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
