// The DSi player's functions that the drawer's pages call, on top of the DS
// player (host.h).
#include "ds.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "../../arm9/source/app.h"
#include "../../arm9/source/audio_out.h"
#include "../../arm9/source/player.h"
#include "../../arm9/source/playlist.h"
#include "../../arm9/source/session.h"
#include "../../arm9/source/studio/shell.h"
#include "host.h"
#include "port.h"

static app_model_t model;
static char next_song[512];             // added to the queue: the DS plays it at once instead
char media_lyr_key[1];

const char *config_root(void) { return "fat:/"; }

void studio_player_now(now_playing_t *np)
{
    host_now_t n;
    host_now(&n);
    memset(np, 0, sizeof(*np));
    np->valid = n.valid;
    np->index = n.index;
    np->count = n.count;
    np->path = n.path ? n.path : "";
    if (n.info) np->info = *n.info;
    np->pos_ms = np->source_ms = n.pos_ms;
    np->len_ms = n.len_ms;
    np->state = n.state == HOST_PLAYING ? PS_PLAYING : n.state == HOST_PAUSED ? PS_PAUSED : PS_STOPPED;
}

// Steps of 1.5 dB on the DS, whole decibels here. -41 = silence.
static int decibels(void)
{
    const int v = host_volume(), db = -(31 - v) * 3 / 2;
    return !v ? -41 : db < -40 ? -40 : db;
}

void port_model(void)
{
    studio_player_now(&model.np);
    model.mode = MODE_BROWSER;
    model.vol_db = decibels();
    model.repeat = host_repeat();
    model.shuffle = host_shuffle();
    now_model(&model);
}

const app_model_t *link_model(void) { return &model; }
void app_model(app_model_t *m, bool status) { port_model(); *m = model; }
app_mode_t app_mode(void) { return studio_active() ? MODE_STUDIO : MODE_BROWSER; }
void app_tap(void) { host_tap(); }
void app_files_changed(void) { host_files_changed(); }

void app_do(action_t act, int32_t arg)
{
    switch (act)
    {
    case ACT_PLAY_PAUSE: host_toggle(); break;
    case ACT_PREV: host_step(-1); break;
    case ACT_NEXT: host_step(1); break;
    case ACT_VOLUME: host_set_volume(host_volume() + arg); break;
    case ACT_VOLUME_SET: host_set_volume(arg < -40 ? 0 : 31 + arg * 2 / 3); break;
    case ACT_SEEK_REL: player_seek_relative(arg); break;
    default: break;
    }
}

// Notes on pages of a book belong to the DSi's reader.
int app_here(char *path, size_t size, uint32_t *from, uint32_t *to) { return 0; }

static int kind_of(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot && music_list_format(path) < 0 ? (int)music_view_kind(path) : FILE_MUSIC;
}

int app_pin(const char *path)
{
    switch (kind_of(path))
    {
    case FILE_MUSIC: return music_list_format(path) < 0 ? PIN_SONG : PIN_LIST;
    case FILE_PICTURE: return PIN_PHOTO;
    default: return PIN_PAGE;
    }
}

bool app_show(const char *path, uint32_t at) { return host_show(path); }

// ---------------------------------------------------------------------------
// The player

bool player_playing(void)
{
    host_now_t n;
    host_now(&n);
    return n.state == HOST_PLAYING;
}

bool player_loading(void) { return host_loading(); }
bool player_background_ready(void) { return host_quiet(); }
void player_toggle_pause(void) { host_toggle(); }
void player_seek_ms(uint32_t ms) { host_seek(ms); }

void player_seek_relative(int seconds)
{
    host_now_t n;
    host_now(&n);
    if (!n.valid) return;
    int64_t to = (int64_t)n.pos_ms + seconds * 1000;
    if (to < 0) to = 0;
    if (n.len_ms > 1000 && to > n.len_ms - 1000) to = n.len_ms - 1000;
    host_seek((uint32_t)to);
}

repeat_t player_get_repeat(void) { return host_repeat(); }
void studio_player_set_repeat(repeat_t r) { host_set_repeat(r); }

int player_queue_len(void)
{
    host_now_t n;
    host_now(&n);
    return n.count;
}

int player_queue_pos(void)
{
    host_now_t n;
    host_now(&n);
    return n.valid ? n.index : -1;
}

uint32_t player_queue_revision(void) { return host_queue_serial(); }

bool player_queue_song(int at, song_t *song, char path[512])
{
    memset(song, 0, sizeof(*song));
    if (!host_queue(at, path)) return false;
    song->path = path;
    song->title = song->artist = song->album = "";
    host_now_t n;
    host_now(&n);
    if (n.valid && n.info && n.index == at)
    {
        song->title = model.np.info.tags.title;
        song->artist = model.np.info.tags.artist;
        song->album = model.np.info.tags.album;
    }
    return true;
}

// The queue of the DS is a list as a whole. "Play this next" becomes the song
// in its own folder; nothing can be put into a list that plays.
bool player_add_song(const song_t *song, bool next)
{
    next_song[0] = 0;
    if (!song || !song->path || (!next && player_queue_pos() >= 0)) return false;
    snprintf(next_song, sizeof(next_song), "%s", song->path);
    return strlen(song->path) < sizeof(next_song);
}

void player_play_queue(int at)
{
    if (!*next_song) { host_queue_play(at); return; }
    host_play(next_song, 0);
    next_song[0] = 0;
}

bool player_remove(int at) { return false; }
bool player_move(int from, int to) { return false; }

bool player_open_queue(music_queue_t *q, int start, uint32_t ms, bool paused, bool ordered)
{
    // Every name on its own, below the card's root.
    const size_t root = strlen(config_root());
    static char path[512];
    size_t text = 0;
    for (int i = 0; i < q->count; i++) { music_queue_path(q, i, path); text += strlen(path) + 1; }
    char **names = malloc(q->count * sizeof(*names) + text);
    if (!names) return false;
    char *t = (char *)(names + q->count);
    int n = 0;
    for (int i = 0; i < q->count; i++)
    {
        music_queue_path(q, i, path);
        if (strncmp(path, config_root(), root)) { if (i < start) start--; continue; }
        names[n++] = t;
        strcpy(t, path + root);
        t += strlen(t) + 1;
    }
    const bool ok = n && host_play_list(names, n, start < n ? start : 0);
    free(names);
    if (ok) { free(q->slots); memset(q, 0, sizeof(*q)); }
    return ok;
}

// ---------------------------------------------------------------------------
// Sound

bool audio_peek_stereo(int16_t *out, int frames) { return host_peek(out, frames); }

void audio_set_gain(uint16_t gain)
{
    host_fade(gain);
}

// ---------------------------------------------------------------------------
// Pictures and names

const char *link_cover_path(void) { return model.np.path; }
void media_art_changed(void) {}
bool (*cover_drawn)(const char *path, const track_info_t *info, char *out, size_t size);
void flow_forget(void) {}
void cover_drop(void) {}               // the DS player decodes its one cover itself

// As in session.c: a typed title as the name of a playlist.
bool session_name(const char *typed, char *file, size_t cap)
{
    const char *b = typed;
    size_t n = strlen(b);
    while (n && *b == ' ') { b++; n--; }
    while (n && (b[n - 1] == ' ' || b[n - 1] == '.')) n--;
    if (!n || n + 6 > cap) return false;
    for (size_t i = 0; i < n; i++) if ((uint8_t)b[i] < 0x20 || strchr("<>:\"/\\|?*\x7f", b[i])) return false;
    static const char *const taken[] = {"con", "prn", "aux", "nul", "com", "lpt"};
    const size_t stem = strcspn(b, ".") < n ? strcspn(b, ".") : n;
    for (int i = 0; i < 6; i++)
        if (stem == (i < 4 ? 3 : 4) && !strncasecmp(b, taken[i], 3) && (i < 4 || (b[3] >= '0' && b[3] <= '9'))) return false;
    return snprintf(file, cap, "%.*s.m3u8", (int)n, b) < (int)cap;
}
