// USB sessions, started and ended from the PC panel while the player runs.
//
// Send: the SPU output is mirrored to the PC. Music on the internal SD plays
// on as it is. A track on the cartridge is first copied to memory, because
// Slot-1 cannot serve files and USB at the same time.
// Speaker: PC audio borrows the output; the music waits where it was.
//
// A session ends by an explicit release. Slot-1 returns to the file system
// only after the ARM7 confirmed that the cartridge left the bus and still
// answers. The panel stays up meanwhile, so nothing browses the cartridge.
//
// The linked speaker (the default) also is a remote control for the PC and
// follows its volume, see volume.h. Without it the PC sees the plain device.
// It also takes messages of the PC application, see song.h.
#include <nds.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "app.h"
#include "audio_out.h"
#include "decoder.h"
#include "volume.h"
#include "pico.h"
#include "player.h"
#include "receiver.h"
#include "song.h"

enum { PARTS = 80, BLOCK = 32768, SILENT = 180, ANSWER = 240 };
enum { ROW_SEND, ROW_SPEAKER, ROW_REMOTE, ROWS, LIST_TOP = 48, LIST_PITCH = 28 };
// The PC sleeps, in frames. A cable that is pulled looks the same at first.
enum { REST = 120, REST_AGAIN = 1800 };
// What the player needs to open the copied track, and the panel to go on.
enum { SPARE = 512 * 1024 };

static usb_view_t view = { .quiet = true };
static uint32_t report;
static unsigned silence, waited;
static now_playing_t now;

// Keep the receiver and packet ring out of the SDK's smaller DS link window.
static usb_talk_t shared __attribute__((aligned(32)));
static const volatile usb_input_t *input;
static volatile usb_mail_t *mail;       // only while the session has messages
static receiver_t stream;
static volatile bool receiving;
static bool lent;

static usb_volume_t mix;
static uint16_t applied;
static bool top;                // the ARM7 knows that the PC is at its maximum
static unsigned nap;            // frames until the screens go off
static bool dark;               // this session turned them off
static int aimed = -1, aim_way;         // the volume bar: percent, and the way there
static unsigned aim_wait, aim_steps;
static unsigned loud, listen;           // frames since the PC's sound was heard, and until the next look

static uint8_t *track[PARTS];           // DECODER_PART each: the heap has no single block of this size
static long track_size, track_done;
static int track_fd = -1;
static char track_path[512];
static repeat_t repeat_before;
static bool cached, again;

const usb_view_t *pico_usb_view(void) { return &view; }
bool pico_usb_speaker(void) { return lent; }

bool pico_usb_busy(void)
{
    return view.step != USB_STEP_MENU && view.step != USB_STEP_DEAD;
}

unsigned pico_usb_state(void)
{
    if (!pico_usb_reserved()) return USB_OFF;
    if (view.step == USB_STEP_FAULT || view.step == USB_STEP_DEAD) return USB_LOST;
    return report >> 28;
}

bool pico_usb_resting(void) { return dark; }

bool pico_usb_meter(void)
{
    return view.linked && view.step == USB_STEP_LIVE && (view.state == USB_STREAM || view.state == USB_IDLE) &&
           app_mode() != MODE_STUDIO;
}

static void lights(void)
{
    if (dark) app_do(ACT_WAKE, 0);
    dark = false;
    nap = REST;
}

static void enter(unsigned step)
{
    lights();
    view.step = (uint8_t)step;
    waited = 0;
    view.revision++;
}

// What each row could do right now. Never touches the cartridge.
static void survey(void)
{
    view.present = pico_usb_present();
    player_now(&now);
    bool viewer = app_mode() == MODE_READER || app_mode() == MODE_MOVIE;
    const char *path = now.valid ? now.path : NULL;
    bool internal = path && !strncmp(path, "sd:", 3);
    bool cart = path && !strncmp(path, "fat:", 4);
    view.ram = cart;
    view.send_note = !view.present ? USB_NOTE_NO_CART : viewer ? USB_NOTE_VIEWER :
                     audio_get_backend() != AUDIO_BACKEND_SPU ? USB_NOTE_OUTPUT :
                     internal || cart ? USB_NOTE_NONE : USB_NOTE_NO_TRACK;
    view.speaker_note = !view.present ? USB_NOTE_NO_CART : viewer ? USB_NOTE_VIEWER :
                        audio_get_backend() != AUDIO_BACKEND_SPU ? USB_NOTE_OUTPUT : USB_NOTE_NONE;
    const char *name = path ? strrchr(path, '/') : NULL;
    snprintf(view.name, sizeof(view.name), "%s", name ? name + 1 : path ? path : "");
}

void pico_usb_open(void)
{
    if (!pico_usb_busy() && view.step != USB_STEP_DEAD)
    {
        view.note = USB_NOTE_NONE;
        survey();
    }
    unsigned memory = app_usb_memory();
    view.remote = memory & USB_PREF_PLAIN ? USB_REMOTE_NONE : memory & USB_PREF_KEYS ? USB_REMOTE_KEYS : USB_REMOTE_SONG;
    view.quick = (memory & USB_PREF_QUICK) != 0;
    app_usb_sound(&view.sound);
    if (!pico_usb_busy() && view.step != USB_STEP_DEAD)
        view.row = memory & USB_PREF_SPEAKER ? ROW_SPEAKER : ROW_SEND;
    view.revision++;
}

static void remember(void)
{
    app_usb_remember((view.row == ROW_SPEAKER ? USB_PREF_SPEAKER :
                      view.row == ROW_SEND ? 0 : app_usb_memory() & USB_PREF_SPEAKER) |
                     (app_usb_memory() & USB_PREF_QUICK) |
                     (view.remote == USB_REMOTE_NONE ? USB_PREF_PLAIN : view.remote == USB_REMOTE_KEYS ? USB_PREF_KEYS : 0));
}

static void drop_track(void)
{
    if (track_fd >= 0) close(track_fd);
    track_fd = -1;
    for (unsigned i = 0; i < PARTS; i++) { free(track[i]); track[i] = NULL; }
    track_size = track_done = 0;
}

static void refuse(unsigned note)
{
    if (!pico_usb_reserved()) pico_usb_unpack();
    view.kind = USB_KIND_NONE;
    view.linked = view.app = false;
    view.note = (uint8_t)note;
    enter(USB_STEP_MENU);
    survey();
}

// The cartridge can serve files again: give back what the session took.
// Without it the music keeps the copy in memory and Slot-1 stays closed.
static void restore(bool storage)
{
    if (lent)
    {
        receiving = false;
        mail = NULL;
        pc_song_close();
        audio_flush();
        resampler_free(&stream.src);
        lent = false;
        app_do(ACT_VOLUME, 0);          // the listening volume, not the speaker's
        player_return_output();
    }
    if (cached && storage)
    {
        decoder_cache_only(NULL, NULL, 0);
        player_reopen(false);
        player_set_repeat(repeat_before);
        cached = false;
        drop_track();
    }
}

static void dead(unsigned cause)
{
    again = false;
    restore(false);
    view.cause = (uint8_t)cause;
    enter(USB_STEP_DEAD);
}

static void released(unsigned note)
{
    if (!usb_gate_open())
    {
        dead(pico_usb_present() ? USB_LOST_CARD : USB_LOST_SLOT);
        return;
    }
    restore(true);
    pico_usb_unpack();
    view.kind = USB_KIND_NONE;
    view.linked = view.app = false;
    view.note = (uint8_t)note;
    report = 0;
    enter(USB_STEP_MENU);
    survey();
}

static void fault(unsigned cause)
{
    receiving = false;
    view.cause = (uint8_t)cause;
    enter(USB_STEP_FAULT);
}

// Every session ends through the ARM7, also one that never started: its
// answer says whether the cartridge may serve files again.
static void release(void)
{
    receiving = false;
    if (!fifoSendValue32(PICO_CHANNEL, USB_CLOSE))
    {
        dead(USB_LOST_UNKNOWN);
        return;
    }
    enter(USB_STEP_ENDING);
}

static void engage(void)
{
    report = 0;
    silence = 0;
    view.state = USB_WAIT;
    view.packets = view.errors = view.replugs = 0;
    view.cause = 0;
    view.ready = view.rouse = view.heard = view.knob = view.sounding = false;
    top = false;
    aimed = -1;
    mail = NULL;
    if (!usb_gate_close())
    {
        if (cached)
        {
            // Nothing was reopened yet: the open decoder still reads the file.
            decoder_cache_only(NULL, NULL, 0);
            player_set_repeat(repeat_before);
            cached = false;
        }
        drop_track();
        if (lent) restore(true);
        refuse(USB_NOTE_NO_CART);
        return;
    }
    bool ok;
    if (view.kind == USB_KIND_SPEAKER)
    {
        // Without the memory for a song the session is the older device.
        view.app = view.linked && view.remote == USB_REMOTE_SONG && pc_song_open(pico_usb_keeps());
        memset(&shared, 0, sizeof(shared));
        DC_FlushRange(&shared, sizeof(shared));
        usb_talk_t *both = memUncached(&shared);
        input = &both->sound;
        mail = view.app ? &both->mail : NULL;
        ok = fifoSendValue32(PICO_CHANNEL, (view.app ? USB_TALKING : view.linked ? USB_LINKED : USB_SPEAKER) |
                                           ((uintptr_t)&shared & 0x00ffffffu));
        receiving = ok;
    }
    else
    {
        // The ARM7 starts its mirror clock together with the SPU channels,
        // so restart them once the request is announced. The track is
        // reopened on the way: from memory when it was copied.
        ok = fifoSendValue32(PICO_CHANNEL, view.quiet ? USB_QUIET : USB_LOUD);
        ok = ok && fifoSendValue32(PICO_CHANNEL, USB_CLOCK);
        player_reopen(true);
        ok = ok && fifoSendValue32(PICO_CHANNEL, USB_REQUEST);
    }
    enter(USB_STEP_STARTING);
    if (!ok) fault(USB_LOST_UNKNOWN);
}

// What the DSi plays, and what the panel shows of it.
static void loudness(void)
{
    uint16_t gain = view.linked ? volume_gain(&mix) :
                    view.muted ? 0 : (view.volume * 32768u + 10) / 20;
    unsigned percent = view.linked ? volume_percent(&mix) : view.volume * 5u;
    bool muted = view.linked ? mix.muted : view.muted;
    if (gain != applied) audio_set_gain(applied = gain);
    // From here on the volume buttons may make the amplifier louder.
    bool full = view.linked && !mix.muted && mix.level >= VOLUME_FULL &&
                (mix.host < 0 || mix.host >= VOLUME_FULL);
    if (view.knob && full != top && fifoSendValue32(PICO_CHANNEL, USB_TOP | full)) top = full;
    if (percent == view.percent && muted == view.muted) return;
    view.percent = (uint8_t)percent;
    view.muted = muted;
    view.revision++;
}

static void start_speaker(void)
{
    if (!player_borrow_output()) { refuse(USB_NOTE_OUTPUT); return; }
    if (!receiver_init(&stream))
    {
        player_return_output();
        refuse(USB_NOTE_NO_RAM);
        return;
    }
    lent = true;
    view.kind = USB_KIND_SPEAKER;
    view.linked = view.remote != USB_REMOTE_NONE;
    pico_usb_tune();
    view.volume = 5;
    view.percent = 25;
    view.muted = false;
    applied = (5 * 32768u + 10) / 20;
    volume_init(&mix, applied);
    audio_set_gain(applied);
    engage();
}

static void start_send(void)
{
    view.kind = USB_KIND_SEND;
    if (!view.ram) { engage(); return; }
    // Copy the audible cartridge track while Slot-1 still serves files.
    snprintf(track_path, sizeof(track_path), "%s", now.path);
    track_fd = open(track_path, O_RDONLY);
    struct stat st;
    off_t size = track_fd < 0 ? -1 : !fstat(track_fd, &st) && st.st_size > 0 ? st.st_size :
                 lseek(track_fd, 0, SEEK_END);
    if (size <= 0 || size > 0x7fffffff || lseek(track_fd, 0, SEEK_SET) != 0)
    {
        drop_track();
        refuse(USB_NOTE_READ);
        return;
    }
    void *spare = malloc(SPARE);
    unsigned parts = 0;
    while (spare && parts < PARTS && (off_t)parts * DECODER_PART < size &&
           (track[parts] = aligned_alloc(32, DECODER_PART))) parts++;
    free(spare);
    if ((off_t)parts * DECODER_PART < size)
    {
        drop_track();
        view.room = parts * (DECODER_PART / 1024);
        refuse(parts ? USB_NOTE_TOO_LARGE : USB_NOTE_NO_RAM);
        return;
    }
    track_size = size;
    track_done = 0;
    view.size = (uint32_t)size;
    view.done = 0;
    enter(USB_STEP_LOADING);
}

// A few blocks per frame: the music keeps playing while its file is copied.
static void load(void)
{
    uint32_t begin = cpuGetTiming();
    while (track_done < track_size && cpuGetTiming() - begin < BUS_CLOCK / 150)
    {
        long want = track_size - track_done > BLOCK ? BLOCK : track_size - track_done;
        // Every storage request is a sector multiple, also the short one at the end.
        if (read(track_fd, track[track_done / DECODER_PART] + track_done % DECODER_PART, BLOCK) != want)
        {
            drop_track();
            refuse(USB_NOTE_READ);
            return;
        }
        track_done += want;
    }
    if ((uint32_t)track_done - view.done >= 8 * BLOCK || track_done == track_size)
    {
        view.done = (uint32_t)track_done;
        view.revision++;
    }
    if (track_done < track_size) return;
    close(track_fd);
    track_fd = -1;
    // The same path now opens from memory, and no other path opens at all.
    decoder_cache_only(track_path, track, track_size);
    repeat_before = player_get_repeat();
    player_set_repeat(REPEAT_ONE);
    cached = true;
    engage();
}

static void start(unsigned row)
{
    if (view.step != USB_STEP_MENU) return;
    if (row == ROW_REMOTE)
    {
        view.remote = (view.remote + USB_REMOTE_SONG) % (USB_REMOTE_SONG + 1);     // each time a little less
        view.note = USB_NOTE_NONE;
        view.revision++;
        remember();
        return;
    }
    survey();
    unsigned note = row ? view.speaker_note : view.send_note;
    view.note = (uint8_t)note;
    view.revision++;
    if (note) return;
    remember();
    if (!row) start_send();
    else if (pico_usb_packs())
    {
        view.kind = USB_KIND_SPEAKER;       // the drawer comes along first
        enter(USB_STEP_LOADING);
    }
    else start_speaker();
}

static void press(unsigned keys)
{
    if (keys) fifoSendValue32(PICO_CHANNEL, USB_PRESS | keys);
}

// The keys of the remote. Volume and mute go through volume.h, which knows
// when the DSi has to help itself.
static void linked_keys(uint32_t down, uint32_t rep)
{
    nap = REST_AGAIN;
    if (view.state == USB_SLEEP)
    {
        if ((down & KEY_START) && view.rouse) fifoSendValue32(PICO_CHANNEL, USB_WAKE);
    }
    else if (view.ready)
        press((down & KEY_L ? USB_KEY_PREV : 0) | (down & KEY_R ? USB_KEY_NEXT : 0) |
              (down & KEY_START ? USB_KEY_PLAY : 0));
    if (rep & KEY_UP) pico_usb_volume(1);
    if (rep & KEY_DOWN) pico_usb_volume(-1);
    if (down & KEY_A) pico_usb_mute();
    const pc_song_t *song = pc_song();
    if (song && (rep & (KEY_LEFT | KEY_RIGHT)))
        pico_usb_seek(rep & KEY_RIGHT ? song->position + 10000 : song->position > 10000 ? song->position - 10000 : 0);
}

bool pico_usb_key(unsigned keys)
{
    if (!view.linked || view.step != USB_STEP_LIVE || !view.ready || view.state == USB_SLEEP) return false;
    press(keys);
    return true;
}

bool pico_usb_seek(uint32_t ms)
{
    const pc_song_t *song = pc_song();
    if (!song || !song->known || !(song->can & PC_CAN_SEEK) || !pc_song_say(SAY_SEEK, ms)) return false;
    view.revision++;
    return true;
}

// The plain speaker has its own volume, in the DSi's steps.
static void own_volume(int volume, bool muted)
{
    volume = volume < 0 ? 0 : volume > 20 ? 20 : volume;
    if (volume == view.volume && muted == view.muted) return;
    view.volume = (uint8_t)volume;
    view.muted = muted;
    view.percent = (uint8_t)(volume * 5);
    audio_set_gain(applied = muted ? 0 : (volume * 32768u + 10) / 20);
    view.revision++;
}

void pico_usb_volume(int steps)
{
    aimed = -1;
    if (!lent) return;
    if (!view.linked) { own_volume(view.volume + steps, view.muted); return; }
    for (; steps > 0; steps--) press(volume_press(&mix, USB_KEY_LOUDER));
    for (; steps < 0; steps++) press(volume_press(&mix, USB_KEY_SOFTER));
    loudness();
}

void pico_usb_mute(void)
{
    if (!lent) return;
    if (!view.linked) { own_volume(view.volume, !view.muted); return; }
    press(volume_press(&mix, USB_KEY_MUTE));
    loudness();
}

void pico_usb_aim(int percent)
{
    if (!lent || percent == aimed) return;
    if (!view.linked) { if (percent >= 0) own_volume((percent + 2) / 5, false); return; }
    aimed = percent > 100 ? 100 : percent;
    aim_way = 0;
    aim_steps = 60;
}

// The PC only knows louder and softer: one key, its answer, and the next one,
// until the volume is there or would pass it.
static void aim(void)
{
    if (aim_wait) aim_wait--;
    if (aimed < 0 || aim_wait || mix.asked) return;
    int gap = aimed - (int)volume_percent(&mix), way = gap > 1 ? 1 : gap < -1 ? -1 : 0;
    if (!way || (aim_way && way != aim_way) || !aim_steps) { aimed = -1; return; }
    aim_way = way;
    aim_steps--;
    aim_wait = 3;
    press(volume_press(&mix, way > 0 ? USB_KEY_LOUDER : USB_KEY_SOFTER));
}

// The player's equalizer and sound modes, with a choice of their own.
void pico_usb_tune(void)
{
    const int8_t *gain = app_usb_sound(&view.sound);
    view.quick = (app_usb_memory() & USB_PREF_QUICK) != 0;
    if (lent) receiver_tune(&stream, gain, USB_TONE(view.sound), view.quick);
    view.revision++;
}

static void session_keys(uint32_t down, uint32_t rep)
{
    if (view.linked) { linked_keys(down, rep); return; }
    if (view.kind == USB_KIND_SPEAKER)
    {
        own_volume(view.volume + ((rep & KEY_UP) != 0) - ((rep & KEY_DOWN) != 0), view.muted ^ ((down & KEY_A) != 0));
        return;
    }
    if (down & KEY_A) app_do(ACT_PLAY_PAUSE, 0);
    if ((down & KEY_Y) && fifoSendValue32(PICO_CHANNEL, view.quiet ? USB_LOUD : USB_QUIET))
    {
        view.quiet = !view.quiet;
        view.revision++;
    }
    if (rep & KEY_UP) app_do(ACT_VOLUME, 1);
    if (rep & KEY_DOWN) app_do(ACT_VOLUME, -1);
    if (down & KEY_LEFT) app_do(ACT_SEEK_REL, -10);
    if (down & KEY_RIGHT) app_do(ACT_SEEK_REL, 10);
    // The copied track is the only one that can open during this session.
    if (!cached && (down & KEY_L)) app_do(ACT_PREV, 0);
    if (!cached && (down & KEY_R)) app_do(ACT_NEXT, 0);
}

void pico_usb_input(uint32_t down, uint32_t rep)
{
    switch (view.step)
    {
    case USB_STEP_MENU:
        if (rep & (KEY_UP | KEY_DOWN))
        {
            view.row = (uint8_t)((view.row + (rep & KEY_DOWN ? 1 : ROWS - 1)) % ROWS);
            view.note = USB_NOTE_NONE;
            view.revision++;
        }
        if (down & KEY_A) start(view.row);
        break;
    case USB_STEP_LOADING:
        if (down & KEY_B)
        {
            drop_track();
            refuse(USB_NOTE_CANCELLED);
        }
        break;
    case USB_STEP_STARTING:
    case USB_STEP_LIVE:
        if (down & KEY_B) release();
        else if (view.step == USB_STEP_LIVE) session_keys(down, rep);
        break;
    case USB_STEP_FAULT:
        if (down & KEY_B) release();
        else if (down & KEY_A)
        {
            // Acknowledge the fault. The same session starts again as soon
            // as the ARM7 says the cartridge still answers.
            if (fifoSendValue32(PICO_CHANNEL, USB_CLOSE))
            {
                again = true;
                enter(USB_STEP_ENDING);
            }
            else dead(USB_LOST_UNKNOWN);
        }
        break;
    case USB_STEP_DEAD:
        // Ask once more. A cartridge that answers again gives Slot-1 back
        // without a power cycle; a silent one leaves everything as it is.
        if ((down & KEY_A) && fifoSendValue32(PICO_CHANNEL, USB_CLOSE)) enter(USB_STEP_ENDING);
        break;
    default:
        break;
    }
}

// The rows of the panel (pc_ui.inc). A tap selects, a tap on the selected row
// starts it. The switch needs one tap only.
uint32_t pico_usb_touch(int x, int y)
{
    (void)x;
    if (view.step != USB_STEP_MENU || y < LIST_TOP || y >= LIST_TOP + ROWS * LIST_PITCH) return 0;
    unsigned row = (unsigned)(y - LIST_TOP) / LIST_PITCH;
    if (row == view.row) return KEY_A;
    view.row = (uint8_t)row;
    view.note = USB_NOTE_NONE;
    view.revision++;
    return row == ROW_REMOTE ? KEY_A : 0;
}

static void retry(void)
{
    again = false;
    view.note = USB_NOTE_NONE;
    if (view.kind == USB_KIND_SPEAKER)
    {
        resampler_free(&stream.src);
        if (!receiver_init(&stream))
        {
            // restore() frees the filter once more: leave it an empty one.
            memset(&stream, 0, sizeof(stream));
            released(USB_NOTE_NO_RAM);
            return;
        }
        pico_usb_tune();
        // The volume and the mute of the lost session, without its PC.
        if (view.linked)
        {
            bool muted = mix.muted;
            volume_init(&mix, mix.level);
            mix.muted = muted;
            mix.heard = muted ? 0 : mix.level;
        }
        applied = view.linked ? volume_gain(&mix) : view.muted ? 0 : (view.volume * 32768u + 10) / 20;
        audio_set_gain(applied);
    }
    engage();
}

// The PC sleeps: so do the screens, after a moment. They come back with the
// PC, but only when they went off here and nobody switched them on since.
static void rest(void)
{
    if (view.state != USB_SLEEP) { lights(); return; }
    if (app_mode() == MODE_STUDIO) { nap = REST; return; }      // somebody is at work here
    if (!app_screens_visible()) return;
    if (dark) { dark = false; nap = REST_AGAIN; }
    if (nap && !--nap) dark = app_rest();
}

// The volume buttons of the DSi, seen by the ARM7. They repeat six times a
// second, the direction pad twelve: two steps for each make them equal.
static void turned(unsigned way)
{
    if (!view.knob)
    {
        view.knob = true;
        view.revision++;
    }
    if (!(way & (USB_KNOB_LOUDER | USB_KNOB_SOFTER))) return;
    unsigned key = way & USB_KNOB_LOUDER ? USB_KEY_LOUDER : USB_KEY_SOFTER;
    for (int i = 0; i < 2; i++) press(volume_press(&mix, key));
}

// Messages of the PC application, once a frame.
static void letters(void)
{
    static uint32_t last, rest;
    uint32_t t = cpuGetTiming();
    rest += t - last;
    last = t;
    pc_song_tick(rest / (BUS_CLOCK / 1000));
    rest %= BUS_CLOCK / 1000;
    for (unsigned n = 0; n < MAIL_WAITING && mail->in_got != mail->in_put; n++)
    {
        uint8_t report[MAIL_IN];
        const volatile uint8_t *from = mail->in[mail->in_got % MAIL_WAITING];
        for (unsigned i = 0; i < MAIL_IN; i++) report[i] = from[i];
        mail->in_got++;
        pc_song_take(report);
    }
    while (mail->out_put - mail->out_got < MAIL_ANSWERS)
    {
        uint8_t letter[MAIL_OUT];
        if (!pc_song_letter(letter)) break;
        if (!view.ready) continue;              // nobody reads them: too old later
        volatile uint8_t *to = mail->out[mail->out_put % MAIL_ANSWERS];
        for (unsigned i = 0; i < MAIL_OUT; i++) to[i] = letter[i];
        mail->out_put++;
    }
}

// Whether the PC plays, for those who must not start it by mistake.
static void hearken(void)
{
    static int16_t some[2 * 64];
    if (loud) loud--;
    if (view.state != USB_STREAM) loud = 0;
    else if (!listen--)
    {
        listen = 7;
        if (audio_peek_stereo(some, 64))
            for (unsigned i = 0; i < 2 * 64; i++) if (some[i] > 16 || some[i] < -16) { loud = 60; break; }
    }
    view.sounding = loud != 0;
}

static void linked_poll(void)
{
    if (mail) letters();
    volume_tick(&mix);
    aim();
    hearken();
    loudness();
    if (view.ready != mix.ready || view.rouse != mix.rouse)
    {
        view.ready = mix.ready;
        view.rouse = mix.rouse;
        view.revision++;
    }
    rest();
}

void pico_usb_poll(void)
{
    bool news = false;
    while (fifoCheckValue32(PICO_CHANNEL))
    {
        uint32_t word = fifoGetValue32(PICO_CHANNEL);
        if (word >> 28 == USB_MIXER)
        {
            // Not a state of the session: what the PC did to the volume.
            if (view.linked && (view.step == USB_STEP_STARTING || view.step == USB_STEP_LIVE))
                volume_report(&mix, word);
            continue;
        }
        if (word >> 28 == USB_KNOB)
        {
            if (view.linked && (view.step == USB_STEP_STARTING || view.step == USB_STEP_LIVE))
                turned(word & 3);
            continue;
        }
        report = word;
        silence = 0;
        news = true;
        unsigned state = report >> 28;
        if (view.step == USB_STEP_ENDING)
        {
            // Only the answer to our close counts here. Reports that were
            // already on their way, also a fault, are history.
            if (state == USB_END)
            {
                if (again && view.kind) retry();
                else released(USB_NOTE_RELEASED);
            }
            else if (state == USB_LOST && (report & USB_LOST_FINAL)) dead(report & 255);
        }
        else if (view.step == USB_STEP_STARTING || view.step == USB_STEP_LIVE)
        {
            if (state == USB_LOST) fault(report & 255);
            else if (state == USB_END) release();
            else if (state != USB_OFF)
            {
                unsigned count = report & 1023, errors = (report >> 10) & 255;
                bool early = state == USB_WAIT || state == USB_HOST || state == USB_REPLUG;
                unsigned replugs = early ? count : 0, sent = early ? 0 : count;
                // Packet counts tick constantly; repaint for what a person reads.
                if (view.step != USB_STEP_LIVE || view.state != state || view.replugs != replugs ||
                    view.errors != errors)
                    view.revision++;
                view.step = USB_STEP_LIVE;
                view.state = (uint8_t)state;
                if (state == USB_STREAM || state == USB_IDLE)
                {
                    view.heard = true;
                    if (view.linked) volume_open(&mix);
                }
                if (early) view.heard = false;
                view.replugs = (uint8_t)replugs;
                view.packets = (uint16_t)sent;
                view.errors = (uint16_t)errors;
            }
        }
    }
    (void)news;
    switch (view.step)
    {
    case USB_STEP_LOADING:
        if (view.kind != USB_KIND_SPEAKER) load();
        else if (!pico_usb_pack()) start_speaker();
        app_activity();
        break;
    case USB_STEP_STARTING:
    case USB_STEP_LIVE:
        if (++silence >= SILENT) { fault(USB_LOST_SILENT); break; }
        app_activity();
        if (view.linked) linked_poll();
        // The queue moves on by itself: keep the shown title current.
        if (view.kind == USB_KIND_SEND && !cached && ++waited >= 30)
        {
            waited = 0;
            player_now(&now);
            const char *name = now.valid && now.path ? strrchr(now.path, '/') : NULL;
            if (name && strncmp(view.name, name + 1, sizeof(view.name) - 1))
            {
                snprintf(view.name, sizeof(view.name), "%s", name + 1);
                view.revision++;
            }
        }
        break;
    case USB_STEP_ENDING:
        if (++waited >= ANSWER) dead(USB_LOST_SILENT);
        break;
    default:
        break;
    }
    pico_usb_attend();
}

void pico_usb_pump(void)
{
    if (receiving && input) receiver_pump(&stream, input);
}

void pico_usb_assist(void)
{
    if (receiving) receiver_assist(&stream, input);
}

void pico_usb_stop(void)
{
    if (view.step == USB_STEP_LOADING)
    {
        drop_track();
        refuse(USB_NOTE_CANCELLED);
    }
    if (view.step == USB_STEP_STARTING || view.step == USB_STEP_LIVE || view.step == USB_STEP_FAULT)
        release();
    again = false;      // no retry on the way out
    for (int i = 0; i < ANSWER + 8 && view.step == USB_STEP_ENDING; i++)
    {
        swiWaitForVBlank();
        pico_usb_poll();
    }
    if (!pico_usb_reserved()) pico_usb_unpack();        // the last chance of what still waits
}

const char *pico_usb_diagnostics(void)
{
    static char line[36];
    if (!pico_usb_present() && !pico_usb_reserved()) return "USB off: no DSpico";
    switch (view.step)
    {
    case USB_STEP_MENU: return "USB off";
    case USB_STEP_LOADING: return "USB: buffering track";
    case USB_STEP_STARTING: return "USB starting";
    case USB_STEP_ENDING: return "USB: releasing";
    case USB_STEP_DEAD: return "USB off: cartridge silent";
    case USB_STEP_FAULT:
        return view.cause == USB_LOST_BUSY ? "USB off: timer or DMA busy" :
               view.cause == USB_LOST_SLOT ? "USB off: slot changed" :
               view.cause == USB_LOST_SPENT ? "USB off: 3 starts used" :
               view.cause == USB_LOST_SILENT ? "USB: ARM7 status timeout" : "USB off: cartridge error";
    default: break;
    }
    unsigned state = view.state;
    if (state == USB_WAIT) return view.replugs >= 3 ? "USB: PC did not enumerate" : "USB: waiting for PC";
    if (state == USB_HOST) return "USB: PC reading descriptors";
    if (state == USB_REPLUG) return "USB: re-attaching";
    if (state == USB_READY) return lent ? "USB: select output on PC" : "USB: open recording on PC";
    if (state == USB_SLEEP) return "USB: host suspended";
    if (state == USB_IDLE) return "USB: waiting for audio";
    unsigned worst = ((report >> 18) & 1023) * 64000u / 33514u;
    snprintf(line, sizeof(line), "USB 48k P%u E%u Max%uus", (unsigned)report & 1023,
             (unsigned)(report >> 10) & 255, worst);
    return line;
}
