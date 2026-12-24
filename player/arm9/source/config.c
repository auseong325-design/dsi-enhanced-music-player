#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "config.h"
#include "eq.h"
#include "storage.h"
#include "tone.h"

extern int music_settings(config_t *, size_t, const char *, size_t, int);

#define FILE_NAME "_dsimusic.cfg"
#define BUF_SIZE 1536

bool language_en;
_Static_assert(sizeof(preferences_t) == 21 && SAVER_COUNT == 7 && TONE_COUNT == 5 && FN_COUNT == 20 && ALL_VIEWS == 15, "settings ABI");

static char root[16] = "fat:/";

// The storage driver must only see 32-byte-aligned buffers (unaligned
// transfers corrupt data on the DSpico; see engine/decoder.c).
static char buf[BUF_SIZE] __attribute__((aligned(32)));

void config_set_root(const char *r)
{
    snprintf(root, sizeof(root), "%s", r);
}

const char *config_root(void)
{
    return root;
}

static void file_path(char *out, size_t len)
{
    snprintf(out, len, "%s%s", root, FILE_NAME);
}

bool config_load(config_t *c)
{
    memset(c, 0, sizeof(*c));
    c->headroom_step = 1;           // -1 dB
    c->list_flow = 1;
    c->prefs.effects = FX_IDLE;
    c->prefs.top_cycle = ALL_VIEWS;
    c->prefs.start_sound = 1;

    char path[64];
    file_path(path, sizeof(path));
    size_t n = store_load(path, buf, sizeof(buf), true);
    return n && music_settings(c, sizeof(*c), buf, n, eq_preset_count);
}

bool config_save(const config_t *c)
{
    if (!memchr(c->theme_id, 0, sizeof(c->theme_id)) || !memchr(c->path, 0, sizeof(c->path))
        || strpbrk(c->path, "\n\r") || strpbrk(c->theme_id, "\n\r")) return false;
    const preferences_t *p = &c->prefs;
    if (p->english > 1 || p->effects >= FX_COUNT || p->still > 1 ||
        p->saver >= SAVER_COUNT || p->lid_lock > 1 || p->start_sound > 1 || p->usb > USB_PREFS ||
        USB_TONE(p->usb_sound) >= TONE_COUNT || USB_EQ(p->usb_sound) > (unsigned)eq_preset_count) return false;
    char keys[BIND_COUNT + 1];
    for (int b = 0; b < BIND_COUNT; b++)
    {
        if (p->binding[b] >= FN_COUNT) return false;
        keys[b] = 'A' + p->binding[b];
    }
    keys[BIND_COUNT] = 0;
    char eqc[64];
    int k = 0;
    for (int b = 0; b < EQ_BANDS; b++)
        k += snprintf(eqc + k, sizeof(eqc) - k, b ? ",%d" : "%d", c->eq_custom[b]);
    int n = snprintf(buf, BUF_SIZE,
                     "volume=%d\nheadroom=%d\nreplaygain=%d\nlist_big=%d\ntop_view=%d\nrepeat=%d\nshuffle=%d\ntheme=%d\n"
                     "theme_id=%s\nlist_flow=%d\nblock=%d\nidle=%d\neconomy=%d\nqueue_crc=%lu\nqueue_track=%lu\n"
                     "eq_on=%d\neq_preset=%d\neq_custom=%s\ntone=%d\npath=%s\npos_ms=%lu\n"
                     "english=%u\neffects=%u\nstill=%u\nsaver=%u\nlid_lock=%u\nbuttons=%s\ntop_cycle=%u\nusb=%u\nusb_sound=%u\nstart_sound=%u\n"
                     "mp3_point=%lu,%lu,%lu,%lu,%lu,%lu\n",
                     c->vol_db, c->headroom_step, c->replaygain, c->list_big, c->top_view, c->repeat, c->shuffle, c->theme,
                     c->theme_id, c->list_flow, c->block, c->idle, c->economy,
                     (unsigned long)c->queue_crc, (unsigned long)c->queue_track,
                     c->eq_on, c->eq_preset, eqc, c->tone, c->path, (unsigned long)c->pos_ms,
                     p->english, p->effects, p->still, p->saver, p->lid_lock, keys, view_mask(p), p->usb, p->usb_sound, p->start_sound,
                     (unsigned long)(uint32_t)c->point.sample, (unsigned long)(c->point.sample >> 32),
                     (unsigned long)c->point.ordinal, (unsigned long)c->point.offset,
                     (unsigned long)c->point.guard, (unsigned long)c->point.estimated);
    if (n <= 0 || n >= BUF_SIZE)
        return false;
    char path[64];
    file_path(path, sizeof(path));
    return store_save(path, buf, n);
}
