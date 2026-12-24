// The console as the speaker of a PC, or over Wi-Fi as its remote control: the
// player and its drawer see the PC's song, their keys go to the PC, and
// nothing is offered that could not be saved. The cartridge and the cable are
// session.twl.c's, the radio is pc_link.twl.c's.
#include <nds.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "audio_out.h"
#include "config.h"
#include "pc_desk.h"
#include "media.h"
#include "pico.h"
#include "player.h"
#include "pc_link.h"
#include "song.h"
#include "song_link.h"
#include "studio/files.h"
#include "studio/shell.h"
#include "ui.h"

// Output frames (47.6 kHz) that have to wait before anything is drawn. The
// receiver keeps about 2000 to 2600, with the short delay 750 to 1100.
enum { SPARE = 1500, SPARE_QUICK = 500 };

static bool cartridge(void) { return !strncmp(config_root(), "fat:", 4); }

bool pico_usb_shut(void) { return pico_usb_reserved() && cartridge(); }
bool pico_usb_keeps(void) { return *config_root() && !pico_usb_shut(); }

bool pico_usb_desk(void)
{
    const usb_view_t *v = pico_usb_view();
    return v->linked && v->step == USB_STEP_LIVE && (v->state == USB_STREAM || v->state == USB_IDLE || (v->state == USB_READY && v->heard));
}

// Over Wi-Fi the user decides when this console is the PC's remote control. A
// file that passes takes the page for itself, the drawer stays as it is.
static bool air;
static bool remote(void) { return air && song_link_on(); }
bool pc_desk_offered(void) { return song_link_on() && pc_status()->phase == PC_LIVE && !pc_status()->transfer; }
bool pc_desk_air(void) { return air && pc_desk_offered(); }
bool pc_desk_on(void) { return pico_usb_desk() || pc_desk_air(); }

void pc_desk_remote(bool on)
{
    if (air == on) return;
    air = on;
    ui_repaint();
}

bool pico_usb_relaxed(void)
{
    audio_status_t st;
    audio_inspect(&st);
    return st.fifo_level + st.out_level >= (pico_usb_view()->quick ? SPARE_QUICK : SPARE);
}

// ---------------------------------------------------------------------------
// What stays closed

const char *pico_usb_closed(int page)
{
    if (pico_usb_shut())
        switch (page)
        {
        case STUDIO_HOME: case STUDIO_DESK: return NULL;
        case STUDIO_TOYS: return toys_carried() ? NULL : TX("장난감을 담을 메모리가 없어요", "No memory for the toys now");
        case STUDIO_STICKY:
            return pico_usb_waiting(NULL) < CARRY_NOTES ? NULL : TX("메모 16장이 저장을 기다려요", "16 notes wait to be saved");
        default: return TX("카트리지에는 지금 저장할 수 없어요", "The cartridge cannot be written now");
        }
    // These need the output, the microphone's timer or the player's own song.
    if (page != STUDIO_VOICE && page != STUDIO_SYNC && page != STUDIO_TAPE) return NULL;
    return pico_usb_speaker() ? TX("PC 연결을 끝내면 열 수 있어요", "Opens after the PC connection") :
           remote() ? TX("PC 리모컨을 닫으면 열 수 있어요", "Opens without the PC remote") : NULL;
}

// ---------------------------------------------------------------------------
// The keys

bool pico_usb_act(int act, int32_t arg)
{
    if (!pico_usb_speaker()) return false;
    const pc_song_t *song = pc_song();
    switch (act)
    {
    case ACT_PLAY_PAUSE: pico_usb_key(USB_KEY_PLAY); return true;
    case ACT_NEXT: pico_usb_key(USB_KEY_NEXT); return true;
    case ACT_PREV: pico_usb_key(USB_KEY_PREV); return true;
    case ACT_SEEK_REL:
        if (song)
        {
            const int64_t to = (int64_t)song->position + arg * 1000;
            pico_usb_seek(to < 0 ? 0 : (uint32_t)to);
        }
        return true;
    case ACT_SEEK_TO: pico_usb_seek((uint32_t)arg); return true;
    case ACT_VOLUME: pico_usb_volume(arg); return true;
    case ACT_MUTE_TOGGLE: pico_usb_mute(); return true;
    case ACT_STOP: pico_usb_hush(); return true;
    // Nothing of the player's own may start or change below the PC's sound.
    case ACT_VOLUME_SET: case ACT_LOOP: case ACT_LOOP_CLEAR: case ACT_REPEAT_SET: case ACT_SHUFFLE_SET: return true;
    default: return false;
    }
}

// The same over Wi-Fi, in letters. Only what the player of the PC can do.
bool pc_desk_do(int act, int32_t arg)
{
    if (!remote()) return false;
    const pc_song_t *song = pc_song();
    const unsigned can = song ? song->can : 0;
    switch (act)
    {
    case ACT_PLAY_PAUSE:
        if (can & PC_CAN_PAUSE) pc_song_say(song->status == PC_PLAYING ? SAY_PAUSE : SAY_PLAY, 0);
        return true;
    case ACT_NEXT: if (can & PC_CAN_NEXT) pc_song_say(SAY_NEXT, 0); return true;
    case ACT_PREV: if (can & PC_CAN_PREVIOUS) pc_song_say(SAY_PREVIOUS, 0); return true;
    case ACT_SEEK_REL: arg = song ? (int32_t)song->position + arg * 1000 : 0;  // fall through
    case ACT_SEEK_TO: if (can & PC_CAN_SEEK) pc_song_say(SAY_SEEK, arg < 0 ? 0 : (uint32_t)arg); return true;
    case ACT_VOLUME: pc_song_say(SAY_VOLUME, (uint32_t)arg); return true;
    case ACT_MUTE_TOGGLE: pc_song_say(SAY_MUTE, 0); return true;
    default: return false;
    }
}

// The media key turns a pause into music again: only the application knows
// what it does. Without it the key is pressed once, while sound comes.
bool pico_usb_hush(void)
{
    const pc_song_t *song = pc_song();
    if (!pico_usb_speaker()) return false;
    if (song && song->can & PC_CAN_PAUSE)
        return song->status == PC_PLAYING && pc_song_say(SAY_PAUSE, 0);
    return pico_usb_view()->sounding && pico_usb_key(USB_KEY_PLAY);
}

void pico_usb_go_on(void)
{
    const pc_song_t *song = pc_song();
    if (!pico_usb_speaker()) return;
    if (song && song->can & PC_CAN_PAUSE) pc_song_say(SAY_PLAY, 0);
    else if (!pico_usb_view()->sounding) pico_usb_key(USB_KEY_PLAY);
}

// ---------------------------------------------------------------------------
// The song

// "pc:/Artist - Title": the place of a path for everything that remembers a
// song. It names no file, and no card has a drive of this name.
static const char *path_of(const pc_song_t *s)
{
    static char path[2][280];
    static uint32_t revision;
    static uint8_t which;
    if (revision == s->revision && *path[which]) return path[which];
    revision = s->revision;
    char *to = path[!which];
    snprintf(to, sizeof(path[0]), "pc:/%s%s%s", s->artist, *s->artist ? " - " : "", *s->title ? s->title : s->player);
    for (char *p = to + 4; *p; p++) if (strchr("/\\:*?\"<>|", *p)) *p = ' ';
    if (!to[4]) strcat(to, "PC");
    // Another pointer for another song only.
    if (strcmp(to, path[which])) which ^= 1;
    return path[which];
}

// s: a song that is known, or NULL.
static void fill_in(now_playing_t *np, const pc_song_t *s)
{
    track_info_t *info = &np->info;
    memset(np, 0, sizeof(*np));
    np->state = !s ? PS_STOPPED : s->status == PC_PLAYING ? PS_PLAYING : s->status == PC_PAUSED ? PS_PAUSED : PS_STOPPED;
    if (!s) return;
    np->valid = true;
    np->count = 1;
    np->path = path_of(s);
    np->pos_ms = np->source_ms = s->position;
    np->len_ms = s->length;
    strcpy(info->codec, "PC");
    info->rate = 48000;
    info->channels = 2;
    info->bits = 16;
    info->total_frames = (uint64_t)s->length * 48;
    clip_text(info->tags.title, sizeof(info->tags.title), *s->title ? s->title : s->player);
    clip_text(info->tags.artist, sizeof(info->tags.artist), s->artist);
    clip_text(info->tags.album, sizeof(info->tags.album), s->album);
}

void pico_usb_model(app_model_t *m)
{
    m->pc = false;
    const bool speaker = pico_usb_speaker(), up = pc_desk_on();
    if (!speaker && !remote()) return;
    const pc_song_t *s = pc_song();
    const usb_view_t *v = pico_usb_view();
    const bool known = s && s->known && (!speaker || v->step == USB_STEP_LIVE);
    // Until the PC listens, the page still shows where the music waits. The
    // page of a file that comes over Wi-Fi shows the player's own song.
    if (!up && m->mode != MODE_STUDIO && (!known || !speaker)) return;
    m->pc = true;
    fill_in(&m->np, known ? s : NULL);
    if (!known && speaker && v->sounding) m->np.state = PS_PLAYING;
    m->favorite = false;
    m->shuffle = false;
    m->repeat = REPEAT_OFF;
    m->msg = NULL;
    m->tone = speaker ? USB_TONE(v->sound) : 0;
    m->eq_running = speaker && USB_EQ(v->sound) != 0;
    // The page with the large buttons: the upper screen is the play page's.
    // Over Wi-Fi there is no sound to be analyzed.
    if (!up || m->mode == MODE_STUDIO) return;
    m->mode = MODE_PLAYER;
    m->menu_count = 0;
    m->pod_home = false;
    if (m->top_view == 2 || (!speaker && m->top_view == 3)) m->top_view = 0;
}

// Only what is heard here: over Wi-Fi the PC plays. What the PC writes down
// itself comes to the card with its records and would count twice.
const now_playing_t *pico_usb_heard(void)
{
    static now_playing_t np;
    const pc_song_t *s = pc_song();
    if (!pico_usb_speaker()) return NULL;
    fill_in(&np, pico_usb_desk() && s && s->known && !s->counted ? s : NULL);
    return &np;
}

void pico_usb_media(const app_model_t *m)
{
    static uint32_t cover, lyrics;
    static int box;
    const pc_song_t *s = pc_song();
    const char *path = m->np.valid ? m->np.path : "";
    const bool other = strcmp(path, media_np_key) != 0;
    if (other || !s || cover != s->cover_revision || box != media_art_box())
    {
        snprintf(media_np_key, sizeof(media_np_key), "%s", path);
        cover = s ? s->cover_revision : 0;
        box = media_art_box();
        media_np_ok = *path && s && s->cover;
        if (media_np_ok)
            for (int y = 0; y < box; y++)
            {
                const uint16_t *from = s->cover + y * PC_COVER_SIZE / box * PC_COVER_SIZE;
                uint16_t *to = media_np_art + y * box;
                for (int x = 0; x < box; x++) to[x] = from[x * PC_COVER_SIZE / box];
            }
    }
    if (strcmp(path, media_lyr_key) || !s || lyrics != s->lyrics_revision)
    {
        snprintf(media_lyr_key, sizeof(media_lyr_key), "%s", path);
        lyrics = s ? s->lyrics_revision : 0;
        lyrics_free(&media_lyr);
        media_lyr_ok = *path && pc_song_lyrics(&media_lyr);
        media_lyr_pending = false;
    }
}

uint32_t pico_usb_tag(const app_model_t *m)
{
    enum { NO_PATH = 2 };       // a hash of nothing: only the tag counts
    static int out[NOTES_PER_TARGET];
    static uint32_t was_key, was_tag;
    static int was_notes;
    const music_tags_t *t = &m->np.info.tags;
    const uint32_t seconds = m->np.len_ms / 1000, plain = notes_tag(t->title, t->artist, seconds);
    if (!seconds) return plain;
    // Asked at every redraw: only a new song or a new note is a question.
    const uint32_t key = plain ^ (uint32_t)notes_count() * 2654435761u;
    if (key == was_key && was_notes == notes_ready()) return was_tag;
    was_key = key;
    was_notes = notes_ready();
    uint32_t found = 0;
    for (int d = -2; d <= 2; d++)
    {
        if (d < 0 && seconds < (uint32_t)-d) continue;
        const uint32_t tag = notes_tag(t->title, t->artist, seconds + d);
        if (!notes_pinned(NO_PATH, tag, out, NOTES_PER_TARGET)) continue;
        if (!d) { found = tag; break; }
        if (found) { found = 0; break; }
        found = tag;
    }
    return was_tag = found ? found : plain;
}

// ---------------------------------------------------------------------------
// Notes from the PC

static char memo[804];
static uint8_t memo_color, memo_kept;
static bool memo_up;
static uint32_t memo_count;
// An open page of the drawer may stand in the list the notes are in. Their
// files are written at once, the list gets them when the drawer closes.
enum { WAITING = 3 };
static note_t waiting[WAITING];
static uint8_t waits;

const char *pico_usb_memo(unsigned *color, unsigned *saved, uint32_t *revision)
{
    if (!memo_up) return NULL;
    *color = note_colors[memo_color % 5];
    *saved = memo_kept;
    *revision = memo_count;
    return memo;
}

void pico_usb_memo_away(void) { memo_up = false; memo_count++; }

static unsigned keep(void)
{
    static app_model_t m;
    static char path[NOTE_PATH + 16];
    static note_t one;
    const bool later = pico_usb_shut();
    if (!*config_root() || (!later && waits == WAITING)) return MEMO_LOST;
    note_t *n = later ? &one : &waiting[waits];
    app_model(&m, false);
    const app_model_t *was = now();
    now_model(&m);
    note_begin(n, NOTE_STICKY);
    now_model(was);
    n->color = memo_color;
    n->pin = m.np.valid ? PIN_SONG : PIN_HOME;
    if (later) return pico_usb_write(n, "txt", memo, strlen(memo)) ? MEMO_LATER : MEMO_LOST;
    if (strcmp(notes_root(), card())) notes_open(card());
    if (!notes_name_new(n->date, "txt", n->file)) return MEMO_LOST;
    full_path(n->file, path, sizeof(path));
    text_form_t form = {TEXT_UTF8, false};
    if (!text_write(path, memo, strlen(memo), &form)) return MEMO_LOST;
    waits++;
    return MEMO_SAVED;
}

void pico_usb_attend(void)
{
    static bool lost;
    unsigned color;
    const bool open = app_mode() == MODE_STUDIO;
    pico_usb_waits();
    if (air && !song_link_on())
    {
        air = false;
        if (open) toast(TX("PC와 연결이 끊겼어요", "The PC is gone"));
        ui_repaint();
    }
    const char *text = pico_usb_speaker() || song_link_on() ? pc_song_note(&color) : NULL;
    if (text)
    {
        // It lies on the page that belongs to the song.
        if (!open && !pico_usb_speaker()) pc_desk_remote(true);
        snprintf(memo, sizeof(memo), "%s", text);
        memo_color = (uint8_t)color;
        memo_kept = (uint8_t)keep();
        memo_up = true;
        memo_count++;
        pc_note_done(memo_kept == MEMO_SAVED ? PC_NOTE_SAVED : PC_NOTE_SHOWN);
        if (open) toast(TX("PC에서 메모가 왔어요", "A note from the PC"));
    }
    if (waits && !open)
    {
        for (int i = 0; i < waits; i++) notes_put(&waiting[i]);
        waits = 0;
        studio_refresh();
    }
    const bool broken = pico_usb_view()->step == USB_STEP_FAULT;
    if (broken && !lost && open) toast(TX("USB 연결이 끊겼어요", "The USB connection is lost"));
    lost = broken;
}
