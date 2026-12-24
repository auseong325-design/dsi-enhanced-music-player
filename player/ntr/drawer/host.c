// The player's side of host.h.
#include <nds.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#include "audio.h"
#include "drawer.h"
#include "library.h"
#include "pages.h"
#include "player.h"
#include "pocket.h"
#include "settings.h"
#include "ui.h"

void host_now(host_now_t *n)
{
    pl_now_t now;
    player_now(&now);
    memset(n, 0, sizeof(*n));
    n->valid = now.info && now.path && *now.path;
    n->state = now.state == PL_PLAYING || now.state == PL_BUFFERING ? HOST_PLAYING :
               now.state == PL_PAUSED ? HOST_PAUSED : HOST_STOPPED;
    n->index = now.order - 1;
    n->count = now.count;
    n->path = now.path;
    n->info = now.info;
    n->pos_ms = now.elapsed_ms;
    n->len_ms = now.duration_ms;
    n->serial = now.serial;
}

bool host_quiet(void)
{
    pl_now_t now;
    player_now(&now);
    return (now.state != PL_PLAYING && now.state != PL_BUFFERING) || !player_hungry() || audio_level() >= AUDIO_RING / 2;
}

bool host_loading(void)
{
    pl_now_t now;
    player_now(&now);
    return now.state == PL_BUFFERING;
}

void host_toggle(void) { player_toggle(); }
void host_step(int by) { if (by < 0) player_prev(); else player_next(); }
void host_seek(uint32_t ms) { player_seek(ms); }
int host_volume(void) { return settings.volume; }
void host_set_volume(int v) { drawer_volume(v); }
void host_fade(unsigned gain) { drawer_fade(gain); }
int host_repeat(void) { return settings.repeat; }
void host_set_repeat(int mode) { player_set_repeat(mode); }
bool host_shuffle(void) { return settings.shuffle; }
void host_set_shuffle(bool on) { player_set_shuffle(on); }
bool host_play(const char *path, uint32_t ms) { return drawer_play(path, ms, false); }

bool host_play_list(char *const *names, int count, int start)
{
    entry_t *list = calloc(count, sizeof(*list));
    if (!list) return false;
    for (int i = 0; i < count; i++) list[i].name = names[i];
    const bool ok = drawer_play_list(list, count, start);
    free(list);
    return ok;
}

bool host_queue(int at, char path[512]) { return player_queue_at(at, path); }
bool host_peek(int16_t *lr, uint32_t frames) { return audio_peek(lr, frames); }

const uint16_t *host_cover(void)
{
    pl_now_t now;
    player_now(&now);
    const uint16_t *art = pages_art(now.serial);
    return art ? art : VRAM_B + 256 * 192;      // the picture of the skin
}

const uint16_t *host_colors(void) { return theme_colors(); }
const uint16_t *host_backdrop(void) { return VRAM_D; }
uint16_t *host_screen(int s) { return drawer_screen(s); }
bool host_english(void) { return settings.english; }

uint32_t host_status_key(void)
{
    const ui_snapshot_t *s = drawer_snapshot();
    const uint32_t part[] = {s->hour << 8 | s->minute, s->track_number | s->track_count << 16,
                             s->state | s->shuffle << 3 | s->repeat << 4 | s->battery << 8 | s->charging << 12 | s->palette << 16};
    uint32_t h = 2166136261u;
    for (int i = 0; i < 3; i++) h = (h ^ part[i]) * 16777619u ^ h >> 15;
    return h;
}

void host_status(uint16_t *fb) { skin_status(fb, drawer_snapshot()); }
void host_tap(void) {}
void host_pump(void) { drawer_pump(); }
void host_rest(bool on) { player_rest(on); }
bool host_spare(void) { return drawer_spare(); }
void host_files_changed(void) { drawer_files_changed(); }
bool host_show(const char *path) { return drawer_show(path); }
uint32_t host_queue_serial(void) { return player_queue_serial(); }
void host_queue_play(int at) { player_play_at(at); }
bool host_jpeg(const char *path, uint16_t *px, int w, int h) { return pages_jpeg(path, px, w, h); }
