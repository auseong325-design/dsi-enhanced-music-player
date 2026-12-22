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
#include <nds.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "app.h"
#include "audio_out.h"
#include "pico.h"
#include "player.h"
#include "receiver.h"

enum { LIMIT = 10 * 1024 * 1024, BLOCK = 32768, ROWS = 2, SILENT = 180, ANSWER = 240 };

static usb_view_t view = { .quiet = true };
static uint32_t report;
static unsigned silence, waited;
static now_playing_t now;

// Keep the receiver and packet ring out of the SDK's smaller DS link window.
static usb_input_t packets __attribute__((aligned(32)));
static const volatile usb_input_t *input;
static receiver_t stream;
static bool receiving, lent;

static uint8_t *track;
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

static void enter(unsigned step)
{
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
    view.revision++;
}

static void drop_track(void)
{
    if (track_fd >= 0) close(track_fd);
    track_fd = -1;
    free(track);
    track = NULL;
    track_size = track_done = 0;
}

static void refuse(unsigned note)
{
    view.kind = USB_KIND_NONE;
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
    view.kind = USB_KIND_NONE;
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
        memset(&packets, 0, sizeof(packets));
        DC_FlushRange(&packets, sizeof(packets));
        input = memUncached(&packets);
        ok = fifoSendValue32(PICO_CHANNEL, USB_SPEAKER | ((uintptr_t)&packets & 0x00ffffffu));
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
    view.volume = 5;
    view.muted = false;
    audio_set_gain((view.volume * 32768u + 10) / 20);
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
    if (size <= 0 || size > LIMIT || lseek(track_fd, 0, SEEK_SET) != 0)
    {
        drop_track();
        refuse(size > LIMIT ? USB_NOTE_TOO_LARGE : USB_NOTE_READ);
        return;
    }
    // Every storage request is a sector multiple, also the short one at the end.
    track = aligned_alloc(32, ((size_t)size + BLOCK - 1) & ~(size_t)(BLOCK - 1));
    if (!track)
    {
        drop_track();
        refuse(USB_NOTE_NO_RAM);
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
        if (read(track_fd, track + track_done, BLOCK) != want)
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
    survey();
    unsigned note = row ? view.speaker_note : view.send_note;
    view.note = (uint8_t)note;
    view.revision++;
    if (note) return;
    if (row) start_speaker(); else start_send();
}

static void session_keys(uint32_t down, uint32_t rep)
{
    if (view.kind == USB_KIND_SPEAKER)
    {
        unsigned volume = view.volume;
        if ((rep & KEY_UP) && volume < 20) volume++;
        if ((rep & KEY_DOWN) && volume) volume--;
        bool muted = view.muted ^ ((down & KEY_A) != 0);
        if (volume == view.volume && muted == view.muted) return;
        view.volume = (uint8_t)volume;
        view.muted = muted;
        audio_set_gain(muted ? 0 : (volume * 32768u + 10) / 20);
        view.revision++;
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
            view.row = (uint8_t)((view.row + 1) % ROWS);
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

// Rows are 36 pixels apart from y 54 (see the panel). A tap selects, a tap
// on the selected row starts it.
uint32_t pico_usb_touch(int x, int y)
{
    (void)x;
    if (view.step != USB_STEP_MENU || y < 54 || y >= 54 + ROWS * 36) return 0;
    unsigned row = (unsigned)(y - 54) / 36;
    if (row == view.row) return KEY_A;
    view.row = (uint8_t)row;
    view.note = USB_NOTE_NONE;
    view.revision++;
    return 0;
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
        audio_set_gain(view.muted ? 0 : (view.volume * 32768u + 10) / 20);
    }
    engage();
}

void pico_usb_poll(void)
{
    bool news = false;
    while (fifoCheckValue32(PICO_CHANNEL))
    {
        report = fifoGetValue32(PICO_CHANNEL);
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
        load();
        app_activity();
        break;
    case USB_STEP_STARTING:
    case USB_STEP_LIVE:
        if (++silence >= SILENT) { fault(USB_LOST_SILENT); break; }
        app_activity();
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
}

void pico_usb_pump(void)
{
    if (receiving && input) receiver_pump(&stream, input);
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
